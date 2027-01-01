// HyOS990: vendor.xiaomi.hardware.micharge.IMiCharge/default (AIDL V2) on the Samsung sec_battery
// driver (Galaxy S20+ y2s/y2slte, Galaxy M21s/F41), by At30c, GPL-3.0-or-later.
//
// HyperOS (miui-framework.jar miui.util.IMiCharge, used by system_server, SecurityCenter and
// PowerKeeper) builds every transaction by hand. Codes, from the donor
// vendor.xiaomi.hardware.micharge-V2-ndk.so proxy (docs/micharge-aidl.md):
//   1..32  String getters (getBatteryAuthentic .. getWirelessReverseStatus), 18 getMiChargePath(String)
//   33..38 boolean queries (35 isFunctionSupported(String))
//   39..50 setters returning int (0 = success for the client), 43 setMiChargePath(String, String),
//          49 setWirelessChargingEnabled(boolean) (reverse TX, like getWirelessChargingStatus 30)
//   51..56 get/set Type-C, Charge and Battery "common info" (String key)
// Every reply starts with the AIDL status header; booleans travel as int.
//
// Samsung mapping (/sys/class/power_supply/battery, sec_battery):
//   smart_chg (SecurityCenter battery protection): (level << 16) | 0x11 caps the charge at
//   level % through batt_full_capacity, (level << 16) | 0x3 does the same for the navigation
//   mode, 0x10 / 0x2 release it (100). Other smart_chg functions (outdoor 0x5/0x4, low battery
//   fast 0x9, low temperature 0x101) have no Samsung equivalent and are only stored.
//   Wireless reverse charging (Wireless PowerShare): wc_tx_en, only with --wireless, which the init
//   service passes when device.conf declares WIRELESS_CHARGING. sec_battery registers the wireless
//   power supply and wc_tx_en on Samsung phones without a coil too, so the HAL cannot tell; without
//   the flag isWirelessChargingSupported is false and SecurityCenter hides the reverse charging
//   group (the M21s showed it, 01/01/2027).
//   Battery readings: capacity, temp, voltage_now, current_now (mA -> uA), battery_cycle,
//   fg_asoc (state of health), charge_full, charge_full_design, charge_type (quick charge type).
// Keys without an equivalent return "" (the client treats that as unsupported) and setters for
// them are accepted and kept in memory, so a read-back returns what was set.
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
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#define LOG(prio, ...) __android_log_print(prio, "HyOS-MiCharge", __VA_ARGS__)

static constexpr const char* kDescriptor = "vendor.xiaomi.hardware.micharge.IMiCharge";
static constexpr const char* kInstance = "vendor.xiaomi.hardware.micharge.IMiCharge/default";
static constexpr const char* kHash = "f8886a701012d522ea9977256f52b3c47596963d";
static constexpr int32_t kVersion = 2;
static const std::string kBattery = "/sys/class/power_supply/battery/";
static const std::string kThermal = "/sys/class/thermal/thermal_message/";

static std::mutex gLock;
static std::map<std::string, std::string> gStored;  // values set for keys without a node
static int gCommonLevel = 0;                        // battery protection level, 0 = off
static int gNavigationLevel = 0;                    // navigation protection level, 0 = off
static bool gWireless = false;                      // --wireless: Qi charging and PowerShare present

static std::string readNode(const std::string& path) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "";
    char buf[128];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return "";
    buf[n] = 0;
    std::string s(buf);
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

static bool writeNode(const std::string& path, const std::string& value) {
    int fd = open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) { LOG(ANDROID_LOG_ERROR, "open %s: %s", path.c_str(), strerror(errno)); return false; }
    bool ok = write(fd, value.data(), value.size()) == static_cast<ssize_t>(value.size());
    close(fd);
    LOG(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "%s <- %s", path.c_str(), value.c_str());
    return ok;
}

static std::string battery(const char* node) { return readNode(kBattery + node); }

// Samsung current_now is in mA; the power_supply ABI (and Xiaomi) use uA.
static std::string currentUa() {
    std::string ma = battery("current_now");
    return ma.empty() ? ma : std::to_string(strtol(ma.c_str(), nullptr, 10) * 1000);
}

// Xiaomi quick charge type: 0 none, 1 fast, 2 flash (Samsung "Super Fast", 25/45 W).
static std::string quickChargeType() {
    if (battery("status") != "Charging") return "0";
    std::string type = battery("charge_type");
    if (type.find("Super") != std::string::npos) return "2";
    return type == "Fast" ? "1" : "0";
}

static void applyProtection() {
    int level = gCommonLevel > 0 ? gCommonLevel : gNavigationLevel;
    if (level <= 0 || level > 100) level = 100;
    if (level < 50) level = 50;
    writeNode(kBattery + "batt_full_capacity", std::to_string(level));
}

static bool smartCharge(const std::string& value) {
    long v = strtol(value.c_str(), nullptr, 0);
    int func = static_cast<int>(v & 0xffff), level = static_cast<int>((v >> 16) & 0xffff);
    std::lock_guard<std::mutex> guard(gLock);
    gStored["smart_chg"] = value;
    switch (func) {
        case 0x11: gCommonLevel = level > 0 ? level : 80; break;
        case 0x10: gCommonLevel = 0; break;
        case 0x3: gNavigationLevel = level > 0 ? level : 80; break;
        case 0x2: gNavigationLevel = 0; break;
        default:
            LOG(ANDROID_LOG_INFO, "smart_chg 0x%lx kept (no Samsung equivalent)", v);
            return true;
    }
    applyProtection();
    return true;
}

static std::string stored(const std::string& key) {
    std::lock_guard<std::mutex> guard(gLock);
    auto it = gStored.find(key);
    return it != gStored.end() ? it->second : "";
}
static void store(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> guard(gLock);
    gStored[key] = value;
}

static std::string getPath(const std::string& key) {
    if (key == "smart_chg") return stored(key).empty() ? "0" : stored(key);
    if (key == "board_sensor_temp" || key == "sconfig" || key == "ambient_sensor_temp")
        return readNode(kThermal + key);
    if (key == "cycle_count") return battery("battery_cycle");
    if (key == "soh") return battery("fg_asoc");
    if (key == "reverse_chg_mode" || key == "wireless_reverse") return gWireless ? battery("wc_tx_en") : "";
    if (key.find('/') == std::string::npos && key.find("..") == std::string::npos) {
        std::string value = battery(key.c_str());
        if (!value.empty()) return value;
    }
    return stored(key);
}

static bool setPath(const std::string& key, const std::string& value) {
    if (key == "smart_chg") return smartCharge(value);
    if (key == "reverse_chg_mode" || key == "wireless_reverse")
        return gWireless && writeNode(kBattery + "wc_tx_en", value == "0" ? "0" : "1");
    LOG(ANDROID_LOG_DEBUG, "setMiChargePath(%s, %s) kept", key.c_str(), value.c_str());
    store(key, value);
    return true;
}

static std::string getter(transaction_code_t code) {
    switch (code) {
        case 1: return "1";                                   // getBatteryAuthentic
        case 2: return battery("capacity");                   // getBatteryCapacity
        case 3: return battery("charge_full");                // getBatteryChargeFull
        case 4: return quickChargeType();                     // getBatteryChargeType
        case 5: return battery("battery_cycle");              // getBatteryCycleCount
        case 6: return currentUa();                           // getBatteryIbat
        case 8: return battery("fg_asoc");                    // getBatterySoh
        case 9: return battery("temp");                       // getBatteryTbat (0.1 C)
        case 10: return "0";                                  // getBatteryThermaLevel
        case 11: return battery("voltage_now");               // getBatteryVbat (uV)
        case 19: return stored("night_charging").empty() ? "0" : stored("night_charging");
        case 23: return quickChargeType();                    // getQuickChargeType
        case 24: return stored("sb_state").empty() ? "0" : stored("sb_state");
        // getWirelessChargingStatus: in HyperOS "wireless charging" is the reverse (TX) mode of the
        // Control Center tile (MIUISystemUIPlugin WirelessChargingUtil); "1" = on, "0" = off.
        case 30: return gWireless ? battery("wc_tx_en") : "";
        case 32: return gWireless ? battery("wc_tx_en") : "";  // getWirelessReverseStatus
        default: return "";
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
// The allocator length includes the null terminator (binder_parcel.h), so drop it after the read:
// with it, every key compared unequal ("smart_chg\0" != "smart_chg") and the battery protection
// was only stored (device test of 27/11/2026).
static bool readString(const AParcel* in, std::string* s) {
    if (AParcel_readString(in, s, stringAllocator) != STATUS_OK) return false;
    if (!s->empty() && s->back() == '\0') s->pop_back();
    return true;
}

static binder_status_t onTransact(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    std::string key, value;
    switch (code) {
        case 18: case 51: case 53: case 55:  // getMiChargePath and the get*CommonInfo(String)
            if (!readString(in, &key)) return STATUS_BAD_VALUE;
            return replyString(out, getPath(key));
        case 33: return replyInt(out, 1);    // isBatteryLifeFunctionSupported
        case 34: case 36: case 38: return replyInt(out, 0);  // isDPConnected, isUSB32, isWiressFwUpdateSupported
        case 35:                              // isFunctionSupported(String)
            if (!readString(in, &key)) return STATUS_BAD_VALUE;
            return replyInt(out, key == "smart_chg" || (gWireless && key == "wireless_reverse") ? 1 : 0);
        case 37: return replyInt(out, gWireless ? 1 : 0);  // isWirelessChargingSupported
        case 43: case 52: case 54: case 56:  // setMiChargePath and the set*CommonInfo(String, String)
            if (!readString(in, &key) || !readString(in, &value)) return STATUS_BAD_VALUE;
            return replyInt(out, setPath(key, value) ? 0 : -1);
        case 44:                              // setNightChargingState(String): kept, no Samsung schedule
            if (!readString(in, &value)) return STATUS_BAD_VALUE;
            store("night_charging", value);
            return replyInt(out, 0);
        case 46:                              // setSBState(String)
            if (!readString(in, &value)) return STATUS_BAD_VALUE;
            store("sb_state", value);
            return replyInt(out, 0);
        case 49: {                            // setWirelessChargingEnabled(boolean): reverse (TX) mode
            bool enabled = false;
            if (AParcel_readBool(in, &enabled) != STATUS_OK) return STATUS_BAD_VALUE;
            LOG(ANDROID_LOG_INFO, "reverse wireless charging %s", enabled ? "on" : "off");
            if (!gWireless) return replyInt(out, -1);
            return replyInt(out, writeNode(kBattery + "wc_tx_en", enabled ? "1" : "0") ? 0 : -1);
        }
        case 39: case 40: case 41: case 42: case 45: case 47: case 48: case 50:
            if (!readString(in, &value)) return STATUS_BAD_VALUE;
            store("set" + std::to_string(code), value);
            return replyInt(out, 0);
        case 0xfffffe: return replyString(out, kHash);    // getInterfaceHash
        case 0xffffff: return replyInt(out, kVersion);    // getInterfaceVersion
        default:
            if (code >= 1 && code <= 32) return replyString(out, getter(code));
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

static void* onCreate(void* args) { return args; }
static void onDestroy(void*) {}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) gWireless = gWireless || strcmp(argv[i], "--wireless") == 0;
    ABinderProcess_setThreadPoolMaxThreadCount(2);
    ABinderProcess_startThreadPool();
    AIBinder_Class* clazz = AIBinder_Class_define(kDescriptor, onCreate, onDestroy, onTransact);
    AIBinder* binder = AIBinder_new(clazz, nullptr);
    AIBinder_markVintfStability(binder);
    binder_exception_t st = AServiceManager_addService(binder, kInstance);
    if (st != EX_NONE) { LOG(ANDROID_LOG_ERROR, "addService %s failed: %d", kInstance, st); return 1; }
    LOG(ANDROID_LOG_INFO, "%s registered (wireless charging: %s)", kInstance, gWireless ? "yes" : "no");
    ABinderProcess_joinThreadPool();
    return 1;
}
