// HyOS990: the platform adapter in the nezha (Qualcomm build) layout, /odm/lib64/libhyos_nezha.so.
// nezha's portrait plugins open /odm/lib64/libmicamera_adapter.so themselves (dlopen + dlsym
// "GetInstance"); scripts/micam_stack.sh rewrites that path to this file, since a library under
// that name would shadow our main adapter on /vendor/lib64 (src/adapter.cpp), which rodin's MIVI
// core and everything else load by name. By At30c, GPL-3.0-or-later;
// written from the disassembly of nezha's plugins (docs/micam-portrait.md, "Dual-camera
// calibration").
//
// What the nezha plugins call:
// - com.xiaomi.plugin.capdepth (MiDualCamDepthEXPlugin::InitDepth): GetInstance() -> manager
//   slot 2 Init(), slot 4 GetHolderInstance() (a shared_ptr through x8), then the holder's slot 113
//   findDualCamCaliData(int mainSensorType, int auxSensorType) (a std::vector<uint8_t> through x8,
//   at most 10000 bytes; empty = no calibration); ProcessDepth calls holder slot 94
//   updateFaceDataWithType (eight arguments, result unused).
// - libmetatagwrapper.so (MetaTagWrapper constructor): GetInstance() -> slot 2 Init(), slot 3
//   GetCustomization() (a plain pointer), then the customization's slot 9
//   convertNameToId(const char*, uint32_t*) (0 = found) for its 465 tag names.
// Every other slot logs its first call and returns 0; nezha's tables have 6 (manager), 14
// (customization) and 115 (holder) slots.
//
// The calibration: the Xiaomi dual-camera file (4096 bytes, XORed with a 256-byte key) read from
// /data/vendor/camera/com.xiaomi.dcal.hyos.data (this unit's, when there is one) or
// /odm/etc/camera/com.xiaomi.dcal.hyos.golden (the default the stack installs), handed over as
// the file holds it: nezha's adapter does the same (QcomPrivInfoUtil::fillDualCamCaliData) and
// the depth library decodes it.
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <android/log.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "micam_adapter/abi.h"

#define EXPORT __attribute__((visibility("default")))

namespace {

constexpr const char* kTag = "HyOS990-nezha-adapter";
constexpr size_t kManagerSlots = 6, kCustomizationSlots = 14, kHolderSlots = 115;
constexpr size_t kMaxCalibration = 10000;  // capdepth's calib_buffer
constexpr const char* kCalibrationFiles[] = {
        "/data/vendor/camera/com.xiaomi.dcal.hyos.data",
        "/odm/etc/camera/com.xiaomi.dcal.hyos.golden",
};

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, kTag, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, kTag, __VA_ARGS__)

// An object as the plugins see it: a vtable pointer.
struct Object {
    void* const* vtable;
};

std::atomic<bool> gLogged[3][kHolderSlots];
const char* const kTableNames[3] = {"manager", "customization", "holder"};

template <size_t Table, size_t Slot>
uint64_t stub(void*) {
    if (!gLogged[Table][Slot].exchange(true)) {
        LOGW("%s slot %zu called: not implemented, returns 0", kTableNames[Table], Slot);
    }
    return 0;
}

template <size_t Table, size_t... Slots>
void fillStubs(void** table, std::index_sequence<Slots...>) {
    ((table[Slots] = reinterpret_cast<void*>(&stub<Table, Slots>)), ...);
}

// Our main adapter's customization (the tag table the MIVI core installed).
adapter::CustomizationIntf* mainCustomization() {
    static adapter::CustomizationIntf* customization = [] {
        adapter::CustomizationIntf* c = nullptr;
        void* lib = dlopen("libmicamera_adapter.so", RTLD_NOW | RTLD_NOLOAD);
        auto* getInstance =
                reinterpret_cast<adapter::AdapterManager* (*)()>(lib != nullptr ? dlsym(lib, "GetInstance") : nullptr);
        if (getInstance != nullptr && getInstance() != nullptr) c = getInstance()->GetCustomization();
        if (c == nullptr) LOGW("main adapter customization not found: %s", dlerror());
        return c;
    }();
    return customization;
}

// Manager.
int managerInit(void*) {
    return 0;
}

void* managerGetCustomization(void*);

std::shared_ptr<void> managerGetHolder(void*);

// Customization.
std::shared_ptr<adapter::MetaImplBase> customizationCreate(void*) {
    adapter::CustomizationIntf* c = mainCustomization();
    return c != nullptr ? c->createMetadata() : nullptr;
}

std::shared_ptr<adapter::MetaImplBase> customizationCreateFrom(void*, const camera_metadata* meta,
                                                              OwnerShip ownership) {
    adapter::CustomizationIntf* c = mainCustomization();
    return c != nullptr ? c->createMetadata(meta, ownership) : nullptr;
}

int customizationConvertNameToId(void*, const char* name, uint32_t* tag) {
    adapter::CustomizationIntf* c = mainCustomization();
    return c != nullptr ? c->convertNameToId(name, tag) : -1;
}

// Holder.
std::vector<uint8_t> readCalibration() {
    for (const char* path : kCalibrationFiles) {
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        std::vector<uint8_t> data;
        struct stat st = {};
        if (fstat(fd, &st) == 0 && st.st_size > 0 && static_cast<size_t>(st.st_size) <= kMaxCalibration) {
            data.resize(static_cast<size_t>(st.st_size));
            size_t done = 0;
            while (done < data.size()) {
                ssize_t n = read(fd, data.data() + done, data.size() - done);
                if (n <= 0) break;
                done += static_cast<size_t>(n);
            }
            if (done != data.size()) data.clear();
        }
        close(fd);
        if (!data.empty()) {
            LOGI("dual calibration: %s, %zu bytes", path, data.size());
            return data;
        }
        LOGW("dual calibration: %s unreadable or not 1..%zu bytes", path, kMaxCalibration);
    }
    LOGW("dual calibration: no file");
    return {};
}

std::vector<uint8_t> holderFindDualCamCaliData(void*, int mainSensorType, int auxSensorType) {
    static std::once_flag once;
    static std::vector<uint8_t> calibration;
    std::call_once(once, [] { calibration = readCalibration(); });
    LOGI("findDualCamCaliData(main sensor type %d, aux sensor type %d): %zu bytes", mainSensorType, auxSensorType,
         calibration.size());
    return calibration;
}

int holderUpdateFaceDataWithType(void*, void*, int, int, void*, int, int, int) {
    return 0;
}

void* gManagerTable[kManagerSlots];
void* gCustomizationTable[kCustomizationSlots];
void* gHolderTable[kHolderSlots];
Object gManager{gManagerTable};
Object gCustomization{gCustomizationTable};
Object gHolder{gHolderTable};

void* managerGetCustomization(void*) {
    return &gCustomization;
}

std::shared_ptr<void> managerGetHolder(void*) {
    // Never freed: the plugins drop their copy, ours keeps the count above zero.
    static std::shared_ptr<void> holder(&gHolder, [](void*) {});
    return holder;
}

void buildTables() {
    fillStubs<0>(gManagerTable, std::make_index_sequence<kManagerSlots>());
    fillStubs<1>(gCustomizationTable, std::make_index_sequence<kCustomizationSlots>());
    fillStubs<2>(gHolderTable, std::make_index_sequence<kHolderSlots>());
    gManagerTable[2] = reinterpret_cast<void*>(&managerInit);
    gManagerTable[3] = reinterpret_cast<void*>(&managerGetCustomization);
    gManagerTable[4] = reinterpret_cast<void*>(&managerGetHolder);
    gCustomizationTable[2] = reinterpret_cast<void*>(&customizationCreate);
    gCustomizationTable[3] = reinterpret_cast<void*>(&customizationCreateFrom);
    gCustomizationTable[9] = reinterpret_cast<void*>(&customizationConvertNameToId);
    gHolderTable[94] = reinterpret_cast<void*>(&holderUpdateFaceDataWithType);
    gHolderTable[113] = reinterpret_cast<void*>(&holderFindDualCamCaliData);
}

}  // namespace

// Declared in abi.h with rodin's manager type; here the object has nezha's table.
extern "C" EXPORT adapter::AdapterManager* GetInstance() {
    static std::once_flag once;
    std::call_once(once, [] {
        buildTables();
        LOGI("HyOS990 nezha-layout adapter (portrait plugins)");
    });
    return reinterpret_cast<adapter::AdapterManager*>(&gManager);
}
