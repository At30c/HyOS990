// HyOS990 Wi-Fi Display source session: IWifiDisplaySession. By At30c, GPL-3.0-or-later.
#include "Session.h"

#include <thread>

#include "AudioInput.h"
#include "Log.h"
#include "State.h"

namespace hyos::wfd {

State& state() {
    static State s;
    return s;
}

void sendEvent(const std::string& name, const std::vector<std::string>& params) {
    std::shared_ptr<IWifiDisplaySessionCb> cb;
    int64_t clientData;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cb = state().cb;
        clientData = state().clientData;
    }
    std::string joined;
    for (const auto& p : params) joined += " [" + p + "]";
    ALOGI("event %s%s", name.c_str(), joined.c_str());
    if (!cb) return;
    int32_t ret = 0;
    // The client casts this value back to its WiFiDisplaySession (eventnotificationCb).
    auto st = cb->notify(clientData, name, params, &ret);
    if (!st.isOk()) ALOGE("notify %s failed: %s", name.c_str(), st.getDescription().c_str());
}

VideoInfo videoInfo(const VideoMode& mode) {
    VideoInfo v;
    v.nHeight = mode.height;
    v.nWidth = mode.width;
    v.nFrameRate = mode.fps;
    v.nMinBuffersReq = 4;
    v.nCanSkipFrames = 1;
    v.nMaxFrameSkipIntervalMs = 500;
    v.nIDRIntervalMs = 2000;
    v.eColorFmt = 1;  // ARGB32: the MFC encoder takes RGB input directly
    v.bEnableUBWC = false;
    return v;
}

static std::string sessionIdString() {
    std::lock_guard<std::mutex> lock(state().lock);
    return std::to_string(state().instance);
}

// The sink accepted SETUP: announce the video track; VideoTrack::createMediaTrack continues.
static void onEstablished(const VideoMode& mode, const std::string& sinkIp, int rtpPort) {
    std::shared_ptr<IWifiDisplaySessionCb> cb;
    int64_t clientData;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().mode = mode;
        state().modeKnown = true;
        state().sinkIp = sinkIp;
        state().rtpPort = rtpPort;
        cb = state().cb;
        clientData = state().clientData;
        if (state().videoTrackAnnounced) return;
        state().videoTrackAnnounced = true;
    }
    if (!cb) return;
    int32_t ret = 0;
    auto st = cb->notifyMediaTrackCreated(clientData, kVideoTrackObj, WFDMediaTrackType::WFD_TRACK_VIDEO, &ret);
    ALOGI("notifyMediaTrackCreated(VIDEO) -> %s ret=%d", st.getDescription().c_str(), ret);
    // Audio: wfdservice64 creates its WFD_Audio_track from this; the MMEvent AUDIO_STREAM ENABLED sent
    // when the track exists makes it connect the WFD proxy output (the "wfd" audio HAL module).
    bool audio;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        audio = state().rtsp && state().rtsp->audioLpcm() && !state().audioTrackAnnounced;
        if (audio) state().audioTrackAnnounced = true;
    }
    if (audio) {
        st = cb->notifyMediaTrackCreated(clientData, kAudioTrackObj, WFDMediaTrackType::WFD_TRACK_AUDIO, &ret);
        ALOGI("notifyMediaTrackCreated(AUDIO) -> %s ret=%d", st.getDescription().c_str(), ret);
    }
}

static void onPlay() {
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().playing = true;
    }
    std::string sid = sessionIdString();
    sendEvent("StreamControlCompleted", {sid, "PLAY"});
    sendEvent("StreamControlCompleted", {sid, "PLAY_DONE"});
}

static void onPause() {
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().playing = false;
    }
    std::string sid = sessionIdString();
    sendEvent("StreamControlCompleted", {sid, "PAUSE"});
    sendEvent("StreamControlCompleted", {sid, "PAUSE_DONE"});
}

static void onTeardown(bool remote) {
    ALOGI("rtsp teardown (%s)", remote ? "sink" : "connection closed");
    bool audio;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        audio = state().audioEnabled;
        state().audioEnabled = false;
    }
    if (audio) sendEvent("AudioEvent", {"AudioProxyClosed"});
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().stream.reset();
        state().playing = false;
        state().sinkIp.clear();  // no new stream from frames still in flight
    }
    std::string sid = sessionIdString();
    sendEvent("StreamControlCompleted", {sid, "TEARDOWN"});
    sendEvent("SessionStateChanged", {"STOPPED", "0", sid});
}

ScopedAStatus Session::createSession(const std::shared_ptr<IWifiDisplaySessionCb>& cb,
                                     int64_t clientData, const DeviceInfo& local,
                                     const DeviceInfo& peer, std::vector<int32_t>* status,
                                     std::vector<int64_t>* instance) {
    std::lock_guard<std::mutex> lock(mLock);
    int64_t id = mNextInstance++;
    ALOGI("createSession clientData=%lld local=%s peer=%s -> instance %lld", (long long)clientData,
          local.toString().c_str(), peer.toString().c_str(), (long long)id);
    std::unique_ptr<RtspSource> old;
    {
        std::lock_guard<std::mutex> slock(state().lock);
        old = std::move(state().rtsp);
    }
    old.reset();
    {
        std::lock_guard<std::mutex> slock(state().lock);
        State& s = state();
        s.cb = cb;
        s.clientData = clientData;
        s.instance = id;
        s.videoCb.reset();
        s.modeKnown = s.videoTrackAnnounced = s.audioTrackAnnounced = s.audioEnabled = s.playing = false;
    }
    // DeviceInfo int2 of the local device is the RTSP control port (7236 by default).
    int port = local.int2 > 0 ? local.int2 : 7236;
    auto rtsp = std::make_unique<RtspSource>(
            port, RtspSource::Listener{onEstablished, onPlay, onPause, onTeardown,
                                       [] {
                                           ALOGI("sink asked for an IDR frame");
                                           std::lock_guard<std::mutex> l(state().lock);
                                           if (state().stream) state().stream->encoder.requestIdr();
                                       }});
    // PCM of the "wfd" audio HAL module goes to the playing stream, if any.
    startAudioInput([](const int16_t* pcm, size_t frames, int64_t timeUs) {
        std::shared_ptr<Stream> stream;
        {
            std::lock_guard<std::mutex> l(state().lock);
            if (!state().rtsp || !state().rtsp->audioLpcm()) return;
            stream = state().stream;
        }
        if (stream) stream->sender.sendAudio(pcm, frames, timeUs);
    });
    bool ok = rtsp->start();
    {
        std::lock_guard<std::mutex> slock(state().lock);
        state().rtsp = std::move(rtsp);
    }
    // libwfdservice reads element 1 of every out vector (HIDL-era layout): fill both.
    int32_t result = ok ? 0 : -1;
    *status = {result, result};
    *instance = {id, id};
    return ScopedAStatus::ok();
}

#define WFD_LOG_RET(fmt, ...)                       \
    do {                                            \
        ALOGI(fmt, ##__VA_ARGS__);                  \
        *ret = 0;                                   \
        return ScopedAStatus::ok();                 \
    } while (0)

ScopedAStatus Session::destroysession(int64_t i, int32_t* ret) {
    ALOGI("destroysession %lld", (long long)i);
    std::unique_ptr<RtspSource> rtsp;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        rtsp = std::move(state().rtsp);
        state().cb.reset();
        state().videoCb.reset();
        state().stream.reset();
        state().sinkIp.clear();
    }
    rtsp.reset();
    *ret = 0;
    return ScopedAStatus::ok();
}
ScopedAStatus Session::disableUIBCSession(int64_t i, int32_t id, int32_t* ret) {
    WFD_LOG_RET("disableUIBCSession %lld id=%d", (long long)i, id);
}
ScopedAStatus Session::enableUIBCSession(int64_t i, int32_t id, int32_t* ret) {
    WFD_LOG_RET("enableUIBCSession %lld id=%d", (long long)i, id);
}
ScopedAStatus Session::executeRuntimeCmd(int64_t i, WFDRuntimeCommands cmd, int32_t* ret) {
    WFD_LOG_RET("executeRuntimeCmd %lld cmd=%d", (long long)i, (int)cmd);
}
ScopedAStatus Session::getCommonResolutionBitmap(int64_t i, std::vector<int32_t>* status,
                                                 std::vector<int64_t>* bitmap) {
        int64_t cea;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cea = int64_t{1} << state().mode.ceaIndex;
    }
    ALOGI("getCommonResolutionBitmap %lld", (long long)i);
    *status = {0, 0};
    *bitmap = {cea, 0, 0, 0};
    return ScopedAStatus::ok();
}
ScopedAStatus Session::getConfigItems(int64_t i, std::vector<int32_t>* status,
                                      std::vector<std::string>* items) {
    ALOGI("getConfigItems %lld", (long long)i);
    *status = {0, 0};
    *items = {};
    return ScopedAStatus::ok();
}
ScopedAStatus Session::getNegotiatedResolutionBitmap(int64_t i, std::vector<int32_t>* status,
                                                     std::vector<int64_t>* bitmap) {
        int64_t cea;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        cea = int64_t{1} << state().mode.ceaIndex;
    }
    ALOGI("getNegotiatedResolutionBitmap %lld", (long long)i);
    *status = {0, 0};
    *bitmap = {cea, 0, 0, 0};
    return ScopedAStatus::ok();
}
ScopedAStatus Session::getSessionResolution(int64_t i, std::vector<int32_t>* status,
                                            std::vector<int32_t>* width, std::vector<int32_t>* height) {
    VideoMode mode;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        mode = state().mode;
    }
    ALOGI("getSessionResolution %lld -> %dx%d", (long long)i, mode.width, mode.height);
    *status = {0, 0};
    *width = {mode.width, mode.width};
    *height = {mode.height, mode.height};
    return ScopedAStatus::ok();
}
ScopedAStatus Session::negotiateRtpTransportType(int64_t i, int32_t t, int32_t b, int32_t p,
                                                 int32_t* ret) {
    WFD_LOG_RET("negotiateRtpTransportType %lld %d %d %d", (long long)i, t, b, p);
}
ScopedAStatus Session::pause(int64_t i, int32_t* ret) { WFD_LOG_RET("pause %lld", (long long)i); }
ScopedAStatus Session::play(int64_t i, int32_t* ret) {
    bool playing;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        playing = state().playing;
    }
    ALOGI("play %lld (streaming=%d)", (long long)i, playing);
    // The sink sends PLAY on its own after SETUP; confirm again if it already did.
    if (playing) std::thread(onPlay).detach();
    *ret = 0;
    return ScopedAStatus::ok();
}
ScopedAStatus Session::queryTCPSupport(int64_t i, int32_t* ret) {
    ALOGI("queryTCPSupport %lld", (long long)i);
    *ret = -1;  // UDP only
    return ScopedAStatus::ok();
}
ScopedAStatus Session::sendAvFormatChange(int64_t i, int32_t codec, int32_t profile, int32_t level,
                                          int32_t formatType, int64_t value,
                                          const std::vector<int32_t>& resParams, int32_t* ret) {
    WFD_LOG_RET("sendAvFormatChange %lld %d %d %d %d %lld (%zu)", (long long)i, codec, profile, level,
                formatType, (long long)value, resParams.size());
}
ScopedAStatus Session::sendIDRRequest(int64_t i, int32_t* ret) {
    WFD_LOG_RET("sendIDRRequest %lld", (long long)i);
}
ScopedAStatus Session::setAVMode(int64_t i, int32_t mode, int32_t* ret) {
    WFD_LOG_RET("setAVMode %lld %d", (long long)i, mode);
}
ScopedAStatus Session::setBitrateValue(int64_t i, int32_t value, int32_t* ret) {
    WFD_LOG_RET("setBitrateValue %lld %d", (long long)i, value);
}
ScopedAStatus Session::setDecoderLatencyValue(int64_t i, int32_t latency, int32_t* ret) {
    WFD_LOG_RET("setDecoderLatencyValue %lld %d", (long long)i, latency);
}
ScopedAStatus Session::setRtpTransportType(int64_t i, int32_t t, int32_t* ret) {
    WFD_LOG_RET("setRtpTransportType %lld %d", (long long)i, t);
}
ScopedAStatus Session::setSessionResolution(int64_t i, int32_t formatType, int64_t value,
                                            const std::vector<int32_t>& resParams, int32_t* ret) {
    WFD_LOG_RET("setSessionResolution %lld %d %lld (%zu)", (long long)i, formatType, (long long)value,
                resParams.size());
}
ScopedAStatus Session::setUIBCSession(int64_t i, int32_t id, int32_t* ret) {
    WFD_LOG_RET("setUIBCSession %lld %d", (long long)i, id);
}
ScopedAStatus Session::standby(int64_t i, int32_t* ret) { WFD_LOG_RET("standby %lld", (long long)i); }
ScopedAStatus Session::start(int64_t i, int32_t* ret) { WFD_LOG_RET("start %lld", (long long)i); }
ScopedAStatus Session::startUIBCDataPath(int64_t i, int32_t* ret) {
    WFD_LOG_RET("startUIBCDataPath %lld", (long long)i);
}
ScopedAStatus Session::stop(int64_t i, int32_t* ret) { WFD_LOG_RET("stop %lld", (long long)i); }
ScopedAStatus Session::stopUIBCDataPath(int64_t i, int32_t* ret) {
    WFD_LOG_RET("stopUIBCDataPath %lld", (long long)i);
}
ScopedAStatus Session::tcpPlaybackControlCmd(int64_t i, int32_t t, int32_t v, int32_t* ret) {
    WFD_LOG_RET("tcpPlaybackControlCmd %lld %d %d", (long long)i, t, v);
}
ScopedAStatus Session::teardown(int64_t i, bool isRTSP, int32_t* ret) {
    ALOGI("teardown %lld rtsp=%d", (long long)i, isRTSP);
    RtspSource* rtsp;
    {
        std::lock_guard<std::mutex> lock(state().lock);
        state().stream.reset();
        state().sinkIp.clear();
        state().playing = false;
        rtsp = state().rtsp.get();
    }
    if (rtsp && isRTSP) rtsp->triggerTeardown();
    std::thread([] {
        std::string sid = sessionIdString();
        sendEvent("StreamControlCompleted", {sid, "TEARDOWN"});
        sendEvent("SessionStateChanged", {"STOPPED", "0", sid});
    }).detach();
    *ret = 0;
    return ScopedAStatus::ok();
}

}  // namespace hyos::wfd
