// HyOS990 Wi-Fi Display source session: state shared by the session and track services (one
// source session at a time). By At30c, GPL-3.0-or-later.
#pragma once

#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/IWifiDisplaySessionCb.h>
#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/IWifiDisplaySessionAudioTrackCb.h>
#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/IWifiDisplaySessionVideoTrackCb.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "MfcEncoder.h"
#include "Rtsp.h"
#include "TsRtp.h"

namespace hyos::wfd {

using namespace ::aidl::vendor::qti::hardware::wifidisplaysession_aidl;

// trackObj handed to notifyMediaTrackCreated and echoed back by createMediaTrack.
constexpr int64_t kVideoTrackObj = 0x5644;
constexpr int64_t kAudioTrackObj = 0x4155;

// Video pipeline of a playing session: MFC encoder feeding the TS/RTP sender.
struct Stream {
    MfcEncoder encoder;
    TsRtpSender sender;
};

struct State {
    std::mutex lock;
    std::shared_ptr<IWifiDisplaySessionCb> cb;
    int64_t clientData = 0;
    int64_t instance = 0;
    std::shared_ptr<IWifiDisplaySessionVideoTrackCb> videoCb;
    int64_t videoClientData = 0;
    std::shared_ptr<IWifiDisplaySessionAudioTrackCb> audioCb;
    int64_t audioClientData = 0;
    bool audioTrackAnnounced = false;
    bool audioEnabled = false;
    VideoMode mode;
    bool modeKnown = false;
    bool videoTrackAnnounced = false;
    bool playing = false;
    std::string sinkIp;
    int rtpPort = 0;
    std::unique_ptr<RtspSource> rtsp;
    std::shared_ptr<Stream> stream;
    bool idrRequested = false;
};

State& state();
// Session event to the HyperOS wfdservice64 (IWifiDisplaySessionCb.notify).
void sendEvent(const std::string& name, const std::vector<std::string>& params);
VideoInfo videoInfo(const VideoMode& mode);

}  // namespace hyos::wfd
