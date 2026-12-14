// HyOS990 Wi-Fi Display source session: media track services (video, audio, image) that the
// HyperOS wfdservice64 opens after notifyMediaTrackCreated. By At30c, GPL-3.0-or-later.
#pragma once

#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/BnWifiDisplaySessionAudioTrack.h>
#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/BnWifiDisplaySessionImageTrack.h>
#include <aidl/vendor/qti/hardware/wifidisplaysession_aidl/BnWifiDisplaySessionVideoTrack.h>

#include <mutex>

namespace hyos::wfd {

using namespace ::aidl::vendor::qti::hardware::wifidisplaysession_aidl;
using ::aidl::android::hardware::common::NativeHandle;
using ::ndk::ScopedAStatus;

class VideoTrack : public BnWifiDisplaySessionVideoTrack {
  public:
    ScopedAStatus createMediaTrack(int64_t trackObj, int64_t clientData,
                                   const std::shared_ptr<IWifiDisplaySessionVideoTrackCb>& cb,
                                   std::vector<int64_t>* status, std::vector<int64_t>* instance,
                                   const std::string& name) override;
    ScopedAStatus destroyMediaTrack(int64_t instance) override;
    ScopedAStatus encode(int64_t instance, const NativeHandle& buffer, const SampleInfo& info,
                         int32_t* ret) override;
    ScopedAStatus getTrackInfo(int64_t instance, std::vector<int32_t>* status, MediaInfo* info) override;

  private:
    std::mutex mLock;
    uint64_t mFrames = 0;
    bool mStreamFailed = false;
};

class AudioTrack : public BnWifiDisplaySessionAudioTrack {
  public:
    ScopedAStatus createMediaTrack(int64_t trackObj, int64_t clientData,
                                   const std::shared_ptr<IWifiDisplaySessionAudioTrackCb>& cb,
                                   std::vector<int64_t>* status, std::vector<int64_t>* instance,
                                   const std::string& name) override;
    ScopedAStatus destroyMediaTrack(int64_t instance) override;
    ScopedAStatus getTrackInfo(int64_t instance, std::vector<int32_t>* status, MediaInfo* info) override;
    ScopedAStatus setProxyAvailability(int64_t instance, bool available) override;
    ScopedAStatus setProxyInvalid(int64_t instance) override;
};

class ImageTrack : public BnWifiDisplaySessionImageTrack {
  public:
    ScopedAStatus clearOverlays(int64_t instance, int32_t* ret) override;
    ScopedAStatus createMediaTrack(int64_t trackObj, int64_t clientData,
                                   const std::shared_ptr<IWifiDisplaySessionImageTrackCb>& cb,
                                   std::vector<int64_t>* status, std::vector<int64_t>* instance,
                                   const std::string& name) override;
    ScopedAStatus destroyMediaTrack(int64_t instance) override;
    ScopedAStatus encode(int64_t instance, const NativeHandle& buffer, const SampleInfo& info,
                         int32_t* ret) override;
    ScopedAStatus getTrackInfo(int64_t instance, std::vector<int32_t>* status, MediaInfo* info) override;
};

}  // namespace hyos::wfd
