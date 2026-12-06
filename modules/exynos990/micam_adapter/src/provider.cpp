// HyOS990: MIVI provider of the Exynos adapter over the Samsung camera HAL3 module.
// By At30c, GPL-3.0-or-later.
//
// Start-up follows the AOSP legacy camera provider (CameraProvider/CameraModule, Apache-2.0):
// dlopen the module, init() (module API 2.4+), install its vendor tags, set_callbacks, then
// get_number_of_cameras and get_camera_info. The vendor tags handed to the framework are the
// Samsung sections (ids unchanged) followed by the Xiaomi sections of hyos_micam.conf (new
// section numbers after the Samsung ones). Each configured camera gets the Samsung
// characteristics plus the configured Xiaomi values, listed in availableCharacteristicsKeys.
#include "provider.h"
#include "session.h"

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>

#include "log.h"

#include <hardware/camera_common.h>
#include <system/camera_metadata.h>

#include "config.h"
#include "metadata.h"
#include "tags.h"

#ifndef CONFIG_PATH
#define CONFIG_PATH "/vendor/etc/hyos_micam.conf"
#endif

namespace hyos::micam {
namespace {

using namespace ::micam;

constexpr const char* kRoleTag = "com.xiaomi.cameraid.role.cameraId";
constexpr const char* kRolesTag = "com.xiaomi.cameraid.role.cameraIds";
// Section numbers of the core's own vendor tags (mihal::getExtendGlobalSections, 0xF000xxxx).
constexpr uint32_t kCoreSection = 0xF000;

int toStatus(int err) {
    switch (err) {
        case 0: return OK;
        case -ENOSYS: return OPERATION_NOT_SUPPORTED;
        case -EBUSY: return CAMERA_IN_USE;
        case -EUSERS: return MAX_CAMERAS_IN_USE;
        case -EINVAL: return ILLEGAL_ARGUMENT;
        default: return INTERNAL_ERROR;
    }
}

std::shared_ptr<MiMetadata> wrap(const camera_metadata_t* meta) {
    camera_metadata_t* copy = clone_camera_metadata(meta);
    if (copy == nullptr) return nullptr;
    return std::make_shared<MiMetadata>(Metadata::create(copy));
}

class Provider;
Provider* gProvider;  // for the C module callbacks; the provider is a process singleton

struct CameraState {
    int id = 0;
    int role = 0;
    int resourceCost = 100;
    std::vector<int> conflicting;
    camera_metadata_t* characteristics = nullptr;  // owned
};

class Device final : public IMicamDevice {
public:
    Device(camera_module_t* module, const CameraState* state) : module_(module), state_(state) {}

    int getResourceCost(CameraResourceCost& cost) override {
        cost.resourceCost = state_->resourceCost;
        cost.conflictingDevices = state_->conflicting;
        return OK;
    }

    int getCameraCharacteristics(std::shared_ptr<MiMetadata>& characteristics) override {
        characteristics = wrap(state_->characteristics);
        return characteristics ? OK : INTERNAL_ERROR;
    }

    int setTorchMode(TorchMode mode) override {
        if (module_->set_torch_mode == nullptr) return OPERATION_NOT_SUPPORTED;
        std::string id = std::to_string(state_->id);
        int err = module_->set_torch_mode(id.c_str(), mode == TorchMode::ON);
        if (err != 0) ALOGW("camera %d: set_torch_mode %d: %d", state_->id, static_cast<int>(mode), err);
        return toStatus(err);
    }

    int open(const std::shared_ptr<IMicamDeviceCallback>& callback,
             std::shared_ptr<IMicamDeviceSession>& session) override {
        int status = OK;
        session = openSession(module_, state_->id, callback, &status);
        return status;
    }

    int dumpState(int fd, const std::vector<std::string>&) override {
        dprintf(fd, "HyOS990 Exynos camera %d: Xiaomi role %d, %zu characteristics entries\n",
                state_->id, state_->role, get_camera_metadata_entry_count(state_->characteristics));
        return OK;
    }

    int getPhysicalCameraCharacteristics(int id,
                                         std::shared_ptr<MiMetadata>& characteristics) override {
        characteristics.reset();
        if (module_->common.module_api_version < CAMERA_MODULE_API_VERSION_2_5 ||
            module_->get_physical_camera_info == nullptr) {
            return OPERATION_NOT_SUPPORTED;
        }
        camera_metadata_t* meta = nullptr;
        int err = module_->get_physical_camera_info(id, &meta);
        if (err != 0 || meta == nullptr) {
            ALOGW("camera %d: get_physical_camera_info(%d): %d", state_->id, id, err);
            return ILLEGAL_ARGUMENT;
        }
        characteristics = wrap(meta);
        return characteristics ? OK : INTERNAL_ERROR;
    }

    int isStreamCombinationSupported(const StreamConfiguration& config, bool& supported) override {
        supported = false;
        if (module_->common.module_api_version < CAMERA_MODULE_API_VERSION_2_5 ||
            module_->is_stream_combination_supported == nullptr) {
            return OPERATION_NOT_SUPPORTED;
        }
        std::vector<camera_stream_t> streams;
        std::vector<std::string> strings;
        toCameraStreams(config, streams, strings);
        camera_stream_combination_t combination = {};
        combination.num_streams = static_cast<uint32_t>(streams.size());
        combination.streams = streams.data();
        combination.operation_mode = toHalOperationMode(config.operationMode);
        int err = module_->is_stream_combination_supported(state_->id, &combination);
        if (err == 0) supported = true;
        return err == 0 || err == -EINVAL ? OK : toStatus(err);
    }

    int turnOnTorchWithStrengthLevel(int) override { return OPERATION_NOT_SUPPORTED; }

    int getTorchStrengthLevel(int& level) override {
        level = 0;
        return OPERATION_NOT_SUPPORTED;
    }

private:
    camera_module_t* module_;
    const CameraState* state_;
};

class Provider final : public IMicamProvider {
public:
    Provider() {
        gProvider = this;
        Config config;
        loadConfig(CONFIG_PATH, config);
        if (!loadModule(config.module)) {
            ALOGE("no Samsung camera module: the provider lists no camera");
            return;
        }
        buildVendorTags(config);
        callbacks_.camera_device_status_change = onDeviceStatus;
        callbacks_.torch_mode_status_change = onTorchStatus;
        if (module_->set_callbacks != nullptr) {
            int err = module_->set_callbacks(&callbacks_);
            if (err != 0) ALOGW("set_callbacks: %d", err);
        }
        int count = module_->get_number_of_cameras();
        ALOGI("Samsung module: API 0x%x, %d public cameras", module_->common.module_api_version,
              count);
        for (const auto& camera : config.cameras) addCamera(config, camera);
        ALOGI("%zu cameras handed to the framework", cameras_.size());
    }

    int setCallback(const std::shared_ptr<IMicamProviderCallback>& callback) override {
        std::lock_guard lock(callbackLock_);
        callback_ = callback;
        ALOGI("setCallback %p", callback.get());
        return OK;
    }

    int getVendorTags(std::vector<VendorTagSection>& sections) override {
        sections = sections_;
        return OK;
    }

    int getCameraIdList(std::vector<int>& ids) override {
        ids.clear();
        for (const auto& camera : cameras_) ids.push_back(camera->id);
        return OK;
    }

    int getDeviceInterface(int id, std::shared_ptr<IMicamDevice>& device) override {
        device.reset();
        std::lock_guard lock(devicesLock_);
        for (const auto& camera : cameras_) {
            if (camera->id != id) continue;
            auto& slot = devices_[id];
            if (!slot) slot = std::make_shared<Device>(module_, camera.get());
            device = slot;
            return OK;
        }
        ALOGW("getDeviceInterface(%d): unknown camera", id);
        return ILLEGAL_ARGUMENT;
    }

    int notifyDeviceStateChange(DeviceState state) override {
        if (module_ != nullptr && module_->common.module_api_version >= CAMERA_MODULE_API_VERSION_2_5 &&
            module_->notify_device_state_change != nullptr) {
            module_->notify_device_state_change(static_cast<uint64_t>(state));
        }
        return OK;
    }

    int getConcurrentStreamingCameraIds(std::vector<std::vector<int>>& ids) override {
        ids.clear();
        return OK;
    }

    int isConcurrentStreamCombinationSupported(std::vector<CameraIdAndStreamCombination>&,
                                               bool& supported) override {
        supported = false;
        return OK;
    }

    // The core calls this at start-up with our sections plus its own (0xF000xxxx).
    int overrideVendorTagSection(std::vector<VendorTagSection>& sections) override {
        setVendorSections(sections);
        return OK;
    }

private:
    bool loadModule(const std::string& path) {
        void* handle = dlopen(path.c_str(), RTLD_NOW);
        if (handle == nullptr) {
            ALOGE("dlopen %s: %s", path.c_str(), dlerror());
            return false;
        }
        auto* module = static_cast<camera_module_t*>(dlsym(handle, HAL_MODULE_INFO_SYM_AS_STR));
        if (module == nullptr || module->get_number_of_cameras == nullptr ||
            module->get_camera_info == nullptr) {
            ALOGE("%s is not a camera module", path.c_str());
            dlclose(handle);
            return false;
        }
        if (module->common.module_api_version >= CAMERA_MODULE_API_VERSION_2_4 &&
            module->init != nullptr) {
            int err = module->init();
            if (err != 0) {
                ALOGE("%s: init: %d", path.c_str(), err);
                return false;
            }
        }
        module_ = module;
        ALOGI("loaded %s (%s, %s)", path.c_str(), module->common.name, module->common.author);
        return true;
    }

    // Samsung sections (ids kept) + Xiaomi sections (new numbers), installed at once so the
    // Samsung module and our characteristics edits can resolve every tag type.
    void buildVendorTags(const Config& config) {
        std::map<std::string, size_t> sectionIndex;
        std::set<std::string> names;
        uint32_t lastSection = (CAMERA_METADATA_VENDOR_TAG_BOUNDARY >> 16) - 1;
        if (module_->get_vendor_tag_ops != nullptr) {
            vendor_tag_ops_t ops = {};
            module_->get_vendor_tag_ops(&ops);
            int count = ops.get_tag_count != nullptr ? ops.get_tag_count(&ops) : 0;
            std::vector<uint32_t> tags(count > 0 ? count : 0);
            if (count > 0) ops.get_all_tags(&ops, tags.data());
            for (uint32_t tag : tags) {
                const char* section = ops.get_section_name(&ops, tag);
                const char* name = ops.get_tag_name(&ops, tag);
                int type = ops.get_tag_type(&ops, tag);
                if (section == nullptr || name == nullptr || type < 0) continue;
                auto [it, added] = sectionIndex.emplace(section, sections_.size());
                if (added) sections_.push_back({section, {}});
                sections_[it->second].tags.push_back({tag, name, type});
                names.insert(std::string(section) + "." + name);
                lastSection = std::max(lastSection, tag >> 16);
            }
            ALOGI("Samsung vendor tags: %d in %zu sections", count, sections_.size());
        }
        // Xiaomi sections: one per distinct prefix, numbered after the Samsung ones.
        std::map<std::string, size_t> xiaomiIndex;
        size_t first = sections_.size(), skipped = 0;
        for (const auto& tag : config.tags) {
            if (names.count(tag.name) != 0) {
                ++skipped;
                continue;
            }
            size_t dot = tag.name.rfind('.');
            std::string section = tag.name.substr(0, dot);
            auto [it, added] = xiaomiIndex.emplace(section, sections_.size());
            if (added) {
                uint32_t number = lastSection + 1 + static_cast<uint32_t>(sections_.size() - first);
                if (number >= kCoreSection) {
                    ALOGE("too many vendor tag sections; %s and later dropped", section.c_str());
                    break;
                }
                sections_.push_back({section, {}});
            }
            auto& target = sections_[it->second];
            uint32_t number = lastSection + 1 + static_cast<uint32_t>(it->second - first);
            target.tags.push_back({(number << 16) | static_cast<uint32_t>(target.tags.size()),
                                   tag.name.substr(dot + 1), tag.type});
        }
        ALOGI("Xiaomi vendor tags: %zu sections, %zu tags already in the Samsung table",
              sections_.size() - first, skipped);
        setVendorSections(sections_);
    }

    void addCamera(const Config& config, const Config::Camera& camera) {
        camera_info info = {};
        int err = module_->get_camera_info(camera.id, &info);
        if (err != 0 || info.static_camera_characteristics == nullptr) {
            ALOGE("camera %d: get_camera_info: %d; skipped", camera.id, err);
            return;
        }
        auto state = std::make_unique<CameraState>();
        state->id = camera.id;
        state->role = camera.role;
        state->resourceCost = info.resource_cost;
        for (size_t i = 0; i < info.conflicting_devices_length; ++i) {
            if (info.conflicting_devices != nullptr && info.conflicting_devices[i] != nullptr) {
                state->conflicting.push_back(atoi(info.conflicting_devices[i]));
            }
        }
        Metadata meta(clone_camera_metadata(info.static_camera_characteristics));
        std::vector<int32_t> added;
        auto put = [&](const std::string& name, const void* data, int type, size_t count) {
            uint32_t tag;
            if (!tagFromName(name.c_str(), &tag)) return;
            if (meta.update(tag, const_cast<void*>(data), type, count) != 0) {
                ALOGW("camera %d: cannot set %s", camera.id, name.c_str());
                return;
            }
            added.push_back(static_cast<int32_t>(tag));
        };
        for (const auto& copy : config.copies) {
            if (copy.camera != -1 && copy.camera != camera.id) continue;
            uint32_t source;
            camera_metadata_ro_entry_t entry;
            if (!tagFromName(copy.source.c_str(), &source) ||
                find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), source, &entry) != 0) {
                continue;
            }
            // Copy out first: update() may move the buffer the entry points into.
            size_t size = entry.count * camera_metadata_type_size[entry.type];
            std::vector<uint8_t> data(entry.data.u8, entry.data.u8 + size);
            put(copy.tag, data.data(), entry.type, entry.count);
        }
        for (const auto& set : config.sets) {
            if (set.camera == -1 || set.camera == camera.id) {
                put(set.tag, set.data.data(), set.type, set.count);
            }
        }
        const int32_t role = camera.role;
        put(kRoleTag, &role, TYPE_INT32, 1);
        put(kRolesTag, &role, TYPE_INT32, 1);
        // The MIVI core manages the app's buffers itself (MiHal3BufferMgr asks cameraserver
        // through requestStreamBuffers), which cameraserver allows only for devices declaring HAL
        // buffer management; the Samsung HAL3 does not (05/12/2026: "does not support HAL buffer
        // management for stream id 0", the stream marked BROKEN and the preview stopped after 12
        // requests). Between the adapter and the Samsung HAL, buffers stay request-provided.
        const uint8_t bufferManagement = ANDROID_INFO_SUPPORTED_BUFFER_MANAGEMENT_VERSION_HIDL_DEVICE_3_5;
        if (meta.update(ANDROID_INFO_SUPPORTED_BUFFER_MANAGEMENT_VERSION,
                        const_cast<uint8_t*>(&bufferManagement), TYPE_BYTE, 1) == 0) {
            added.push_back(static_cast<int32_t>(ANDROID_INFO_SUPPORTED_BUFFER_MANAGEMENT_VERSION));
        }
        // List the added keys as public characteristics (the app reads only listed keys).
        camera_metadata_ro_entry_t keys;
        if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(),
                                          ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, &keys) == 0) {
            std::vector<int32_t> all(keys.data.i32, keys.data.i32 + keys.count);
            for (int32_t tag : added) {
                if (std::find(all.begin(), all.end(), tag) == all.end()) all.push_back(tag);
            }
            meta.update(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, all.data(), TYPE_INT32,
                        all.size());
        }
        state->characteristics = meta.toAndroidMetaReleaseImpl();
        ALOGI("camera %d: role %d, cost %d, %zu Xiaomi values, %zu entries", camera.id, camera.role,
              state->resourceCost, added.size(),
              get_camera_metadata_entry_count(state->characteristics));
        cameras_.push_back(std::move(state));
    }

    bool known(int id) const {
        for (const auto& camera : cameras_) {
            if (camera->id == id) return true;
        }
        return false;
    }

    static void onDeviceStatus(const camera_module_callbacks_t*, int id, int status) {
        Provider* self = gProvider;
        if (self == nullptr || !self->known(id)) return;
        std::shared_ptr<IMicamProviderCallback> callback;
        {
            std::lock_guard lock(self->callbackLock_);
            callback = self->callback_;
        }
        ALOGI("camera %d: device status %d", id, status);
        if (callback) callback->cameraDeviceStatusChange(id, static_cast<CameraDeviceStatus>(status));
    }

    static void onTorchStatus(const camera_module_callbacks_t*, const char* cameraId, int status) {
        Provider* self = gProvider;
        if (self == nullptr || cameraId == nullptr) return;
        int id = atoi(cameraId);
        if (!self->known(id)) return;
        std::shared_ptr<IMicamProviderCallback> callback;
        {
            std::lock_guard lock(self->callbackLock_);
            callback = self->callback_;
        }
        ALOGI("camera %d: torch status %d", id, status);
        if (callback) callback->torchModeStatusChange(id, static_cast<TorchModeStatus>(status));
    }

    camera_module_t* module_ = nullptr;
    camera_module_callbacks_t callbacks_ = {};
    std::vector<VendorTagSection> sections_;
    std::vector<std::unique_ptr<CameraState>> cameras_;  // never freed (devices keep pointers)
    std::mutex devicesLock_;
    std::map<int, std::shared_ptr<Device>> devices_;
    std::mutex callbackLock_;
    std::shared_ptr<IMicamProviderCallback> callback_;
};

}  // namespace

std::shared_ptr<IMicamProvider> createProvider() {
    return std::make_shared<Provider>();
}

}  // namespace hyos::micam
