// HyOS990: Exynos libmicamera_adapter.so for the Xiaomi MIVI camera framework. The provider
// (provider.cpp) hands the Samsung HAL3 cameras to the framework; this file holds the
// customization (metadata, tag names, image buffers), the platform information holder and the two
// entry points. By At30c, GPL-3.0-or-later.
#include <cstring>
#include <map>
#include <mutex>

#include "log.h"

#include <system/camera_metadata.h>

#include "metadata.h"
#include "micam_adapter/abi.h"
#include "provider.h"
#include "record_format.h"
#include "tags.h"

#define EXPORT __attribute__((visibility("default")))

namespace adapter {

miholder::MiFaceData PlatformInfoHolder::getFaceData(int64_t, int64_t, int8_t, int) {
    miholder::MiFaceData data;
    memset(&data, 0, sizeof(data));
    return data;
}

}  // namespace adapter

namespace hyos::micam {
namespace {

using namespace ::micam;

class Customization final : public adapter::CustomizationIntf {
public:
    std::shared_ptr<adapter::MetaImplBase> createMetadata() override {
        return Metadata::create(nullptr);
    }

    std::shared_ptr<adapter::MetaImplBase> createMetadata(const camera_metadata* meta,
                                                          OwnerShip ownership) override {
        if (meta == nullptr) return Metadata::create(nullptr);
        if (ownership == OWNERSHIP_TAKE) return Metadata::create(const_cast<camera_metadata*>(meta));
        return Metadata::create(clone_camera_metadata(meta));
    }

    int convertNameToId(const char* name, uint32_t* tag) override {
        return tagFromName(name, tag) ? 0 : -1;
    }

    std::shared_ptr<::micam::IImageBuffer> createImageBuffer(const BufferParam& param) override {
        ALOGW("createImageBuffer %s %ux%u format 0x%x: image buffers come in step 5",
              param.name.c_str(), param.width, param.height, param.format);
        return {};
    }
};

class Manager final : public adapter::AdapterManager {
public:
    int Init() override { return 0; }

    adapter::CustomizationIntf* GetCustomization() override { return &customization_; }

    std::shared_ptr<adapter::PlatformInfoHolder> GetHolderInstance() override {
        std::lock_guard lock(lock_);
        if (!holder_) holder_ = std::make_shared<adapter::PlatformInfoHolder>();
        return holder_;
    }

    std::shared_ptr<adapter::FeatureSettingDec> GetFeatureSettingDecisionInstance(
            miFs::FeatureSettingType type) override {
        std::lock_guard lock(lock_);
        auto& decision = decisions_[type];
        if (!decision) decision = std::make_shared<adapter::FeatureSettingDec>();
        return decision;
    }

private:
    std::mutex lock_;
    Customization customization_;
    std::shared_ptr<adapter::PlatformInfoHolder> holder_;
    std::map<int, std::shared_ptr<adapter::FeatureSettingDec>> decisions_;
};

}  // namespace
}  // namespace hyos::micam

EXPORT std::shared_ptr<micam::IMicamProvider> getAdapterProviderInstance() {
    static std::shared_ptr<micam::IMicamProvider> provider = [] {
        ALOGI("HyOS990 Exynos MIVI adapter");
        hyos::micam::installRecordFormatOverride();
        return hyos::micam::createProvider();
    }();
    return provider;
}

extern "C" EXPORT adapter::AdapterManager* GetInstance() {
    // Never destroyed: plugins and the framework keep the pointer until the process exits.
    static auto* manager = new hyos::micam::Manager;
    return manager;
}
