// HyOS990: thin perf HAL for HyperOS on Exynos, by At30c, GPL-3.0-or-later.
//
// Serves the two binder interfaces HyperOS calls (docs/hyperos-perf/interfaces.md):
//   vendor.qti.hardware.perf2.IPerf/default          (Qualcomm perf HAL V1, 17 methods)
//   vendor.xiaomi.hardware.uniperf.IUniperf/default  (Xiaomi uniperf V1, 18 methods)
// with no decision logic: every boost request becomes one 16-byte write to /dev/hyperos_perf
// (kernel driver modules/exynos990/hyperos_perf/hyperos_perf.c), which applies the Exynos
// actions. Synchronous calls are answered at once (handles allocated here); queries return
// neutral values. Transaction codes and argument order were read from the donor proxies
// (vendor.qti.hardware.perf2-V1-ndk.so, vendor.xiaomi.hardware.uniperf-V1-ndk.so); no Qualcomm
// or Xiaomi code is used. Nothing is logged per hint (the driver counts them).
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

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#define LOG(prio, ...) __android_log_print(prio, "HyOS-Perf", __VA_ARGS__)

static constexpr const char* kPerf = "vendor.qti.hardware.perf2.IPerf";
static constexpr const char* kUniperf = "vendor.xiaomi.hardware.uniperf.IUniperf";

enum : uint32_t { OP_HINT = 1, OP_RELEASE = 2, OP_LOCK = 3, OP_UNLOCK = 4, OP_EVENT = 5, OP_XIAOMI = 6 };
struct Request { uint32_t op; uint32_t hint; int32_t type; int32_t duration; };

static int gNode = -1;
static std::atomic<int32_t> gNextHandle{1};
static std::mutex gLock;
static std::map<int64_t, Request> gHandles;  // handle -> what it started (for the release)

static void forward(uint32_t op, uint32_t hint, int32_t type, int32_t duration) {
    if (gNode < 0) return;
    Request r{op, hint, type, duration};
    (void)!write(gNode, &r, sizeof(r));
}

// Hint ids in the Qualcomm VENDOR_HINT range go to the classes; other ids (Xiaomi) are counted.
static uint32_t hintOp(int32_t hint) { return (hint >= 0x1000 && hint < 0x1200) ? OP_HINT : OP_XIAOMI; }

static void remember(int64_t handle, const Request& r) {
    std::lock_guard<std::mutex> guard(gLock);
    gHandles[handle] = r;
}
static void releaseHandle(int64_t handle) {
    Request r{};
    {
        std::lock_guard<std::mutex> guard(gLock);
        auto it = gHandles.find(handle);
        if (it == gHandles.end()) return;
        r = it->second;
        gHandles.erase(it);
    }
    if (r.op == OP_HINT) forward(OP_RELEASE, r.hint, r.type, 0);
    else if (r.op == OP_LOCK) forward(OP_UNLOCK, 0, 0, 0);
}

// ---- parcel helpers ----
static bool skipString(const AParcel* in) {
    std::string s;
    return AParcel_readString(in, &s, [](void* d, int32_t n, char** out) {
        auto* str = static_cast<std::string*>(d);
        if (n < 0) { *out = nullptr; return true; }
        str->resize(n); *out = str->data(); return true;
    }) == STATUS_OK;
}
// The allocator length includes the terminating NUL, which is dropped afterwards.
static bool readString(const AParcel* in, std::string* s) {
    if (AParcel_readString(in, s, [](void* d, int32_t n, char** out) {
        auto* str = static_cast<std::string*>(d);
        if (n < 0) { *out = nullptr; return true; }
        str->resize(n); *out = str->data(); return true;
    }) != STATUS_OK) return false;
    if (!s->empty() && s->back() == '\0') s->pop_back();
    return true;
}
static bool readInts(const AParcel* in, std::vector<int32_t>* v) {
    return AParcel_readInt32Array(in, v, [](void* d, int32_t n, int32_t** out) {
        auto* vec = static_cast<std::vector<int32_t>*>(d);
        if (n < 0) { vec->clear(); *out = nullptr; return true; }  // null array
        vec->resize(n); *out = vec->data(); return true;
    }) == STATUS_OK;
}
static bool skipInts(const AParcel* in) { std::vector<int32_t> v; return readInts(in, &v); }
static bool i32(const AParcel* in, int32_t* v) { return AParcel_readInt32(in, v) == STATUS_OK; }
static bool i64(const AParcel* in, int64_t* v) { return AParcel_readInt64(in, v) == STATUS_OK; }
static bool skipBinder(const AParcel* in) {
    AIBinder* b = nullptr;
    if (AParcel_readStrongBinder(in, &b) != STATUS_OK) return false;  // null allowed
    if (b) AIBinder_decStrong(b);
    return true;
}

static binder_status_t ok(AParcel* out) {
    if (out == nullptr) return STATUS_OK;  // oneway
    AStatus* s = AStatus_newOk();
    binder_status_t st = AParcel_writeStatusHeader(out, s);
    AStatus_delete(s);
    return st;
}
static binder_status_t okInt(AParcel* out, int32_t v) {
    binder_status_t st = ok(out);
    return (st != STATUS_OK || out == nullptr) ? st : AParcel_writeInt32(out, v);
}
static binder_status_t okBool(AParcel* out, bool v) {
    binder_status_t st = ok(out);
    return (st != STATUS_OK || out == nullptr) ? st : AParcel_writeBool(out, v);
}
static binder_status_t okString(AParcel* out, const std::string& v) {
    binder_status_t st = ok(out);
    return (st != STATUS_OK || out == nullptr) ? st
            : AParcel_writeString(out, v.c_str(), static_cast<int32_t>(v.size()));
}

// ---- IPerf ----
// hint(int hint, String pkg, int duration, int type, int[] reserved) with an optional leading handle.
static bool readHint(const AParcel* in, bool withHandle, int32_t* handle, int32_t* hint, int32_t* dur,
                     int32_t* type) {
    if (withHandle && !i32(in, handle)) return false;
    return i32(in, hint) && skipString(in) && i32(in, dur) && i32(in, type) && skipInts(in);
}
static int32_t startHint(int32_t hint, int32_t type, int32_t dur) {
    int32_t handle = gNextHandle++;
    uint32_t op = hintOp(hint);
    forward(op, static_cast<uint32_t>(hint), type, dur);
    if (op == OP_HINT) remember(handle, Request{OP_HINT, static_cast<uint32_t>(hint), type, dur});
    return handle;
}

static binder_status_t onPerf(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    int32_t a = 0, b = 0, c = 0, d = 0;
    switch (code) {
        case 1: case 5:  // perfAsyncRequest / perfGetFeedback (int, String, int[]) -> int
            if (!i32(in, &a) || !skipString(in) || !skipInts(in)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 2: case 3:  // perfCallback(De)Register(IPerfCallback, int) -> int
            if (!skipBinder(in) || !i32(in, &a)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 4:  // perfEvent(int event, String pkg, int[]) oneway
            if (!i32(in, &a) || !skipString(in) || !skipInts(in)) return STATUS_BAD_VALUE;
            forward(OP_EVENT, static_cast<uint32_t>(a), 0, 0);
            return ok(out);
        case 6: {  // perfGetProp(String prop, String default) -> String
            std::string prop, def;
            if (!readString(in, &prop) || !readString(in, &def)) return STATUS_BAD_VALUE;
            return okString(out, def);
        }
        case 7:  // perfHint -> handle
            if (!readHint(in, false, nullptr, &b, &c, &d)) return STATUS_BAD_VALUE;
            return okInt(out, startHint(b, d, c));
        case 8: case 9:  // perfHintAcqRel / perfHintRenew(int handle, ...) -> handle
            if (!readHint(in, true, &a, &b, &c, &d)) return STATUS_BAD_VALUE;
            if (a > 0) releaseHandle(a);
            return okInt(out, startHint(b, d, c));
        case 10: case 11: {  // perfLockAcqAndRelease / perfLockAcquire(int handle, int dur, int[], int[])
            if (!i32(in, &a) || !i32(in, &c) || !skipInts(in) || !skipInts(in)) return STATUS_BAD_VALUE;
            if (a > 0) releaseHandle(a);
            int32_t handle = gNextHandle++;
            forward(OP_LOCK, 0, 0, c);
            remember(handle, Request{OP_LOCK, 0, 0, c});
            return okInt(out, handle);
        }
        case 12:  // perfLockCmd(int, int) -> int
            if (!i32(in, &a) || !i32(in, &b)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 13:  // perfLockRelease(int handle, int[]) -> void
            if (!i32(in, &a) || !skipInts(in)) return STATUS_BAD_VALUE;
            releaseHandle(a);
            return ok(out);
        case 14:  // perfProfile(int, int, int) -> int
            if (!i32(in, &a) || !i32(in, &b) || !i32(in, &c)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 15:  // perfSetProp(String, String) -> int
            if (!skipString(in) || !skipString(in)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 16:  // perfSyncRequest(int, String, int[]) -> String
            if (!i32(in, &a) || !skipString(in) || !skipInts(in)) return STATUS_BAD_VALUE;
            return okString(out, "");
        case 17:  // perfHintAsync(int handle, int hint, String, int dur, int type, int[]) oneway
            if (!readHint(in, true, &a, &b, &c, &d)) return STATUS_BAD_VALUE;
            if (a > 0) releaseHandle(a);
            startHint(b, d, c);
            return ok(out);
        default:
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

// ---- IUniperf ----
static binder_status_t onUniperf(AIBinder*, transaction_code_t code, const AParcel* in, AParcel* out) {
    int64_t h = 0, h2 = 0;
    int32_t a = 0, b = 0, c = 0;
    bool flag = false;
    switch (code) {
        case 1: case 2: case 15: case 16: {  // perfLockAcquire*/perfSetFreqlevel*(long h, [long h2,] int dur, int[], int[]) oneway
            bool update = code == 2 || code == 16;
            if (!i64(in, &h) || (update && !i64(in, &h2)) || !i32(in, &c) || !skipInts(in) || !skipInts(in))
                return STATUS_BAD_VALUE;
            if (update) releaseHandle(h);
            int64_t handle = update ? h2 : h;
            forward(OP_LOCK, 0, 0, c);
            remember(handle, Request{OP_LOCK, 0, 0, c});
            return ok(out);
        }
        case 3: case 4: {  // perfHintAsync(long h, int hint, int dur, int type, String, int[]) / Update(long, long, ...)
            bool update = code == 4;
            if (!i64(in, &h) || (update && !i64(in, &h2)) || !i32(in, &a) || !i32(in, &b) || !i32(in, &c) ||
                !skipString(in) || !skipInts(in))
                return STATUS_BAD_VALUE;
            if (update) releaseHandle(h);
            uint32_t op = hintOp(a);
            forward(op, static_cast<uint32_t>(a), c, b);
            if (op == OP_HINT) remember(update ? h2 : h, Request{OP_HINT, static_cast<uint32_t>(a), c, b});
            return ok(out);
        }
        case 5:  // perfReleaseAsync(long h, int[]) oneway
            if (!i64(in, &h) || !skipInts(in)) return STATUS_BAD_VALUE;
            releaseHandle(h);
            return ok(out);
        case 6:  // perfSetTidQos(int tid, int qos, bool) -> bool
            if (!i32(in, &a) || !i32(in, &b) || AParcel_readBool(in, &flag) != STATUS_OK) return STATUS_BAD_VALUE;
            return okBool(out, true);
        case 7:  // perfSetTidQosLevel(int, int, int) -> bool
            if (!i32(in, &a) || !i32(in, &b) || !i32(in, &c)) return STATUS_BAD_VALUE;
            return okBool(out, true);
        case 8: case 9:  // perfGetPidQos / perfGetTidQos(int) -> int
            if (!i32(in, &a)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 10:  // perfSetTaskRtg(int, int) -> bool
            if (!i32(in, &a) || !i32(in, &b)) return STATUS_BAD_VALUE;
            return okBool(out, true);
        case 11: case 12:  // perfResetTaskRtg / perfEnableAsyncBinderFlag(int) -> bool
            if (!i32(in, &a)) return STATUS_BAD_VALUE;
            return okBool(out, true);
        case 13: case 14:  // perfSetMiSchedRelaxed/Sync(int) oneway
            if (!i32(in, &a)) return STATUS_BAD_VALUE;
            return ok(out);
        case 17:  // perfGetFeedback(int, String, int, int[]) -> int
            if (!i32(in, &a) || !skipString(in) || !i32(in, &b) || !skipInts(in)) return STATUS_BAD_VALUE;
            return okInt(out, 0);
        case 18: {  // perfGetProp(String, String) -> String
            std::string prop, def;
            if (!readString(in, &prop) || !readString(in, &def)) return STATUS_BAD_VALUE;
            return okString(out, def);
        }
        default:
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

static void* onCreate(void* args) { return args; }
static void onDestroy(void*) {}

static bool publish(const char* descriptor, AIBinder_Class_onTransact handler) {
    AIBinder_Class* clazz = AIBinder_Class_define(descriptor, onCreate, onDestroy, handler);
    AIBinder* binder = AIBinder_new(clazz, nullptr);
    AIBinder_markVintfStability(binder);  // declared in the vendor VINTF manifest, called from system
    std::string instance = std::string(descriptor) + "/default";
    binder_exception_t st = AServiceManager_addService(binder, instance.c_str());
    if (st != EX_NONE) { LOG(ANDROID_LOG_ERROR, "addService %s failed: %d", instance.c_str(), st); return false; }
    LOG(ANDROID_LOG_INFO, "%s registered", instance.c_str());
    return true;
}

int main() {
    gNode = open("/dev/hyperos_perf", O_WRONLY | O_CLOEXEC);
    if (gNode < 0) LOG(ANDROID_LOG_ERROR, "/dev/hyperos_perf unavailable: hints answered but not applied");
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    ABinderProcess_startThreadPool();
    bool perf = publish(kPerf, onPerf);
    bool uniperf = publish(kUniperf, onUniperf);
    if (!perf && !uniperf) return 1;
    ABinderProcess_joinThreadPool();
    return 1;
}
