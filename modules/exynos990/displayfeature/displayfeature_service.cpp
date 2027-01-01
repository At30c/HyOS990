// HyOS990: vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default (AIDL V2) on the Samsung
// mDNIe (Galaxy S20+ y2s/y2slte, Galaxy M21s/F41), by At30c, GPL-3.0-or-later.
//
// The HyperOS DisplayFeatureManagerService (miui-services.jar) sends the screen effects of
// Settings > Display (color scheme, reading mode, monochrome...) to this HAL. Codes, from the
// donor vendor.xiaomi.hardware.displayfeature_aidl-V2-ndk.so proxy (docs/displayfeature-aidl.md):
//   1 notifyBrightness(int)                    6 sendRefreshCommand()
//   2 registerCallback(int, IDisplayFeatureCallback)  7 setFeature(int displayId, int mode, int value, int cookie)
//   3 sendMessage(int, int, String)            8 setFunction(int, int, int, int)
//   4 sendPanelCommand(String)                 9 sendGamePkgName(int, int, int, String)
//   5 sendPostProcCommand(int, int)           10 unregisterCallback(int, IDisplayFeatureCallback)
// All return void (status header only).
//
// setFeature modes (miui.hardware.display.DisplayFeatureManager) mapped to the mDNIe of the
// Samsung panel driver (/sys/class/mdnie/mdnie):
//   SCREEN_ADAPT 0 / SCREEN_ENHANCE 1 / SCREEN_STANDARD 2 -> scenario mode AUTO 4 / DYNAMIC 0 /
//     NATURAL 2 (sRGB); the value (color temperature: 1 warm, 2 standard, 3 cool) -> whiteRGB
//     offsets, which the driver only applies in AUTO
//   SCREEN_EYECARE 3 (reading mode) -> night_mode "1 <level>" on the 6500K..2500K table, "0 0" off
//   SCREEN_MONOCHROME 4, SCREEN_TEXTURE_COLOR 31 value 2 (reading mode in black and white) ->
//     accessibility GRAYSCALE 4 while either is on, OFF 0 otherwise
// Every other mode, function and message is logged (tag HyOS-DisplayFeature) so the remaining
// ones can be mapped from a device log.
#include <android/binder_ibinder.h>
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
#include <mutex>
#include <string>
#include <vector>

#define LOG(prio, ...) __android_log_print(prio, "HyOS-DisplayFeature", __VA_ARGS__)

static constexpr const char* kDescriptor = "vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature";
static constexpr const char* kInstance = "vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default";
static constexpr const char* kHash = "206b32f23c3285cb6e642221d5d9ca00d2bb8642";
static constexpr int32_t kVersion = 2;
static const std::string kMdnie = "/sys/class/mdnie/mdnie/";

// Samsung enums (drivers/video/fbdev/exynos/panel/mdnie.h).
enum { SCN_DYNAMIC = 0, SCN_STANDARD = 1, SCN_NATURAL = 2, SCN_MOVIE = 3, SCN_AUTO = 4 };
enum { ACC_OFF = 0, ACC_GRAYSCALE = 4 };
static constexpr int kNightLevels = 11;  // NIGHT_LEVEL_6500K .. NIGHT_LEVEL_2500K

// Xiaomi modes (miui.hardware.display.DisplayFeatureManager).
enum { SCREEN_ADAPT = 0, SCREEN_ENHANCE = 1, SCREEN_STANDARD = 2, SCREEN_EYECARE = 3, SCREEN_MONOCHROME = 4,
       SCREEN_SUNLIGHT = 8, SCREEN_UNLIMITED_COLOR = 23, SCREEN_TEXTURE_COLOR = 31 };
// Reading mode color (Settings.System screen_texture_color_type, sent as SCREEN_TEXTURE_COLOR by
// DisplayFeatureManagerService.setPaperColors): 0 colors, 1 light colors, 2 black and white.
enum { PAPER_COLOR_GRAY = 2 };

static bool gMonochrome = false;  // SCREEN_MONOCHROME requested
static bool gPaperGray = false;   // reading mode in black and white
static int gAccessibility = -1;   // last value written to the accessibility node

static std::mutex gLock;
static std::vector<AIBinder*> gCallbacks;

static bool writeNode(const char* node, const std::string& value) {
    std::string path = kMdnie + node;
    int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) { LOG(ANDROID_LOG_ERROR, "open %s: %s", path.c_str(), strerror(errno)); return false; }
    bool ok = write(fd, value.data(), value.size()) == static_cast<ssize_t>(value.size());
    close(fd);
    LOG(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "%s <- %s", node, value.c_str());
    return ok;
}

// Xiaomi sends the reading mode strength on a 0..255 scale (nezha.xml paper_mode_min_level 50,
// paper_mode_max_level 255, default 91) and ramps it in small steps (1, 2, 4 ... every ~16 ms)
// when the mode is switched or the slider moves. The whole range must use one scale: mixing a
// direct level for values below 11 made the ramp jump between a strong and a faint tint (flicker
// reported on 27/11/2026). 0 is off.
static int nightLevel(int value) {
    if (value <= 0) return 0;
    if (value > 255) value = 255;
    int level = (value * (kNightLevels - 1) + 127) / 255;
    return level < 1 ? 1 : level;
}
static int gNightLevel = -1;  // last level written, so the ramp only touches the driver on a change

// Color temperature (01/01/2027). Settings.System screen_color_level is 1 warm, 2 standard, 3 cool
// for the plain schemes; with the color temperature map (Settings ScreenColorBitMapView, scheme
// type 4 of DisplayFeatureManagerService) it is the picked color as ARGB
// (ScreenColorAlgorithm.encode), which the service also sends alone as SCREEN_UNLIMITED_COLOR (23,
// handleUnlimitedColorLevelChange). The Samsung white offsets lower each channel: every channel
// below the brightest one by a quarter of the difference (warm 255/212/184 gives 0 -11 -18, the
// preset below is 0 -6 -18), at most -30 (Exynos 9611 driver limit; the 990 one accepts -40).
// The driver only applies them in the AUTO scenario, the one of the Vivid scheme.
static std::string whiteOffsets(int value) {
    if ((static_cast<uint32_t>(value) >> 24) != 0xff)
        return value == 1 ? "0 -6 -18" : value == 3 ? "-18 -6 0" : "0 0 0";
    int c[3] = {(value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff};
    int top = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
    std::string out;
    for (int i = 0; i < 3; i++) {
        int ofs = -((top - c[i]) + 2) / 4;
        if (ofs < -30) ofs = -30;
        out += (i ? " " : "") + std::to_string(ofs);
    }
    return out;
}

static void setFeature(int displayId, int mode, int value, int cookie) {
    LOG(ANDROID_LOG_INFO, "setFeature(display %d, mode %d, value %d, cookie %d)", displayId, mode, value, cookie);
    if (displayId != 0) return;
    switch (mode) {
        case SCREEN_ADAPT:
        case SCREEN_ENHANCE:
        case SCREEN_STANDARD: {
            static const int kScenario[] = {SCN_AUTO, SCN_DYNAMIC, SCN_NATURAL};
            writeNode("mode", std::to_string(kScenario[mode]));
            // value = Settings.System screen_color_level (whiteOffsets). The Samsung white offsets
            // only take effect in the AUTO scenario, as on One UI, where white balance is only
            // offered in Vivid.
            writeNode("whiteRGB", whiteOffsets(value));
            break;
        }
        case SCREEN_UNLIMITED_COLOR:
            writeNode("whiteRGB", whiteOffsets(value));
            break;
        case SCREEN_SUNLIGHT:
            // Sunlight mode (01/01/2027; sent by system_ext/Sunlight mode outdoor contrast): the
            // mDNIe outdoor table (hbm_table, LOCAL_CE on the M21s ea8076) takes over from 40000
            // lux on the lux node, the One UI direct sun threshold; 0 goes back to the scheme.
            writeNode("lux", value > 0 ? "40000" : "0");
            break;
        case SCREEN_EYECARE: {
            int level = nightLevel(value);
            std::lock_guard<std::mutex> lock(gLock);
            if (level == gNightLevel) break;
            if (writeNode("night_mode", level > 0 ? "1 " + std::to_string(level) : "0 0")) gNightLevel = level;
            break;
        }
        case SCREEN_MONOCHROME:
        case SCREEN_TEXTURE_COLOR: {
            // Both end on the grayscale of the mDNIe accessibility node, so keep each request and
            // write the union: turning one off must not clear the other.
            std::lock_guard<std::mutex> lock(gLock);
            if (mode == SCREEN_MONOCHROME) gMonochrome = value > 0;
            else gPaperGray = value == PAPER_COLOR_GRAY;  // 1 (light colors) has no mDNIe knob
            int acc = gMonochrome || gPaperGray ? ACC_GRAYSCALE : ACC_OFF;
            if (acc == gAccessibility) break;
            if (writeNode("accessibility", std::to_string(acc))) gAccessibility = acc;
            break;
        }
        default:
            break;
    }
}

// Parcel helpers.
static bool stringAllocator(void* data, int32_t length, char** out) {
    auto* s = static_cast<std::string*>(data);
    if (length < 0) { *out = nullptr; return true; }
    s->resize(length);
    *out = s->data();
    return true;
}
// The allocator length includes the null terminator (binder_parcel.h); drop it after the read.
static bool readText(const AParcel* in, std::string* s) {
    if (AParcel_readString(in, s, stringAllocator) != STATUS_OK) return false;
    if (!s->empty() && s->back() == '\0') s->pop_back();
    return true;
}
static binder_status_t okHeader(AParcel* out) {
    AStatus* status = AStatus_newOk();
    binder_status_t st = AParcel_writeStatusHeader(out, status);
    AStatus_delete(status);
    return st;
}
static bool readInts(const AParcel* in, int32_t* v, int n) {
    for (int i = 0; i < n; i++)
        if (AParcel_readInt32(in, &v[i]) != STATUS_OK) return false;
    return true;
}

static binder_status_t onTransact(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    int32_t v[4] = {};
    std::string text;
    switch (code) {
        case 1:  // notifyBrightness(int)
            if (!readInts(in, v, 1)) return STATUS_BAD_VALUE;
            return okHeader(out);
        case 2: case 10: {  // (un)registerCallback(int, IDisplayFeatureCallback)
            AIBinder* callback = nullptr;
            if (!readInts(in, v, 1) || AParcel_readStrongBinder(in, &callback) != STATUS_OK)
                return STATUS_BAD_VALUE;
            if (callback != nullptr) {
                std::lock_guard<std::mutex> guard(gLock);
                if (code == 2) {
                    gCallbacks.push_back(callback);  // kept alive; no events to report yet
                } else {
                    for (auto it = gCallbacks.begin(); it != gCallbacks.end(); ++it)
                        if (*it == callback) { AIBinder_decStrong(*it); gCallbacks.erase(it); break; }
                    AIBinder_decStrong(callback);
                }
            }
            return okHeader(out);
        }
        case 3:  // sendMessage(int, int, String)
            if (!readInts(in, v, 2) || !readText(in, &text))
                return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "sendMessage(%d, %d, %s)", v[0], v[1], text.c_str());
            return okHeader(out);
        case 4:  // sendPanelCommand(String)
            if (!readText(in, &text)) return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "sendPanelCommand(%s)", text.c_str());
            return okHeader(out);
        case 5:  // sendPostProcCommand(int, int)
            if (!readInts(in, v, 2)) return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "sendPostProcCommand(%d, %d)", v[0], v[1]);
            return okHeader(out);
        case 6:  // sendRefreshCommand()
            return okHeader(out);
        case 7:  // setFeature(displayId, mode, value, cookie)
            if (!readInts(in, v, 4)) return STATUS_BAD_VALUE;
            setFeature(v[0], v[1], v[2], v[3]);
            return okHeader(out);
        case 8:  // setFunction(int, int, int, int)
            if (!readInts(in, v, 4)) return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "setFunction(%d, %d, %d, %d)", v[0], v[1], v[2], v[3]);
            return okHeader(out);
        case 9:  // sendGamePkgName(int, int, int, String)
            if (!readInts(in, v, 3) || !readText(in, &text))
                return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "sendGamePkgName(%d, %d, %d, %s)", v[0], v[1], v[2], text.c_str());
            return okHeader(out);
        case 0xfffffe: {
            binder_status_t st = okHeader(out);
            return st != STATUS_OK ? st : AParcel_writeString(out, kHash, static_cast<int32_t>(strlen(kHash)));
        }
        case 0xffffff: {
            binder_status_t st = okHeader(out);
            return st != STATUS_OK ? st : AParcel_writeInt32(out, kVersion);
        }
        default:
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

static void* onCreate(void* args) { return args; }
static void onDestroy(void*) {}

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(2);
    ABinderProcess_startThreadPool();
    AIBinder_Class* clazz = AIBinder_Class_define(kDescriptor, onCreate, onDestroy, onTransact);
    AIBinder* binder = AIBinder_new(clazz, nullptr);
    AIBinder_markVintfStability(binder);
    binder_exception_t st = AServiceManager_addService(binder, kInstance);
    if (st != EX_NONE) { LOG(ANDROID_LOG_ERROR, "addService %s failed: %d", kInstance, st); return 1; }
    LOG(ANDROID_LOG_INFO, "%s registered", kInstance);
    ABinderProcess_joinThreadPool();
    return 1;
}
