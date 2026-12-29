// HyOS990 eSIM slot switch for the LineageOS 24.0 vendor base, by At30c, GPL-3.0-or-later.
//
// Same job as sehradio_raw.cpp, but the LineageOS RIL (libril_sem) publishes the Samsung OEM
// interface as AIDL instead of the HIDL vendor.samsung.hardware.radio@2.0::ISehRadio:
//   vendor.samsung.hardware.radio.bridge.ISehRadioBridge/slot1|slot2
//     code 1  setResponseFunctions(ISehRadioBridgeResponse, ISehRadioBridgeIndication)
//     code 2  sendRequestRaw(int32 serial, byte[] data, int32 client), oneway
//   vendor.samsung.hardware.radio.sim.ISehRadioSim/slot1|slot2
//     code 5  setSimOnOff(int32 serial, int32 mode), oneway
// Transaction codes, argument order and flags (FLAG_ONEWAY | FLAG_PRIVATE_VENDOR, 0x10000001)
// were read from the proxies BpSehRadioBridge/BpSehRadioSim of the vendor libraries
// vendor.samsung.hardware.radio.{bridge,sim}-V1-ndk.so. SehRadioBridge::sendRequestRaw in
// libril_sem.so stores the third argument in the request's CommandInfo and rejects a first byte
// >= 88; without registered response functions the reply is simply not delivered, as with the
// HIDL client, which never read it either.
//
// Usage (same as sehradio_raw):
//   hyos_esim <slot1|slot2> <hexadecimal bytes...>     e.g. hyos_esim slot2 15 14 00 06 01 10
//   hyos_esim --sim-onoff <slot1|slot2> <mode>
//   hyos_esim --esim-boot
//   hyos_esim --to-esim | --to-psim     slot 2 to the eSIM or to physical tray 2 (Settings "enable eSIM" switch)
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_status.h>
#include <android/log.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static constexpr const char* kTag = "HyOS-eSIM";
static constexpr const char* kBridge = "vendor.samsung.hardware.radio.bridge.ISehRadioBridge";
static constexpr const char* kSim = "vendor.samsung.hardware.radio.sim.ISehRadioSim";
static constexpr transaction_code_t kSendRequestRaw = FIRST_CALL_TRANSACTION + 1;
static constexpr transaction_code_t kSetSimOnOff = FIRST_CALL_TRANSACTION + 4;
// FLAG_ONEWAY plus the private vendor-stability flag that the generated proxy sets.
static constexpr binder_flags_t kFlags = FLAG_ONEWAY | 0x10000000;

// SimSwitchManager command: 15 14 00 06 01 <action>.
static constexpr uint8_t kSimOff = 0x21;
static constexpr uint8_t kToEsim = 0x10;
// Esim -> Psim (SimSwitchManager.switchSimSlot of the stock TelephonyUI, G986BXXSDEVB1: 0x11 for
// "Esim -> Psim", 0x10 for "Psim -> Esim", between power off 0x21 and power on 0x20 on slot index 1).
static constexpr uint8_t kToPsim = 0x11;
// Set by the TeleService (radio_prop): "1" when the user turned the eSIM off, so the boot service
// leaves channel 2 on tray 2; and the request that starts the switch services (hyos990-esim.rc).
static constexpr const char* kUserOff = "persist.radio.hyos.esim_off";
static constexpr const char* kRequest = "persist.radio.hyos.esim_switch";
static constexpr uint8_t kSimOn = 0x20;

static void logMessage(int priority, const char* fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    __android_log_write(priority, kTag, text);
    printf("%s\n", text);
    fflush(stdout);
}

static std::string prop(const char* name) {
    char value[PROP_VALUE_MAX] = {};
    __system_property_get(name, value);
    return value;
}

// SIM state of a slot in gsm.sim.state ("LOADED,ABSENT").
static std::string simState(int slot) {
    std::string states = prop("gsm.sim.state");
    size_t start = 0;
    for (int i = 0; i < slot; i++) {
        size_t comma = states.find(',', start);
        if (comma == std::string::npos) return "";
        start = comma + 1;
    }
    return states.substr(start, states.find(',', start) - start);
}

// Proxy-only classes: this binary never hosts these interfaces.
static void* onCreate(void* args) { return args; }
static void onDestroy(void*) {}
static binder_status_t onTransact(AIBinder*, transaction_code_t, const AParcel*, AParcel*) {
    return STATUS_UNKNOWN_TRANSACTION;
}

// Gets the service and associates it with a class carrying the interface descriptor, which
// AIBinder_prepareTransaction writes as the interface token.
static AIBinder* service(const char* descriptor, const std::string& instance) {
    static AIBinder_Class* bridge = AIBinder_Class_define(kBridge, onCreate, onDestroy, onTransact);
    static AIBinder_Class* sim = AIBinder_Class_define(kSim, onCreate, onDestroy, onTransact);
    std::string name = std::string(descriptor) + "/" + instance;
    AIBinder* binder = AServiceManager_checkService(name.c_str());
    if (binder == nullptr) {
        logMessage(ANDROID_LOG_ERROR, "service %s unavailable", name.c_str());
        return nullptr;
    }
    if (!AIBinder_associateClass(binder, descriptor == kBridge ? bridge : sim)) {
        logMessage(ANDROID_LOG_ERROR, "%s: interface descriptor mismatch", name.c_str());
        AIBinder_decStrong(binder);
        return nullptr;
    }
    return binder;
}

static bool transact(AIBinder* binder, transaction_code_t code, AParcel* in, const char* what) {
    AParcel* out = nullptr;
    binder_status_t st = AIBinder_transact(binder, code, &in, &out, kFlags);
    if (out != nullptr) AParcel_delete(out);
    AIBinder_decStrong(binder);
    logMessage(st == STATUS_OK ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "%s: status %d", what, st);
    return st == STATUS_OK;
}

static bool sendRaw(const std::string& instance, const std::vector<uint8_t>& bytes) {
    AIBinder* binder = service(kBridge, instance);
    if (binder == nullptr) return false;
    AParcel* in = nullptr;
    if (AIBinder_prepareTransaction(binder, &in) != STATUS_OK) {
        AIBinder_decStrong(binder);
        return false;
    }
    AParcel_writeInt32(in, 0x4859);  // arbitrary serial ("HY"); the reply is not read
    AParcel_writeByteArray(in, reinterpret_cast<const int8_t*>(bytes.data()),
                           static_cast<int32_t>(bytes.size()));
    AParcel_writeInt32(in, 0);  // client id kept in the RIL CommandInfo
    char what[96];
    snprintf(what, sizeof(what), "sendRequestRaw(%s, %zu bytes, last 0x%02x)", instance.c_str(),
             bytes.size(), bytes.empty() ? 0 : bytes.back());
    return transact(binder, kSendRequestRaw, in, what);
}

static bool setSimOnOff(const std::string& instance, int32_t mode) {
    AIBinder* binder = service(kSim, instance);
    if (binder == nullptr) return false;
    AParcel* in = nullptr;
    if (AIBinder_prepareTransaction(binder, &in) != STATUS_OK) {
        AIBinder_decStrong(binder);
        return false;
    }
    AParcel_writeInt32(in, 0x4859);
    AParcel_writeInt32(in, mode);
    char what[64];
    snprintf(what, sizeof(what), "setSimOnOff(%s, %d)", instance.c_str(), mode);
    return transact(binder, kSetSimOnOff, in, what);
}

static bool slot2Command(uint8_t action) {
    return sendRaw("slot2", {0x15, 0x14, 0x00, 0x06, 0x01, action});
}

// Same flow as sehradio_raw.cpp --esim-boot.
static int esimBoot() {
    // The LineageOS RIL names the property persist.radio.esim.slotswitch (radio_prop, seen on
    // 29/11/2026; the old name read empty for 3 minutes and the service gave up), the Samsung RIL
    // persist.ril.esim.slotswitch. It may appear only after sys.boot_completed, when this service
    // already runs, so wait up to 3 minutes for either.
    auto slotSwitch = [] {
        std::string v = prop("persist.radio.esim.slotswitch");
        return v.empty() ? prop("persist.ril.esim.slotswitch") : v;
    };
    for (int i = 0; i < 90 && slotSwitch().empty(); i++) sleep(2);
    if (slotSwitch() != "tsds2") {
        logMessage(ANDROID_LOG_INFO, "model without tray 2/eSIM switch (slotswitch=%s); nothing to do",
                   slotSwitch().c_str());
        return 0;
    }
    std::string sim2;
    for (int i = 0; i < 90; i++) {
        sim2 = simState(1);
        if (!sim2.empty() && sim2 != "NOT_READY" && sim2 != "UNKNOWN") break;
        sleep(2);
    }
    std::string type = prop("ril.simslottype2");
    logMessage(ANDROID_LOG_INFO, "slot 2: state=%s, ril.simslottype2=%s", sim2.c_str(), type.c_str());
    if (type == "1") return 0;
    if (prop(kUserOff) == "1") {
        logMessage(ANDROID_LOG_INFO, "eSIM turned off by the user (%s=1); channel kept on tray 2", kUserOff);
        return 0;
    }
    if (sim2 != "ABSENT") {
        logMessage(ANDROID_LOG_INFO, "physical SIM in tray 2 (%s); channel kept", sim2.c_str());
        return 0;
    }
    logMessage(ANDROID_LOG_WARN, "channel 2 on the empty tray; handing it back to the eSIM");
    if (!slot2Command(kSimOff)) return 1;
    sleep(2);
    if (!slot2Command(kToEsim)) return 1;
    for (int i = 0; i < 10 && prop("ril.simslottype2") != "1"; i++) sleep(1);
    bool switched = prop("ril.simslottype2") == "1";
    if (!slot2Command(kSimOn)) return 1;
    logMessage(switched ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "switch to the eSIM %s (simslottype2=%s)",
               switched ? "confirmed" : "not confirmed", prop("ril.simslottype2").c_str());
    return switched ? 0 : 1;
}

// Slot 2 to the eSIM or to tray 2, in the stock order: power off, switch, wait for ril.simslottype2,
// power on. Clears the request property so the next request with the same value triggers again.
static int switchSlot2(bool toEsim) {
    const char* target = toEsim ? "1" : "0";
    const char* where = toEsim ? "the eSIM" : "tray 2";
    int rc = 0;
    if (prop("ril.simslottype2") == target) {
        logMessage(ANDROID_LOG_INFO, "slot 2 already on %s (ril.simslottype2=%s)", where, target);
    } else if (!slot2Command(kSimOff)) {
        rc = 1;
    } else {
        sleep(2);
        if (!slot2Command(toEsim ? kToEsim : kToPsim)) rc = 1;
        for (int i = 0; rc == 0 && i < 10 && prop("ril.simslottype2") != target; i++) sleep(1);
        bool switched = rc == 0 && prop("ril.simslottype2") == target;
        if (!slot2Command(kSimOn)) rc = 1;
        if (!switched) rc = 1;
        logMessage(rc == 0 ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "switch to %s %s (simslottype2=%s)", where,
                   rc == 0 ? "confirmed" : "not confirmed", prop("ril.simslottype2").c_str());
    }
    __system_property_set(kRequest, "");
    return rc;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--esim-boot") return esimBoot();
    if (argc == 2 && std::string(argv[1]) == "--to-esim") return switchSlot2(true);
    if (argc == 2 && std::string(argv[1]) == "--to-psim") return switchSlot2(false);
    if (argc == 4 && std::string(argv[1]) == "--sim-onoff")
        return setSimOnOff(argv[2], atoi(argv[3])) ? 0 : 1;
    if (argc < 3) {
        fprintf(stderr, "usage: %s <slot1|slot2> <hex bytes...>\n       %s --sim-onoff <slot> <mode>\n"
                        "       %s --esim-boot\n       %s --to-esim|--to-psim\n", argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }
    std::vector<uint8_t> bytes;
    for (int i = 2; i < argc; i++) bytes.push_back(static_cast<uint8_t>(strtoul(argv[i], nullptr, 16)));
    return sendRaw(argv[1], bytes) ? 0 : 1;
}
