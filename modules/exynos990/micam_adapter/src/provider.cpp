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
    int id = 0;  // framework id (config "camera ... <as>")
    int role = 0;
    int resourceCost = 100;
    std::vector<int> conflicting;  // framework ids
    SessionOptions session;  // Samsung id, set_parameters string, seamless zoom
    camera_metadata_t* characteristics = nullptr;  // owned
    // A logical camera of two Samsung cameras (config "logical"): the slave's session, the
    // slave's physical id, and the characteristics of each physical id (not owned: another
    // camera's or the module's, both kept for the process lifetime).
    bool logical = false;
    SessionOptions slave;
    int slavePhysicalId = -1;
    std::map<int, const camera_metadata_t*> physicalCharacteristics;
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
        std::string id = std::to_string(state_->session.halId);
        int err = module_->set_torch_mode(id.c_str(), mode == TorchMode::ON);
        if (err != 0) ALOGW("camera %d: set_torch_mode %d: %d", state_->id, static_cast<int>(mode), err);
        return toStatus(err);
    }

    int open(const std::shared_ptr<IMicamDeviceCallback>& callback,
             std::shared_ptr<IMicamDeviceSession>& session) override {
        int status = OK;
        if (state_->logical) {
            session = openDualSession(module_, state_->session, state_->slave, state_->slavePhysicalId, callback,
                                      &status);
        } else {
            session = openSession(module_, state_->session, callback, &status);
        }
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
        if (state_->logical) {
            auto it = state_->physicalCharacteristics.find(id);
            if (it == state_->physicalCharacteristics.end()) {
                ALOGW("camera %d: no physical camera %d", state_->id, id);
                return ILLEGAL_ARGUMENT;
            }
            characteristics = wrap(it->second);
            return characteristics ? OK : INTERNAL_ERROR;
        }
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
        if (state_->logical) {
            // Two Samsung sessions; the master and the slave check their own streams at
            // configuration. Refusing here would hide the portrait mode.
            supported = true;
            return OK;
        }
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
        int err = module_->is_stream_combination_supported(state_->session.halId, &combination);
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
        for (const auto& logical : config.logicals) addLogical(config, logical);
        ALOGI("%zu cameras handed to the framework", cameras_.size());
        // The MIVI core opens ids 0 to the camera count minus one (getDeviceInterface by index,
        // not the ids of getCameraIdList): a camera with a larger id is lost (11/12/2026).
        for (const auto& camera : cameras_) {
            if (camera->id >= static_cast<int>(cameras_.size())) {
                ALOGE("camera %d: framework ids must run 0..%zu or the MIVI core drops it",
                      camera->id, cameras_.size() - 1);
            }
        }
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
        // Tags with a fixed id (MediaTek ids the rodin plugins read by number, 08/12/2026): their
        // own sections, by name. A Samsung tag already at the id serves it when the type matches
        // (the name becomes an alias); the numbered Xiaomi sections below skip their sections.
        std::map<uint32_t, int> samsungTypes;
        for (const auto& s : sections_) {
            for (const auto& t : s.tags) samsungTypes[t.tagId] = t.tagType;
        }
        std::set<uint32_t> reserved(config.reserved.begin(), config.reserved.end());
        std::map<std::string, size_t> fixedIndex;
        size_t first = sections_.size(), skipped = 0, fixed = 0;
        for (const auto& tag : config.tags) {
            if (tag.id == 0) continue;
            reserved.insert(tag.id >> 16);
            if (names.count(tag.name) != 0) {
                ++skipped;
                continue;
            }
            auto samsung = samsungTypes.find(tag.id);
            if (samsung != samsungTypes.end()) {
                if (samsung->second == tag.type) {
                    aliases_[tag.name] = tag.id;
                    ALOGI("vendor tag %s: Samsung tag 0x%x of the same type serves it", tag.name.c_str(),
                          tag.id);
                } else {
                    ALOGE("vendor tag %s: id 0x%x is a Samsung tag of another type; dropped",
                          tag.name.c_str(), tag.id);
                }
                continue;
            }
            size_t dot = tag.name.rfind('.');
            auto [it, added] = fixedIndex.emplace(tag.name.substr(0, dot), sections_.size());
            if (added) sections_.push_back({it->first, {}});
            sections_[it->second].tags.push_back({tag.id, tag.name.substr(dot + 1), tag.type});
            samsungTypes[tag.id] = tag.type;  // a second declaration of the id aliases this one
            ++fixed;
        }
        // Xiaomi sections: one per distinct prefix, numbered after the Samsung ones.
        std::map<std::string, std::pair<size_t, uint32_t>> xiaomiIndex;  // index, section number
        uint32_t nextNumber = lastSection + 1;
        size_t numbered = sections_.size();
        for (const auto& tag : config.tags) {
            if (tag.id != 0) continue;
            if (names.count(tag.name) != 0) {
                ++skipped;
                continue;
            }
            size_t dot = tag.name.rfind('.');
            std::string section = tag.name.substr(0, dot);
            auto it = xiaomiIndex.find(section);
            if (it == xiaomiIndex.end()) {
                while (reserved.count(nextNumber) != 0) ++nextNumber;
                if (nextNumber >= kCoreSection) {
                    ALOGE("too many vendor tag sections; %s and later dropped", section.c_str());
                    break;
                }
                it = xiaomiIndex.emplace(section, std::make_pair(sections_.size(), nextNumber++)).first;
                sections_.push_back({section, {}});
            }
            auto& target = sections_[it->second.first];
            target.tags.push_back({(it->second.second << 16) | static_cast<uint32_t>(target.tags.size()),
                                   tag.name.substr(dot + 1), tag.type});
        }
        ALOGI("Xiaomi vendor tags: %zu sections (%zu fixed ids in %zu), %zu tags already in the "
              "Samsung table, %zu sections reserved",
              sections_.size() - first, fixed, numbered - first, skipped, reserved.size());
        setVendorSections(sections_);
    }

    // A tag name: AOSP, installed vendor tags, then the fixed-id names a Samsung tag serves.
    bool resolveTag(const std::string& name, uint32_t* tag, int* type) const {
        auto alias = aliases_.find(name);
        if (alias != aliases_.end()) {
            *tag = alias->second;
        } else if (!tagFromName(name.c_str(), tag)) {
            return false;
        }
        *type = get_camera_metadata_tag_type(*tag);
        return *type >= 0;
    }

    // The config "result" and "derive" statements of one camera, resolved for its session.
    void addResultValues(const Config& config, int camera, const camera_metadata_t* characteristics,
                         SessionOptions& session) const {
        for (const Config::Result& r : config.results) {
            if (r.camera != -1 && r.camera != camera) continue;
            SessionOptions::ResultValue value;
            if (!resolveTag(r.tag, &value.tag, &value.type)) {
                ALOGW("camera %d: result tag %s unknown; skipped", camera, r.tag.c_str());
                continue;
            }
            bool ok;
            if (r.values[0][0] == '@') {
                uint32_t source;
                int sourceType;
                camera_metadata_ro_entry_t e;
                ok = resolveTag(r.values[0].substr(1), &source, &sourceType) && sourceType == value.type &&
                     find_camera_metadata_ro_entry(characteristics, source, &e) == 0 && e.count > 0;
                if (ok) {
                    const size_t bytes = e.count * camera_metadata_type_size[value.type];
                    value.data.assign(e.data.u8, e.data.u8 + bytes);
                    value.count = e.count;
                }
            } else {
                std::vector<const char*> words;
                for (const auto& v : r.values) words.push_back(v.c_str());
                ok = packConfigValues(value.type, words, value.data, value.count);
            }
            if (!ok) {
                ALOGW("camera %d: result %s: bad value or missing characteristic; skipped", camera,
                      r.tag.c_str());
                continue;
            }
            // A later statement for the same tag (a camera-specific one after "*") wins.
            auto& values = session.resultValues;
            values.erase(std::remove_if(values.begin(), values.end(),
                                        [&](const auto& v) { return v.tag == value.tag; }),
                         values.end());
            values.push_back(std::move(value));
        }
        for (const Config::Derive& d : config.derives) {
            if (d.camera != -1 && d.camera != camera) continue;
            SessionOptions::ResultDerive derive;
            int sourceType;
            if (!resolveTag(d.tag, &derive.tag, &derive.type) ||
                !resolveTag(d.source, &derive.source, &sourceType)) {
                ALOGW("camera %d: derive %s from %s: unknown tag; skipped", camera, d.tag.c_str(),
                      d.source.c_str());
                continue;
            }
            derive.factor = d.factor;
            session.resultDerives.push_back(derive);
        }
        if (!session.resultValues.empty() || !session.resultDerives.empty()) {
            ALOGI("camera %d: %zu result values, %zu derived", camera, session.resultValues.size(),
                  session.resultDerives.size());
        }
    }

    // The config "night" statement of one camera (a camera-specific one after "*" wins). The two
    // Xiaomi scene tags must be declared as byte blobs.
    void addNight(const Config& config, int camera, SessionOptions& session) const {
        const Config::Night* chosen = nullptr;
        for (const Config::Night& n : config.nights) {
            if (n.camera == -1 || n.camera == camera) chosen = &n;
        }
        if (chosen == nullptr) return;
        SessionOptions::Night night;
        int sceneType, expType;
        if (!resolveTag("xiaomi.ai.misd.NonSemanticScene", &night.sceneTag, &sceneType) ||
            !resolveTag("xiaomi.ai.misd.SuperNightCaptureExpTime", &night.expTimeTag, &expType) ||
            sceneType != TYPE_BYTE || expType != TYPE_BYTE) {
            ALOGW("camera %d: night: xiaomi.ai.misd scene tags not declared as byte; off", camera);
            return;
        }
        // The super night checker is optional (without it the MIVI photographer gets no burst).
        int checkerType;
        if (!resolveTag("xiaomi.supernight.checker", &night.checkerTag, &checkerType) ||
            checkerType != TYPE_BYTE) {
            night.checkerTag = 0;
            ALOGW("camera %d: night: xiaomi.supernight.checker not declared as byte; no burst", camera);
        }
        night.enter = chosen->enter;
        night.captureMs = chosen->captureMs;
        night.frames = chosen->frames;
        std::copy(std::begin(chosen->ev), std::end(chosen->ev), night.ev);
        night.dark = std::make_shared<std::atomic<bool>>(false);
        night.autoExposureNs = std::make_shared<std::atomic<int64_t>>(0);
        night.autoIso = std::make_shared<std::atomic<int32_t>>(0);
        for (const Config::NightExposure& x : config.nightExposures) {
            if (x.camera != -1 && x.camera != camera) continue;
            night.expGain = x.gain;
            night.expMaxMs = x.maxMs;
            night.expMaxIso = x.maxIso;
            night.yuv = x.yuv;
        }
        session.night = std::move(night);
        ALOGI("camera %d: night detection at %.0f (exposure ms x ISO / 100), capture %d ms, burst %d",
              camera, chosen->enter, chosen->captureMs, session.night.checkerTag != 0 ? chosen->frames : 0);
        if (session.night.expGain > 0) {
            ALOGI("camera %d: night burst exposure x%.1f, up to %.0f ms and ISO %d%s", camera, session.night.expGain,
                  session.night.expMaxMs, session.night.expMaxIso,
                  session.night.yuv ? ", on the YUV photo burst (the app is not told)" : "");
        }
    }

    // The config "hdr" statement of one camera (a camera-specific one after "*" wins). The four
    // Xiaomi HDR tags must be declared (status, detected and raw as byte, the checker as a byte blob).
    void addHdr(const Config& config, int camera, const camera_metadata_t* characteristics,
                SessionOptions& session) const {
        const Config::Hdr* chosen = nullptr;
        for (const Config::Hdr& h : config.hdrs) {
            if (h.camera == -1 || h.camera == camera) chosen = &h;
        }
        if (chosen == nullptr) return;
        SessionOptions::Hdr hdr;
        int statusType, detectedType, checkerType, rawType;
        if (!resolveTag("xiaomi.hdr.hdrChecker.status", &hdr.statusTag, &statusType) ||
            !resolveTag("xiaomi.hdr.hdrDetected", &hdr.detectedTag, &detectedType) ||
            !resolveTag("xiaomi.hdr.hdrChecker", &hdr.checkerTag, &checkerType) ||
            !resolveTag("xiaomi.hdr.raw.enabled", &hdr.rawTag, &rawType) ||
            (statusType != TYPE_BYTE && statusType != TYPE_INT32) || detectedType != TYPE_BYTE ||
            checkerType != TYPE_BYTE || rawType != TYPE_BYTE) {
            ALOGW("camera %d: hdr: xiaomi.hdr tags not declared (status byte or int32, the rest byte); off", camera);
            return;
        }
        hdr.statusInt32 = statusType == TYPE_INT32;
        hdr.frames = chosen->frames;
        std::copy(std::begin(chosen->ev), std::end(chosen->ev), hdr.ev);
        camera_metadata_ro_entry_t e;
        if (characteristics != nullptr &&
            find_camera_metadata_ro_entry(characteristics, ANDROID_CONTROL_AE_COMPENSATION_STEP, &e) == 0 &&
            e.count > 0 && e.data.r[0].denominator != 0) {
            hdr.compensationStep = static_cast<double>(e.data.r[0].numerator) / e.data.r[0].denominator;
        }
        if (chosen->yuv) {
            int gainType;
            if (!resolveTag("xiaomi.hyos990.hdrGain", &hdr.gainTag, &gainType) || gainType != TYPE_FLOAT) {
                ALOGW("camera %d: hdr yuv: xiaomi.hyos990.hdrGain not declared as float; off", camera);
                return;
            }
            hdr.yuv = true;
        }
        hdr.mode = std::make_shared<std::atomic<int>>(0);
        session.hdr = std::move(hdr);
        ALOGI("camera %d: hdr burst %d frames, ev %d %d %d %d %d %d, compensation step %.3f EV%s", camera,
              chosen->frames, chosen->ev[0], chosen->ev[1], chosen->ev[2], chosen->ev[3], chosen->ev[4],
              chosen->ev[5], session.hdr.compensationStep,
              session.hdr.yuv ? ", on the YUV photo burst (the app is not told)" : "");
    }

    // A Samsung logical camera (seamless zoom 20: wide 0, tele 52, ultra wide 2) takes its frames
    // from one physical sensor at a time. Each physical camera's own "result"/"derive" entries
    // (resolved against its own characteristics) are kept for the frames the HAL says it took.
    void addPhysicalResults(const Config& config, int camera, const camera_metadata_t* characteristics,
                            SessionOptions& session) const {
        camera_metadata_ro_entry_t e;
        if (find_camera_metadata_ro_entry(characteristics, ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, &e) != 0) {
            return;
        }
        const char* p = reinterpret_cast<const char*>(e.data.u8);
        const char* end = p + e.count;
        while (p < end) {
            const size_t length = strnlen(p, end - p);
            const int physical = atoi(std::string(p, length).c_str());
            p += length + 1;
            camera_info info = {};
            if (physical == camera || module_->get_camera_info(physical, &info) != 0 ||
                info.static_camera_characteristics == nullptr) {
                continue;
            }
            SessionOptions own;
            addResultValues(config, physical, info.static_camera_characteristics, own);
            if (own.resultValues.empty() && own.resultDerives.empty()) continue;
            session.physicalResults[physical] = {std::move(own.resultValues), std::move(own.resultDerives)};
            ALOGI("camera %d: physical camera %d has its own result values", camera, physical);
        }
    }

    CameraState* addCamera(const Config& config, const Config::Camera& camera) {
        camera_info info = {};
        int err = module_->get_camera_info(camera.id, &info);
        if (err != 0 || info.static_camera_characteristics == nullptr) {
            ALOGE("camera %d: get_camera_info: %d; skipped", camera.id, err);
            return nullptr;
        }
        auto state = std::make_unique<CameraState>();
        state->id = camera.as;
        state->role = camera.role;
        state->resourceCost = info.resource_cost;
        state->session.halId = camera.id;
        state->session.frameworkId = camera.as;
        for (const Config::Params& p : config.params) {
            if (p.camera == camera.id) state->session.halParams = p.text;
        }
        for (const Config::Fusion& f : config.fusions) {
            if (f.camera != camera.id) continue;
            state->session.fusionHalMax = f.halMax;
            state->session.fusionAppMax = f.appMax;
        }
        addResultValues(config, camera.id, info.static_camera_characteristics, state->session);
        addPhysicalResults(config, camera.id, info.static_camera_characteristics, state->session);
        addNight(config, camera.id, state->session);
        addHdr(config, camera.id, info.static_camera_characteristics, state->session);
        // The Samsung dynamic shot tags (ISP multi-frame still test, session.cpp hyos_mfstill).
        if (resolveTag("samsung.android.control.dynamicShotHint", &state->session.dynamicShotHintTag,
                       &state->session.dynamicShotHintType) &&
            resolveTag("samsung.android.control.dynamicShotDeviceInfo", &state->session.dynamicShotInfoTag,
                       &state->session.dynamicShotInfoType)) {
            ALOGI("camera %d: dynamicShotHint %#x (type %d), dynamicShotDeviceInfo %#x (type %d)", camera.id,
                  state->session.dynamicShotHintTag, state->session.dynamicShotHintType,
                  state->session.dynamicShotInfoTag, state->session.dynamicShotInfoType);
        } else {
            state->session.dynamicShotHintTag = state->session.dynamicShotInfoTag = 0;
        }
        for (const Config::RawScale& s : config.rawScales) {
            if (s.camera != -1 && s.camera != camera.id) continue;
            state->session.rawScale = {s.mul, s.add, s.max};
        }
        if (state->session.rawScale.mul != 0) {
            ALOGI("camera %d: RAW16 frames rewritten as v x %d + %d (max %d)", camera.id,
                  state->session.rawScale.mul, state->session.rawScale.add, state->session.rawScale.max);
        }
        // The Samsung HAL lists its own camera ids as conflicting (the front camera: 2, 20-23, 3,
        // 4, 40, 5, 50-52, 80), but the provider ids past the cameras handed over here belong to
        // the MIVI core's mock cameras (3 and 4), which the app opens next to the front camera to
        // post-process a photo. cameraserver then refused mock camera 3 ("existing client(s) with
        // higher priority") and the front photo was lost (08/12/2026). Only the ids of cameras
        // handed over stay.
        size_t dropped = 0;
        for (size_t i = 0; i < info.conflicting_devices_length; ++i) {
            if (info.conflicting_devices == nullptr || info.conflicting_devices[i] == nullptr) continue;
            int other = atoi(info.conflicting_devices[i]);
            auto handed = std::find_if(config.cameras.begin(), config.cameras.end(),
                                       [other](const Config::Camera& c) { return c.id == other; });
            if (handed != config.cameras.end()) {
                state->conflicting.push_back(handed->as);
            } else {
                ++dropped;
            }
        }
        if (dropped != 0) {
            ALOGI("camera %d: %zu conflicting Samsung ids not handed over dropped", camera.id, dropped);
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
        camera_metadata_ro_entry_t active;
        if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, &active) == 0 &&
            active.count == 4) {
            state->session.activeWidth = active.data.i32[2];
            state->session.activeHeight = active.data.i32[3];
        }
        if (state->session.fusionHalMax > 0.0f) presentFusion(meta, *state);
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
            if (state->session.fusionHalMax > 0.0f) {
                all.erase(std::remove(all.begin(), all.end(),
                                      static_cast<int32_t>(ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS)),
                          all.end());
            }
            for (int32_t tag : added) {
                if (std::find(all.begin(), all.end(), tag) == all.end()) all.push_back(tag);
            }
            meta.update(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, all.data(), TYPE_INT32,
                        all.size());
        }
        // The config "request" tags as request and result keys: the HyperOS app enables a feature
        // only when its key is a listed request key (n9.d.S0 over getAvailableCaptureRequestKeys;
        // the auto super night needs xiaomi.ai.misd.SuperNightCaptureExpTime there, Ln9/e.L1).
        if (!config.requestKeys.empty()) {
            for (uint32_t list : {static_cast<uint32_t>(ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS),
                                  static_cast<uint32_t>(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS)}) {
                camera_metadata_ro_entry_t e;
                std::vector<int32_t> all;
                if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), list, &e) == 0) {
                    all.assign(e.data.i32, e.data.i32 + e.count);
                }
                for (const std::string& name : config.requestKeys) {
                    uint32_t tag;
                    int type;
                    if (!resolveTag(name, &tag, &type)) continue;
                    if (std::find(all.begin(), all.end(), static_cast<int32_t>(tag)) == all.end()) {
                        all.push_back(static_cast<int32_t>(tag));
                    }
                }
                meta.update(list, all.data(), TYPE_INT32, all.size());
            }
        }
        state->characteristics = meta.toAndroidMetaReleaseImpl();
        ALOGI("camera %d: role %d, cost %d, %zu Xiaomi values, %zu entries", camera.id, camera.role,
              state->resourceCost, added.size(),
              get_camera_metadata_entry_count(state->characteristics));
        cameras_.push_back(std::move(state));
        return cameras_.back().get();
    }

    // The physical id of Samsung camera `halId` inside a logical camera: its framework id when it
    // is handed over (cameraserver then uses that camera's characteristics); else the framework id
    // of a handed-over Samsung logical camera that has it among its physical cameras (the wide
    // camera 0 inside the seamless zoom camera 20, handed over as 0: same sensor, and the MIVI core
    // only knows the framework ids, so the bokeh policy's getSensorActiveSize(master) needs one,
    // 11/12/2026); 100 + the Samsung id otherwise.
    int physicalId(const Config& config, int halId) const {
        for (const auto& c : config.cameras) {
            if (c.id == halId) return c.as;
        }
        for (const auto& c : config.cameras) {
            camera_info info = {};
            if (module_->get_camera_info(c.id, &info) != 0 || info.static_camera_characteristics == nullptr) {
                continue;
            }
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(info.static_camera_characteristics,
                                              ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, &e) != 0) {
                continue;
            }
            const std::string wanted = std::to_string(halId);
            for (size_t i = 0; i < e.count;) {
                const char* id = reinterpret_cast<const char*>(e.data.u8 + i);
                const size_t len = strnlen(id, e.count - i);
                if (wanted == std::string(id, len)) return c.as;
                i += len + 1;
            }
        }
        return 100 + halId;
    }

    // Config "logical": the master's camera (its config statements, role and characteristics)
    // turned into a logical multi-camera whose physical cameras are the master and the slave.
    void addLogical(const Config& config, const Config::Logical& l) {
        for (const auto& c : cameras_) {
            if (c->id == l.as) {
                ALOGE("logical camera %d: the id is taken; skipped", l.as);
                return;
            }
        }
        camera_info slaveInfo = {};
        int err = module_->get_camera_info(l.slave, &slaveInfo);
        if (err != 0 || slaveInfo.static_camera_characteristics == nullptr) {
            ALOGE("logical camera %d: slave %d: get_camera_info: %d; skipped", l.as, l.slave, err);
            return;
        }
        CameraState* state = addCamera(config, {l.master, l.role, l.as});
        if (state == nullptr) return;
        const int masterPhysical = physicalId(config, l.master), slavePhysical = physicalId(config, l.slave);
        state->logical = true;
        // activePhysicalId of the master's results: the master's physical id.
        state->session.frameworkId = masterPhysical;
        state->slave.halId = l.slave;
        state->slave.frameworkId = slavePhysical;
        state->slavePhysicalId = slavePhysical;
        for (auto [physical, halId] : {std::pair{masterPhysical, l.master}, std::pair{slavePhysical, l.slave}}) {
            const camera_metadata_t* meta = nullptr;
            for (const auto& c : cameras_) {
                if (!c->logical && c->session.halId == halId) meta = c->characteristics;
            }
            if (meta == nullptr) {
                camera_info info = {};
                if (module_->get_camera_info(halId, &info) == 0) meta = info.static_camera_characteristics;
            }
            if (meta != nullptr) state->physicalCharacteristics[physical] = meta;
        }
        // Both sensors are in use: the cameras sharing them conflict with the logical one.
        state->resourceCost = 100;
        for (const auto& c : cameras_) {
            if (c.get() == state || c->logical) continue;
            const bool shares = c->session.halId == l.slave || c->session.halId == l.master ||
                                std::find(state->conflicting.begin(), state->conflicting.end(), c->id) !=
                                        state->conflicting.end();
            if (!shares) continue;
            if (std::find(state->conflicting.begin(), state->conflicting.end(), c->id) == state->conflicting.end()) {
                state->conflicting.push_back(c->id);
            }
            if (std::find(c->conflicting.begin(), c->conflicting.end(), l.as) == c->conflicting.end()) {
                c->conflicting.push_back(l.as);
            }
        }
        // Logical multi-camera capability, physical ids and sync type.
        Metadata meta(state->characteristics);
        state->characteristics = nullptr;
        camera_metadata_ro_entry_t e;
        std::vector<uint8_t> caps;
        if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &e) == 0) {
            caps.assign(e.data.u8, e.data.u8 + e.count);
        }
        if (std::find(caps.begin(), caps.end(), ANDROID_REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA) ==
            caps.end()) {
            caps.push_back(ANDROID_REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA);
        }
        meta.update(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), TYPE_BYTE, caps.size());
        std::string ids = std::to_string(masterPhysical);
        ids.push_back('\0');
        ids += std::to_string(slavePhysical);
        ids.push_back('\0');
        meta.update(ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, ids.data(), TYPE_BYTE, ids.size());
        uint8_t sync = ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE_APPROXIMATE;
        meta.update(ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE, &sync, TYPE_BYTE, 1);
        auto addKeys = [&](uint32_t list, std::initializer_list<uint32_t> tags) {
            std::vector<int32_t> all;
            if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), list, &e) == 0) {
                all.assign(e.data.i32, e.data.i32 + e.count);
            }
            for (uint32_t tag : tags) {
                if (std::find(all.begin(), all.end(), static_cast<int32_t>(tag)) == all.end()) {
                    all.push_back(static_cast<int32_t>(tag));
                }
            }
            meta.update(list, all.data(), TYPE_INT32, all.size());
        };
        addKeys(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS,
                {ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE});
        addKeys(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, {ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID});
        state->characteristics = meta.toAndroidMetaReleaseImpl();
        ALOGI("logical camera %d: role %d, master Samsung %d (physical %d), slave Samsung %d (physical %d), "
              "%zu physical characteristics, conflicts with %zu cameras",
              l.as, l.role, l.master, masterPhysical, l.slave, slavePhysical, state->physicalCharacteristics.size(),
              state->conflicting.size());
    }

    // The seamless zoom camera as one camera to the framework: the app's maximum zoom becomes the
    // config's (the session turns it into the Samsung zoom ratio, capped crop and plugin crop),
    // and the logical multi-camera capability and physical ids go away, so the core and the app
    // do not ask for the Samsung physical sensors (ids they do not know) by themselves.
    static void presentFusion(Metadata& meta, const CameraState& state) {
        float appMax = state.session.fusionAppMax;
        meta.update(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &appMax, TYPE_FLOAT, 1);
        camera_metadata_ro_entry_t e;
        if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), ANDROID_CONTROL_ZOOM_RATIO_RANGE, &e) == 0 &&
            e.count == 2) {
            float range[2] = {std::max(e.data.f[0], 1.0f), appMax};
            meta.update(ANDROID_CONTROL_ZOOM_RATIO_RANGE, range, TYPE_FLOAT, 2);
        }
        bool logical = false;
        if (find_camera_metadata_ro_entry(meta.toAndroidMetaImpl(), ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &e) == 0) {
            std::vector<uint8_t> caps;
            for (size_t i = 0; i < e.count; ++i) {
                if (e.data.u8[i] == ANDROID_REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA) {
                    logical = true;
                } else {
                    caps.push_back(e.data.u8[i]);
                }
            }
            if (logical) meta.update(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps.data(), TYPE_BYTE, caps.size());
        }
        meta.remove(ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS);
        ALOGI("camera %d (Samsung %d): seamless zoom up to %.1fx (HAL crop %.1fx), active %dx%d%s", state.id,
              state.session.halId, appMax, state.session.fusionHalMax, state.session.activeWidth,
              state.session.activeHeight, logical ? ", logical multi-camera removed" : "");
    }

    // The framework id of Samsung camera `halId`, -1 when it is not handed over.
    int frameworkId(int halId) const {
        for (const auto& camera : cameras_) {
            if (camera->session.halId == halId) return camera->id;
        }
        return -1;
    }

    static void onDeviceStatus(const camera_module_callbacks_t*, int halId, int status) {
        Provider* self = gProvider;
        const int id = self != nullptr ? self->frameworkId(halId) : -1;
        if (id < 0) return;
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
        const int id = self->frameworkId(atoi(cameraId));
        if (id < 0) return;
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
    std::map<std::string, uint32_t> aliases_;  // fixed-id tag names served by a Samsung tag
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
