/*
 * HyOS990: second camera provider (ICameraProvider/internal/1) inside hyos_micam_service. It serves only
 * the Samsung secure face camera (camera 5 of the Samsung HAL3 module: front, SECURE_IMAGE_DATA only,
 * samsung.android.control.availableFaceLockFpsRange) straight from the module the MIVI adapter already
 * loaded, so the protected frames never go through the MIVI core. cameraserver shows a camera whose only
 * capability is SECURE_IMAGE_DATA to vendor clients only (the Samsung face HAL), never to apps.
 *
 * The camera is announced as "device@1.1/internal/10" (the MIVI provider uses ids 0-5, the face HAL skips ids above 19) and opened as
 * HAL camera 5. The module is not initialized again and gets no callbacks from here: init, set_callbacks
 * and notify_device_state_change belong to the MIVI side, and the process-wide vendor tag descriptor set
 * by the camera wrapper is kept (this provider only reports the Samsung tag sections to cameraserver).
 *
 * Based on the LineageOS Samsung AIDL camera provider (hardware/samsung aidl/camera/provider/
 * CameraProvider.cpp, Copyright (C) 2024 The LineageOS Project, Apache-2.0); the device and session
 * classes are the LineageOS ones, unchanged. HyOS990 parts by At30c, Apache-2.0.
 */
#define LOG_TAG "HyosSecureCamera"

#include <CameraDevice.h>
#include <SamsungCameraModule.h>
#include <VendorTagDescriptor.h>
#include <convert.h>

#include <aidl/android/hardware/camera/common/CameraMetadataType.h>
#include <aidl/android/hardware/camera/common/VendorTagSection.h>
#include <aidl/android/hardware/camera/provider/BnCameraProvider.h>
#include <android/binder_manager.h>
#include <dlfcn.h>
#include <hardware/camera_common.h>
#include <log/log.h>
#include <stdlib.h>
#include <unistd.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Set by the patched AOSP CameraModule::init (patches/0001): skip camera_module->init().
extern "C" int hyos_camera_module_preinitialized;

namespace hyos {

using ::aidl::android::hardware::camera::common::CameraDeviceStatus;
using ::aidl::android::hardware::camera::common::CameraMetadataType;
using ::aidl::android::hardware::camera::common::Status;
using ::aidl::android::hardware::camera::common::VendorTag;
using ::aidl::android::hardware::camera::common::VendorTagSection;
using ::aidl::android::hardware::camera::device::ICameraDevice;
using ::aidl::android::hardware::camera::provider::BnCameraProvider;
using ::aidl::android::hardware::camera::provider::CameraIdAndStreamCombination;
using ::aidl::android::hardware::camera::provider::ConcurrentCameraIdCombination;
using ::aidl::android::hardware::camera::provider::ICameraProviderCallback;
using ::android::sp;
using ::android::SortedVector;
using ::android::String8;
using ::android::hardware::camera::common::helper::SamsungCameraModule;
using ::android::hardware::camera::common::helper::VendorTagDescriptor;
using ::android::hardware::camera::device::implementation::CameraDevice;
using ::android::hardware::camera::device::implementation::fromStatus;

constexpr const char* kModulePath = "/vendor/lib64/hw/camera.exynos990.so";
constexpr int kHalCameraId = 5;
// The Samsung face HAL skips cameras whose id is above 19 (CameraSearchTag::skipCameraID: stoi(id) > 19),
// and the MIVI provider uses 0-5.
constexpr const char* kPublicCameraId = "10";
// Test switches (24/12/2026, the camera app reset with this provider registered): the first file keeps
// the provider from starting, the second makes it report no vendor tag sections to cameraserver.
constexpr const char* kOffSwitch = "/data/vendor/camera/hyos_seccam_off";
constexpr const char* kNoTagsSwitch = "/data/vendor/camera/hyos_seccam_notags";

class SecureCameraProvider : public BnCameraProvider {
  public:
    explicit SecureCameraProvider(camera_module_t* rawModule) {
        mModule = new SamsungCameraModule(rawModule);
        hyos_camera_module_preinitialized = 1;
        int err = mModule->init();  // only the camera count and the info cache, see the patch
        if (err != 0) {
            ALOGE("camera module init failed: %d", err);
            mModule.clear();
            return;
        }
        if (access(kNoTagsSwitch, F_OK) == 0) {
            ALOGI("%s present: no vendor tag sections reported", kNoTagsSwitch);
        } else {
            setUpVendorSections();
        }
        struct camera_info info = {};
        if (mModule->getCameraInfo(kHalCameraId, &info) != 0 || info.static_camera_characteristics == nullptr) {
            ALOGE("no camera_info for HAL camera %d", kHalCameraId);
            mModule.clear();
            return;
        }
        mDeviceName = "device@" + CameraDevice::kDeviceVersion + "/internal/" + kPublicCameraId;
        // CameraDevice keeps a reference to this list (conflicting device names); it names the HAL id.
        mCameraDeviceNames.add(std::make_pair(std::to_string(kHalCameraId), mDeviceName));
        ALOGI("serving HAL camera %d as %s (facing %d)", kHalCameraId, mDeviceName.c_str(), info.facing);
    }

    bool ok() const { return mModule != nullptr; }

    ndk::ScopedAStatus setCallback(const std::shared_ptr<ICameraProviderCallback>& callback) override {
        std::lock_guard<std::mutex> lock(mLock);
        mCallback = callback;
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus getVendorTags(std::vector<VendorTagSection>* out) override {
        if (out == nullptr) return fromStatus(Status::ILLEGAL_ARGUMENT);
        *out = mVendorTagSections;
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus getCameraIdList(std::vector<std::string>* out) override {
        if (out == nullptr) return fromStatus(Status::ILLEGAL_ARGUMENT);
        *out = {mDeviceName};
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus getCameraDeviceInterface(const std::string& name,
                                                std::shared_ptr<ICameraDevice>* out) override {
        if (out == nullptr) return fromStatus(Status::ILLEGAL_ARGUMENT);
        if (name != mDeviceName) {
            ALOGE("unknown camera device %s", name.c_str());
            *out = nullptr;
            return fromStatus(Status::ILLEGAL_ARGUMENT);
        }
        auto device = ndk::SharedRefBase::make<CameraDevice>(mModule, std::to_string(kHalCameraId),
                                                             mCameraDeviceNames);
        if (device == nullptr || device->isInitFailed()) {
            ALOGE("camera device %s init failed", name.c_str());
            *out = nullptr;
            return fromStatus(Status::INTERNAL_ERROR);
        }
        *out = device;
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus notifyDeviceStateChange(int64_t state) override {
        // The MIVI provider forwards the fold/device state to the module; doing it twice is pointless.
        ALOGV("device state 0x%llx (not forwarded)", static_cast<unsigned long long>(state));
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus getConcurrentCameraIds(std::vector<ConcurrentCameraIdCombination>* out) override {
        if (out == nullptr) return fromStatus(Status::ILLEGAL_ARGUMENT);
        *out = {};
        return fromStatus(Status::OK);
    }

    ndk::ScopedAStatus isConcurrentStreamCombinationSupported(const std::vector<CameraIdAndStreamCombination>&,
                                                              bool* out) override {
        if (out == nullptr) return fromStatus(Status::ILLEGAL_ARGUMENT);
        *out = false;
        return fromStatus(Status::OK);
    }

  private:
    // The Samsung tag sections, read from the module's vendor tag ops without touching the global
    // descriptor (LineageOS CameraProvider::setUpVendorTags minus setAsGlobalVendorTagDescriptor).
    void setUpVendorSections() {
        if (!mModule->isVendorTagDefined()) return;
        vendor_tag_ops_t ops = vendor_tag_ops_t();
        mModule->getVendorTagOps(&ops);
        if (ops.get_tag_count == nullptr || ops.get_all_tags == nullptr || ops.get_section_name == nullptr ||
            ops.get_tag_name == nullptr || ops.get_tag_type == nullptr) {
            ALOGE("vendor tag ops incomplete, no vendor tags");
            return;
        }
        sp<VendorTagDescriptor> desc;
        if (VendorTagDescriptor::createDescriptorFromOps(&ops, desc) != 0) {
            ALOGE("could not read the vendor tags");
            return;
        }
        const SortedVector<String8>* sections = desc->getAllSectionNames();
        size_t numSections = sections->size();
        std::vector<std::vector<VendorTag>> bySection(numSections);
        int count = desc->getTagCount();
        std::vector<uint32_t> tags(count);
        desc->getTagArray(tags.data());
        for (int i = 0; i < count; i++) {
            VendorTag tag;
            tag.tagId = tags[i];
            tag.tagName = desc->getTagName(tags[i]);
            tag.tagType = static_cast<CameraMetadataType>(desc->getTagType(tags[i]));
            bySection[desc->getSectionIndex(tags[i])].push_back(tag);
        }
        mVendorTagSections.resize(numSections);
        for (size_t s = 0; s < numSections; s++) {
            mVendorTagSections[s].sectionName = (*sections)[s].c_str();
            mVendorTagSections[s].tags = bySection[s];
        }
        ALOGI("%d Samsung vendor tags in %zu sections", count, numSections);
    }

    sp<SamsungCameraModule> mModule;
    std::string mDeviceName;
    SortedVector<std::pair<std::string, std::string>> mCameraDeviceNames;
    std::vector<VendorTagSection> mVendorTagSections;
    std::mutex mLock;
    std::shared_ptr<ICameraProviderCallback> mCallback;
};

}  // namespace hyos

// Called by hyos_micam_service after the MIVI provider is registered (the Samsung module is loaded and
// initialized by then). Returns 0 when ICameraProvider/internal/1 is registered.
extern "C" __attribute__((visibility("default"))) int hyos_secure_camera_start(void) {
    if (getenv("HYOS_SECURE_CAMERA_OFF") != nullptr) return 1;
    if (access(hyos::kOffSwitch, F_OK) == 0) {
        ALOGI("%s present: not started", hyos::kOffSwitch);
        return 1;
    }
    void* lib = dlopen(hyos::kModulePath, RTLD_NOW | RTLD_NOLOAD);
    if (lib == nullptr) {
        ALOGE("the Samsung camera module is not loaded in this process (%s)", dlerror());
        return -1;
    }
    auto* raw = static_cast<camera_module_t*>(dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR));
    if (raw == nullptr) {
        ALOGE("no %s in %s", HAL_MODULE_INFO_SYM_AS_STR, hyos::kModulePath);
        return -1;
    }
    static std::shared_ptr<hyos::SecureCameraProvider> provider =
            ndk::SharedRefBase::make<hyos::SecureCameraProvider>(raw);
    if (!provider->ok()) return -1;
    const std::string name = std::string(hyos::SecureCameraProvider::descriptor) + "/internal/1";
    binder_exception_t ret = AServiceManager_addService(provider->asBinder().get(), name.c_str());
    if (ret != EX_NONE) {
        ALOGE("could not register %s: %d", name.c_str(), ret);
        return -1;
    }
    ALOGI("registered %s", name.c_str());
    return 0;
}
