// HyOS990 Wi-Fi Display source session: IWifiDisplaySession, the entry point the HyperOS
// wfdservice64 (libwfdservice WiFiDisplaySessionHalHelper) calls for a Miracast source session.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/BnWifiDisplaySession.h>

#include <map>
#include <memory>
#include <mutex>

namespace hyos::wfd {

using namespace ::aidl::vendor::qti::hardware::wifidisplaysession_aidl;
using ::ndk::ScopedAStatus;

class SourceSession;

class Session : public BnWifiDisplaySession {
  public:
    ScopedAStatus createSession(const std::shared_ptr<IWifiDisplaySessionCb>& cb, int64_t clientData,
                                const DeviceInfo& local, const DeviceInfo& peer,
                                std::vector<int32_t>* status, std::vector<int64_t>* instance) override;
    ScopedAStatus destroysession(int64_t instance, int32_t* ret) override;
    ScopedAStatus disableUIBCSession(int64_t instance, int32_t id, int32_t* ret) override;
    ScopedAStatus enableUIBCSession(int64_t instance, int32_t id, int32_t* ret) override;
    ScopedAStatus executeRuntimeCmd(int64_t instance, WFDRuntimeCommands cmd, int32_t* ret) override;
    ScopedAStatus getCommonResolutionBitmap(int64_t instance, std::vector<int32_t>* status,
                                            std::vector<int64_t>* bitmap) override;
    ScopedAStatus getConfigItems(int64_t instance, std::vector<int32_t>* status,
                                 std::vector<std::string>* items) override;
    ScopedAStatus getNegotiatedResolutionBitmap(int64_t instance, std::vector<int32_t>* status,
                                                std::vector<int64_t>* bitmap) override;
    ScopedAStatus getSessionResolution(int64_t instance, std::vector<int32_t>* status,
                                       std::vector<int32_t>* width, std::vector<int32_t>* height) override;
    ScopedAStatus negotiateRtpTransportType(int64_t instance, int32_t transportType,
                                            int32_t bufferLengthMs, int32_t port, int32_t* ret) override;
    ScopedAStatus pause(int64_t instance, int32_t* ret) override;
    ScopedAStatus play(int64_t instance, int32_t* ret) override;
    ScopedAStatus queryTCPSupport(int64_t instance, int32_t* ret) override;
    ScopedAStatus sendAvFormatChange(int64_t instance, int32_t codec, int32_t profile, int32_t level,
                                     int32_t formatType, int64_t value,
                                     const std::vector<int32_t>& resParams, int32_t* ret) override;
    ScopedAStatus sendIDRRequest(int64_t instance, int32_t* ret) override;
    ScopedAStatus setAVMode(int64_t instance, int32_t mode, int32_t* ret) override;
    ScopedAStatus setBitrateValue(int64_t instance, int32_t value, int32_t* ret) override;
    ScopedAStatus setDecoderLatencyValue(int64_t instance, int32_t latency, int32_t* ret) override;
    ScopedAStatus setRtpTransportType(int64_t instance, int32_t transportType, int32_t* ret) override;
    ScopedAStatus setSessionResolution(int64_t instance, int32_t formatType, int64_t value,
                                       const std::vector<int32_t>& resParams, int32_t* ret) override;
    ScopedAStatus setUIBCSession(int64_t instance, int32_t id, int32_t* ret) override;
    ScopedAStatus standby(int64_t instance, int32_t* ret) override;
    ScopedAStatus start(int64_t instance, int32_t* ret) override;
    ScopedAStatus startUIBCDataPath(int64_t instance, int32_t* ret) override;
    ScopedAStatus stop(int64_t instance, int32_t* ret) override;
    ScopedAStatus stopUIBCDataPath(int64_t instance, int32_t* ret) override;
    ScopedAStatus tcpPlaybackControlCmd(int64_t instance, int32_t cmdType, int32_t cmdVal,
                                        int32_t* ret) override;
    ScopedAStatus teardown(int64_t instance, bool isRTSP, int32_t* ret) override;

  private:
    std::mutex mLock;
    int64_t mNextInstance = 1;
};

}  // namespace hyos::wfd
