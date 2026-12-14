// HyOS990 Wi-Fi Display source session: media track services. By At30c, GPL-3.0-or-later.
#include "Tracks.h"

#include <sys/system_properties.h>
#include <unistd.h>

#include <cstdlib>

#include <thread>

#include "Log.h"
#include "State.h"

namespace hyos::wfd {

static int propertyInt(const char* name, int fallback) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0) return fallback;
    return atoi(value);
}

// After the video track exists: size the capture surface (trackInfoUpdated), then report the
// session established and the stream started; libwfdservice appends the surface to MMStreamStarted.
static void startVideo() {
    std::shared_ptr<IWifiDisplaySessionVideoTrackCb> cb;
    int64_t clientData;
    VideoMode mode;
    std::string sid;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cb = state().videoCb;
        clientData = state().videoClientData;
        mode = state().mode;
        sid = std::to_string(state().instance);
    }
    if (!cb) return;
    VideoInfo info = videoInfo(mode);
    int32_t ret = 0;
    auto st = cb->trackInfoUpdated(clientData, info, &ret);
    ALOGI("trackInfoUpdated %s -> %s ret=%d", info.toString().c_str(), st.getDescription().c_str(), ret);
    st = cb->trackStart(clientData, &ret);
    ALOGI("trackStart -> %s ret=%d", st.getDescription().c_str(), ret);
    sendEvent("SessionStateChanged", {"ESTABLISHED", "0", sid});
    // MMEvent with MMStreamStarted first: libwfdservice appends the capture surface as element 4.
    sendEvent("MMEvent", {"MMStreamStarted", std::to_string(mode.width), std::to_string(mode.height), "0"});
}

ScopedAStatus VideoTrack::createMediaTrack(int64_t trackObj, int64_t clientData,
                                           const std::shared_ptr<IWifiDisplaySessionVideoTrackCb>& cb,
                                           std::vector<int64_t>* status,
                                           std::vector<int64_t>* instance, const std::string& name) {
    ALOGI("video createMediaTrack trackObj=%lld clientData=%lld name=%s", (long long)trackObj,
          (long long)clientData, name.c_str());
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().videoCb = cb;
        state().videoClientData = clientData;
    }
    {
        std::lock_guard<std::mutex> lock(mLock);
        mFrames = 0;
        mStreamFailed = false;
    }
    // Callbacks only after this call returns: the client holds its track lock meanwhile.
    std::thread([] {
        usleep(50 * 1000);
        startVideo();
    }).detach();
    *status = {0, 0};
    *instance = {trackObj, trackObj};
    return ScopedAStatus::ok();
}
ScopedAStatus VideoTrack::destroyMediaTrack(int64_t instance) {
    ALOGI("video destroyMediaTrack %lld", (long long)instance);
    std::lock_guard<std::mutex> lock(state().lock);
    state().videoCb.reset();
    return ScopedAStatus::ok();
}
ScopedAStatus VideoTrack::encode(int64_t instance, const NativeHandle& buffer, const SampleInfo& info,
                                 int32_t* ret) {
    uint64_t n;
    {
        std::lock_guard<std::mutex> lock(mLock);
        n = mFrames++;
    }
    if (n < 5 || n % 300 == 0) {
        off_t size = buffer.fds.empty() ? -1 : lseek(buffer.fds[0].get(), 0, SEEK_END);
        ALOGI("video encode #%llu %lld fds=%zu ints=%zu int0=0x%x dmabuf=%lld info=%s",
              (unsigned long long)n, (long long)instance, buffer.fds.size(), buffer.ints.size(),
              buffer.ints.empty() ? 0 : buffer.ints[0], (long long)size, info.toString().c_str());
    }
    // long0 is the capture time in us, long1 the client's WFDMediaBuffer (the id setFreeBuffer
    // takes; long0 crashed wfdservice64).
    std::shared_ptr<IWifiDisplaySessionVideoTrackCb> cb;
    std::shared_ptr<Stream> stream;
    int64_t clientData;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cb = state().videoCb;
        clientData = state().videoClientData;
        if (!state().stream && !state().sinkIp.empty() && !mStreamFailed) {
            auto s = std::make_shared<Stream>();
            const VideoMode& m = state().mode;
            MfcEncoder::Config config;
            config.width = m.width;
            config.height = m.height;
            config.stride = (m.width + 15) & ~15;
            config.fps = m.fps;
            config.gop = m.fps * 2;  // the IDR interval announced in VideoInfo (2 s)
            config.high = m.profileBit == 2;
            // WFD level bitmap (1 = 3.1 ... 16 = 4.2) to V4L2_MPEG_VIDEO_H264_LEVEL_3_1 (9) ... 4_2 (13).
            config.levelV4l2 = 9;
            for (int b = m.levelBit; b > 1; b >>= 1) config.levelV4l2++;
            config.bitrate = propertyInt("persist.vendor.hyos.wfd.bitrate", 12000000);
            if (s->encoder.open(config) &&
                s->sender.open(state().sinkIp, state().rtpPort, state().rtpPort + 1)) {
                state().stream = s;
            } else {
                mStreamFailed = true;  // log once, keep returning the buffers
            }
        }
        stream = state().stream;
    }
    if (stream && !buffer.fds.empty()) {
        int fd = buffer.fds[0].get();
        off_t size = lseek(fd, 0, SEEK_END);
        lseek(fd, 0, SEEK_SET);
        stream->encoder.encode(fd, size > 0 ? size : 0, info.long0, false,
                               [&](const uint8_t* data, size_t len, int64_t timeUs, bool key) {
                                   stream->sender.sendVideo(data, len, timeUs, key);
                               });
    }
    int64_t id = info.long1;
    if (cb)
        std::thread([cb, clientData, id] {
            int32_t r = 0;
            cb->setFreeBuffer(clientData, id, &r);
        }).detach();
    *ret = 0;
    return ScopedAStatus::ok();

}
ScopedAStatus VideoTrack::getTrackInfo(int64_t instance, std::vector<int32_t>* status,
                                       MediaInfo* info) {
    VideoMode mode;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        mode = state().mode;
    }
    ALOGI("video getTrackInfo %lld -> %dx%d", (long long)instance, mode.width, mode.height);
    info->int0 = static_cast<int32_t>(WFDMediaTrackType::WFD_TRACK_VIDEO);
    info->trackInfo.videoInfo = videoInfo(mode);
    *status = {0, 0};
    return ScopedAStatus::ok();
}

// After the audio track exists: start it and report the audio stream enabled; libwfdservice then
// connects the AUDIO_DEVICE_OUT_PROXY device ("Calling Audio System Proxy enable"), so the audio
// policy routes media to the "wfd" audio HAL module, whose PCM reaches startAudioInput().
static void startAudio() {
    std::shared_ptr<IWifiDisplaySessionAudioTrackCb> cb;
    int64_t clientData;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cb = state().audioCb;
        clientData = state().audioClientData;
        if (!cb || state().audioEnabled) return;
        state().audioEnabled = true;
    }
    int32_t ret = 0;
    auto st = cb->start(clientData, &ret);
    ALOGI("audio track start -> %s ret=%d", st.getDescription().c_str(), ret);
    sendEvent("MMEvent", {"AUDIO_STREAM", "ENABLED"});
    // "On AudioEvent-AudioProxyOpened" is what makes libwfdservice call broadcastWifiDisplayAudioIntent(true),
    // which connects the proxy device ("Calling Audio System Proxy enable").
    sendEvent("AudioEvent", {"AudioProxyOpened"});
}

ScopedAStatus AudioTrack::createMediaTrack(int64_t trackObj, int64_t clientData,
                                           const std::shared_ptr<IWifiDisplaySessionAudioTrackCb>& cb,
                                           std::vector<int64_t>* status,
                                           std::vector<int64_t>* instance, const std::string& name) {
    ALOGI("audio createMediaTrack trackObj=%lld clientData=%lld name=%s", (long long)trackObj,
          (long long)clientData, name.c_str());
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().audioCb = cb;
        state().audioClientData = clientData;
        state().audioEnabled = false;
    }
    // Callbacks only after this call returns, as for the video track.
    std::thread([] {
        usleep(50 * 1000);
        startAudio();
    }).detach();
    *status = {0, 0};
    *instance = {trackObj, trackObj};
    return ScopedAStatus::ok();
}
ScopedAStatus AudioTrack::destroyMediaTrack(int64_t instance) {
    ALOGI("audio destroyMediaTrack %lld", (long long)instance);
    std::lock_guard<std::mutex> lock(state().lock);
    state().audioCb.reset();
    state().audioEnabled = false;
    return ScopedAStatus::ok();
}
ScopedAStatus AudioTrack::getTrackInfo(int64_t instance, std::vector<int32_t>* status,
                                       MediaInfo* info) {
    ALOGI("audio getTrackInfo %lld", (long long)instance);
    info->int0 = static_cast<int32_t>(WFDMediaTrackType::WFD_TRACK_AUDIO);
    *status = {0, 0};
    return ScopedAStatus::ok();
}
ScopedAStatus AudioTrack::setProxyAvailability(int64_t instance, bool available) {
    ALOGI("audio setProxyAvailability %lld %d", (long long)instance, available);
    return ScopedAStatus::ok();
}
ScopedAStatus AudioTrack::setProxyInvalid(int64_t instance) {
    ALOGI("audio setProxyInvalid %lld", (long long)instance);
    return ScopedAStatus::ok();
}

ScopedAStatus ImageTrack::clearOverlays(int64_t instance, int32_t* ret) {
    ALOGI("image clearOverlays %lld", (long long)instance);
    *ret = 0;
    return ScopedAStatus::ok();
}
ScopedAStatus ImageTrack::createMediaTrack(int64_t trackObj, int64_t clientData,
                                           const std::shared_ptr<IWifiDisplaySessionImageTrackCb>& cb,
                                           std::vector<int64_t>* status,
                                           std::vector<int64_t>* instance, const std::string& name) {
    ALOGI("image createMediaTrack trackObj=%lld clientData=%lld name=%s", (long long)trackObj,
          (long long)clientData, name.c_str());
    *status = {-1, -1};
    *instance = {0, 0};
    return ScopedAStatus::ok();
}
ScopedAStatus ImageTrack::destroyMediaTrack(int64_t instance) { return ScopedAStatus::ok(); }
ScopedAStatus ImageTrack::encode(int64_t instance, const NativeHandle& buffer, const SampleInfo& info,
                                 int32_t* ret) {
    *ret = -1;
    return ScopedAStatus::ok();
}
ScopedAStatus ImageTrack::getTrackInfo(int64_t instance, std::vector<int32_t>* status,
                                       MediaInfo* info) {
    *status = {-1, -1};
    return ScopedAStatus::ok();
}

}  // namespace hyos::wfd
