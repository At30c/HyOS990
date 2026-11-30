// HyOS990: vendor.xiaomi.hw.touchfeature.ITouchFeature/default for the Galaxy S20+ (y2s/y2slte),
// by At30c, GPL-3.0-or-later.
//
// HyperOS (miui-framework.jar, miui.util.ITouchFeature) drives the touch modes through this
// AIDL HAL, building every transaction by hand (no hash/version check). The interface was
// reconstructed from that client (docs/touchfeature-aidl.md, 25/11/2026):
//   1 getModeCurValue(int touchId, int mode) -> int        8 setModeLongValue(touchId, mode, len, int[])
//   2 getModeDefaultValue(touchId, mode) -> int            9 setModeValue(touchId, mode, value) -> int
//   3 getModeMaxValue(touchId, mode) -> int               10 getModeCurValueString(touchId, mode) -> String
//   4 getModeMinValue(touchId, mode) -> int               11 getModeWhiteList(touchId, int[]) -> String
//   5 getModeValues(touchId, mode) -> int[4]              12 registerCallback(touchId, binder, String)
//   6 getTouchEvent() -> String                           13 unregisterCallback(touchId, binder, String)
//   7 modeReset(touchId, mode) -> int                     14 setModePackageName(touchId, mode, String)
// Booleans travel as int; every reply starts with the AIDL status header (readException).
//
// The Xiaomi modes with an S20+ equivalent become commands of the Samsung sec_ts_univ driver,
// written to /sys/class/sec/tsp/cmd and checked in cmd_status, as the LineageOS
// vendor.lineage.touch-service.samsung does:
//   TOUCH_DOUBLETAP_MODE 0xe -> aot_enable      TOUCH_SINGLETAP_MODE 0x22 -> singletap_enable
//   TOUCH_GLOVE_MODE 0x28    -> glove_mode      TOUCH_GAME_MODE 0        -> fix_active_mode
// The other modes (edge, stylus, THP, Game Turbo tools...) are accepted and their value kept, so
// the framework reads back what it set. getModeValues returns {cur, default, max, min}, the order
// of the single getters (assumption: the client only checks the length, 4).
#include <android/binder_ibinder.h>
#include <android/binder_ibinder_platform.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_process.h>
#include <android/binder_stability.h>
#include <android/binder_status.h>
#include <android/log.h>
#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#define LOG(prio, ...) __android_log_print(prio, "HyOS-TouchFeature", __VA_ARGS__)

static constexpr const char* kDescriptor = "vendor.xiaomi.hw.touchfeature.ITouchFeature";
static constexpr const char* kInstance = "vendor.xiaomi.hw.touchfeature.ITouchFeature/default";
static constexpr const char* kCmd = "/sys/class/sec/tsp/cmd";
static constexpr const char* kStatus = "/sys/class/sec/tsp/cmd_status";

struct ModeInfo { const char* command; int def, min, max; };
// Modes with a driver command; everything else is stored only (0..1, default 0).
static const std::map<int, ModeInfo> kModes = {
    {0x00, {"fix_active_mode", 0, 0, 1}},   // TOUCH_GAME_MODE
    {0x0e, {"aot_enable", 0, 0, 1}},        // TOUCH_DOUBLETAP_MODE
    {0x22, {"singletap_enable", 0, 0, 1}},  // TOUCH_SINGLETAP_MODE
    {0x28, {"glove_mode", 0, 0, 1}},        // TOUCH_GLOVE_MODE
};

static std::mutex gLock;
static std::map<std::pair<int, int>, int> gValues;  // (touchId, mode) -> value

static bool writeCommand(const char* command, int value) {
    char text[64];
    int length = snprintf(text, sizeof(text), "%s,%d", command, value);
    int fd = open(kCmd, O_WRONLY | O_CLOEXEC);
    if (fd < 0) { LOG(ANDROID_LOG_ERROR, "open %s: %s", kCmd, strerror(errno)); return false; }
    bool ok = write(fd, text, length) == length;
    close(fd);
    char status[32] = {};
    fd = open(kStatus, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { ssize_t n = read(fd, status, sizeof(status) - 1); if (n > 0) status[n] = 0; close(fd); }
    ok = ok && strncmp(status, "OK", 2) == 0;
    LOG(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "%s -> %s", text, status[0] ? status : "(no status)");
    return ok;
}

static ModeInfo info(int mode) {
    auto it = kModes.find(mode);
    return it != kModes.end() ? it->second : ModeInfo{nullptr, 0, 0, 1};
}

static int current(int touchId, int mode) {
    std::lock_guard<std::mutex> guard(gLock);
    auto it = gValues.find({touchId, mode});
    return it != gValues.end() ? it->second : info(mode).def;
}

static bool setValue(int touchId, int mode, int value) {
    ModeInfo mi = info(mode);
    if (mi.command != nullptr && touchId == 0 && !writeCommand(mi.command, value != 0 ? 1 : 0)) return false;
    std::lock_guard<std::mutex> guard(gLock);
    gValues[{touchId, mode}] = value;
    return true;
}

// Parcel helpers (the NDK array/string readers need allocator callbacks).
static bool intArrayAllocator(void* data, int32_t length, int32_t** out) {
    auto* v = static_cast<std::vector<int32_t>*>(data);
    if (length < 0) return false;
    v->resize(length);
    *out = v->data();
    return true;
}
static bool stringAllocator(void* data, int32_t length, char** out) {
    auto* s = static_cast<std::string*>(data);
    if (length < 0) { *out = nullptr; return true; }  // null string
    s->resize(length);
    *out = s->data();
    return true;
}

static binder_status_t okHeader(AParcel* out) {
    AStatus* status = AStatus_newOk();
    binder_status_t st = AParcel_writeStatusHeader(out, status);
    AStatus_delete(status);
    return st;
}
static binder_status_t replyInt(AParcel* out, int32_t value) {
    binder_status_t st = okHeader(out);
    return st != STATUS_OK ? st : AParcel_writeInt32(out, value);
}
static binder_status_t replyString(AParcel* out, const std::string& value) {
    binder_status_t st = okHeader(out);
    return st != STATUS_OK ? st : AParcel_writeString(out, value.c_str(), static_cast<int32_t>(value.size()));
}

static binder_status_t onTransact(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    int32_t touchId = 0, mode = 0, value = 0;
    switch (code) {
        case 1: case 2: case 3: case 4: case 5: case 7: case 10: {
            if (AParcel_readInt32(in, &touchId) != STATUS_OK || AParcel_readInt32(in, &mode) != STATUS_OK)
                return STATUS_BAD_VALUE;
            ModeInfo mi = info(mode);
            int cur = current(touchId, mode);
            switch (code) {
                case 1: return replyInt(out, cur);
                case 2: return replyInt(out, mi.def);
                case 3: return replyInt(out, mi.max);
                case 4: return replyInt(out, mi.min);
                case 5: {
                    int32_t values[4] = {cur, mi.def, mi.max, mi.min};
                    binder_status_t st = okHeader(out);
                    return st != STATUS_OK ? st : AParcel_writeInt32Array(out, values, 4);
                }
                case 7: return replyInt(out, setValue(touchId, mode, mi.def) ? 1 : 0);
                default: return replyString(out, std::to_string(cur));
            }
        }
        case 6: return replyString(out, "");  // getTouchEvent: no Xiaomi touch events here
        case 8: {  // setModeLongValue(touchId, mode, length, int[]): edge/grip data, kept only
            std::vector<int32_t> data;
            if (AParcel_readInt32(in, &touchId) != STATUS_OK || AParcel_readInt32(in, &mode) != STATUS_OK ||
                AParcel_readInt32(in, &value) != STATUS_OK ||
                AParcel_readInt32Array(in, &data, intArrayAllocator) != STATUS_OK)
                return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_DEBUG, "setModeLongValue(%d, 0x%x, %d values) kept", touchId, mode, value);
            return replyInt(out, 1);
        }
        case 9: {
            if (AParcel_readInt32(in, &touchId) != STATUS_OK || AParcel_readInt32(in, &mode) != STATUS_OK ||
                AParcel_readInt32(in, &value) != STATUS_OK)
                return STATUS_BAD_VALUE;
            return replyInt(out, setValue(touchId, mode, value) ? 1 : 0);
        }
        case 11: {  // getModeWhiteList(touchId, int[] modes)
            std::vector<int32_t> modes;
            if (AParcel_readInt32(in, &touchId) != STATUS_OK ||
                AParcel_readInt32Array(in, &modes, intArrayAllocator) != STATUS_OK)
                return STATUS_BAD_VALUE;
            return replyString(out, "");
        }
        case 12: case 13: {  // (un)registerCallback(touchId, binder, String): no events to send
            AIBinder* callback = nullptr;
            std::string name;
            if (AParcel_readInt32(in, &touchId) != STATUS_OK ||
                AParcel_readStrongBinder(in, &callback) != STATUS_OK ||
                AParcel_readString(in, &name, stringAllocator) != STATUS_OK)
                return STATUS_BAD_VALUE;
            if (callback != nullptr) AIBinder_decStrong(callback);
            return okHeader(out);
        }
        case 14: {  // setModePackageName(touchId, mode, String)
            std::string name;
            if (AParcel_readInt32(in, &touchId) != STATUS_OK || AParcel_readInt32(in, &mode) != STATUS_OK ||
                AParcel_readString(in, &name, stringAllocator) != STATUS_OK)
                return STATUS_BAD_VALUE;
            return okHeader(out);
        }
        default:
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

static void* onCreate(void* args) { return args; }
static void onDestroy(void*) {}

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    AIBinder_Class* clazz = AIBinder_Class_define(kDescriptor, onCreate, onDestroy, onTransact);
    AIBinder* binder = AIBinder_new(clazz, nullptr);
    // The HAL is declared in the vendor VINTF manifest and called from system code.
    AIBinder_markVintfStability(binder);
    binder_exception_t st = AServiceManager_addService(binder, kInstance);
    if (st != EX_NONE) { LOG(ANDROID_LOG_ERROR, "addService %s failed: %d", kInstance, st); return 1; }
    LOG(ANDROID_LOG_INFO, "%s registered", kInstance);
    ABinderProcess_joinThreadPool();
    return 1;
}
