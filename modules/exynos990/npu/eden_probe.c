/*
 * HyOS990: runs a TFLite model on the Exynos 990 NPU (or its GPU/CPU) through the Samsung EDEN
 * runtime, to check that open models can be compiled and run there and to time them.
 * By At30c, GPL-3.0-or-later. API declarations: eden_api.h (how they were derived is noted there).
 *
 *   eden_probe [options] MODEL.tflite
 *     --service         use libeden_nn_on_vendor.so (eden_runtime HIDL service) instead of the
 *                       in-process libeden_nn.so
 *     --hw all|npu|gpu|cpu   preference (default npu)
 *     --boost           boost mode
 *     --pref3 N         third preference word (default 0)
 *     --simple          OpenModel(file, id, preference) instead of OpenEdenModel(options) (libVPL's)
 *     --runs N          timed runs after one warm-up (default 20)
 *     --input FILE      raw bytes for input 0 (default: a fixed byte pattern)
 *     --as-hal          from root: drop to cameraserver and the hal_camera_default domain first,
 *                       to see what the camera HAL process may do (pipe the output: | cat)
 *
 * Prints the open (compile) time, every buffer with its shape words and size, the run times and a
 * summary of each output (bytes, checksum, byte min/max/mean) so runs can be compared. Run it from
 * a vendor path (vendor linker section), as the camera probes are run.
 */
#include <dlfcn.h>
#include <errno.h>
#include <grp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "eden_api.h"

_Static_assert(sizeof(EdenPreference) == 12, "EdenPreference");
_Static_assert(sizeof(EdenModelFile) == 40, "EdenModelFile");
_Static_assert(sizeof(EdenModelOptions) == 160, "EdenModelOptions");
_Static_assert(sizeof(EdenBuffer) == 16, "EdenBuffer");
_Static_assert(sizeof(EdenCallback) == 32, "EdenCallback");
_Static_assert(sizeof(EdenRequest) == 40, "EdenRequest");

static struct {
    eden_initialize_fn initialize;
    eden_initialize_target_fn initialize_target;
    eden_open_model_fn open_model;
    eden_open_eden_model_fn open_eden_model;
    eden_allocate_buffers_fn allocate_input, allocate_output;
    eden_get_buffer_shape_fn input_shape, output_shape;
    eden_execute_model_fn execute;
    eden_free_buffers_fn free_buffers;
    eden_close_model_fn close_model;
    eden_shutdown_fn shutdown;
    eden_get_version_fn version;
} E;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_done = PTHREAD_COND_INITIALIZER;

static void notify(eden_addr_t* addr, eden_addr_t value) {
    pthread_mutex_lock(&g_lock);
    *addr = value;
    pthread_cond_broadcast(&g_done);
    pthread_mutex_unlock(&g_lock);
}

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void* sym(void* lib, const char* name, int required) {
    void* p = dlsym(lib, name);
    if (!p && required) { printf("missing symbol %s\n", name); exit(1); }
    return p;
}

// One run: returns 0 and the elapsed time, or the EDEN error / -ETIMEDOUT.
static int run_once(EdenRequest* req, EdenPreference pref, double* ms) {
    eden_addr_t request_id = 0;
    pthread_mutex_lock(&g_lock);
    req->callback->requestId = (eden_addr_t)-1;
    req->callback->executionNum = 1;
    pthread_mutex_unlock(&g_lock);
    double t0 = now_ms();
    int r = E.execute(req, &request_id, pref);
    if (r) return r;
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += 10;  // libVPL waits 10 s
    pthread_mutex_lock(&g_lock);
    while (req->callback->requestId == (eden_addr_t)-1) {
        if (pthread_cond_timedwait(&g_done, &g_lock, &deadline) == ETIMEDOUT) {
            pthread_mutex_unlock(&g_lock);
            return -ETIMEDOUT;
        }
    }
    eden_addr_t value = req->callback->requestId;
    pthread_mutex_unlock(&g_lock);
    *ms = now_ms() - t0;
    if (value != request_id) printf("  note: callback value 0x%llx, request id 0x%llx\n",
                                    (unsigned long long)value, (unsigned long long)request_id);
    return 0;
}

static void describe(const char* kind, uint32_t id, eden_get_buffer_shape_fn shape, EdenBuffer* b, int n) {
    for (int i = 0; i < n; i++) {
        int32_t s[4] = {-1, -1, -1, -1};
        int r = shape ? shape(id, i, &s[0], &s[1], &s[2], &s[3]) : -1;
        printf("%s %d: %d bytes at %p, shape words %d %d %d %d (ret %d)\n", kind, i, b[i].size, b[i].addr,
               s[0], s[1], s[2], s[3], r);
    }
}

static void summarize(EdenBuffer* b, int n) {
    for (int i = 0; i < n; i++) {
        const uint8_t* p = b[i].addr;
        if (!p || b[i].size <= 0) { printf("output %d: no data\n", i); continue; }
        uint32_t sum = 0;
        uint8_t lo = 255, hi = 0;
        double mean = 0;
        for (int32_t k = 0; k < b[i].size; k++) {
            sum = sum * 31 + p[k];
            if (p[k] < lo) lo = p[k];
            if (p[k] > hi) hi = p[k];
            mean += p[k];
        }
        printf("output %d: %d bytes, checksum %08x, bytes min %u max %u mean %.2f, first:", i, b[i].size,
               sum, lo, hi, mean / b[i].size);
        for (int k = 0; k < 8 && k < b[i].size; k++) printf(" %02x", p[k]);
        printf("\n");
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char* lib_name = "libeden_nn.so";
    const char* model = NULL;
    const char* input_path = NULL;
    EdenPreference pref = {EDEN_HW_NPU, EDEN_MODE_NORMAL, 0};
    int simple = 0, runs = 20, as_hal = 0;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (!strcmp(a, "--service")) lib_name = "libeden_nn_on_vendor.so";
        else if (!strcmp(a, "--boost")) pref.mode = EDEN_MODE_BOOST;
        else if (!strcmp(a, "--simple")) simple = 1;
        else if (!strcmp(a, "--as-hal")) as_hal = 1;
        else if (!strcmp(a, "--hw") && i + 1 < argc) {
            const char* h = argv[++i];
            pref.hw = !strcmp(h, "all") ? EDEN_HW_ALL : !strcmp(h, "gpu") ? EDEN_HW_GPU
                    : !strcmp(h, "cpu") ? EDEN_HW_CPU : EDEN_HW_NPU;
        } else if (!strcmp(a, "--pref3") && i + 1 < argc) pref.word8 = atoi(argv[++i]);
        else if (!strcmp(a, "--runs") && i + 1 < argc) runs = atoi(argv[++i]);
        else if (!strcmp(a, "--input") && i + 1 < argc) input_path = argv[++i];
        else if (a[0] != '-' && !model) model = a;
        else { printf("unknown argument %s\n", a); return 2; }
    }
    if (!model) { printf("usage: %s [--service] [--hw all|npu|gpu|cpu] [--boost] [--pref3 N] [--simple] "
                         "[--runs N] [--input FILE] [--as-hal] MODEL.tflite\n", argv[0]); return 2; }

    if (as_hal && getuid() == 0) {  // the camera provider identity, as the camera probes do
        gid_t groups[] = {1005, 1006, 1004, 1026, 1018};  // audio camera input drmrpc usb
        if (setgroups(5, groups) || setgid(1047) || setuid(1047)) { perror("drop to cameraserver"); return 1; }
        FILE* con = fopen("/proc/thread-self/attr/current", "we");
        if (!con || fputs("u:r:hal_camera_default:s0", con) < 0 || fclose(con)) { perror("setcon"); return 1; }
    }

    void* lib = dlopen(lib_name, RTLD_NOW);
    if (!lib) { printf("dlopen %s: %s\n", lib_name, dlerror()); return 1; }
    E.initialize = sym(lib, "Initialize", 1);
    E.initialize_target = sym(lib, "InitializeTarget", 0);
    E.open_model = sym(lib, "OpenModel", 1);
    E.open_eden_model = sym(lib, "OpenEdenModel", 0);
    E.allocate_input = sym(lib, "AllocateInputBuffers", 1);
    E.allocate_output = sym(lib, "AllocateOutputBuffers", 1);
    E.input_shape = sym(lib, "GetInputBufferShape", 0);
    E.output_shape = sym(lib, "GetOutputBufferShape", 0);
    E.execute = sym(lib, "ExecuteModel", 1);
    E.free_buffers = sym(lib, "FreeBuffers", 1);
    E.close_model = sym(lib, "CloseModel", 1);
    E.shutdown = sym(lib, "Shutdown", 1);
    E.version = sym(lib, "GetEdenVersion", 0);
    printf("library %s, model %s, hw %d mode %d word8 %d\n", lib_name, model, pref.hw, pref.mode, pref.word8);

    // libVPL: NPU -> InitializeTarget(4), GPU -> InitializeTarget(2), otherwise Initialize().
    double t0 = now_ms();
    int r = pref.hw == EDEN_HW_NPU && E.initialize_target ? E.initialize_target(EDEN_TARGET_NPU)
          : pref.hw == EDEN_HW_GPU && E.initialize_target ? E.initialize_target(EDEN_TARGET_GPU)
          : E.initialize();
    printf("initialize: %d (%.1f ms)\n", r, now_ms() - t0);
    if (r) return 1;

    EdenModelFile file = {EDEN_MODEL_FORMAT_TFLITE, model, (int32_t)strlen(model) + 1, NULL, 0};
    uint32_t id = 0;
    t0 = now_ms();
    if (simple || !E.open_eden_model) {
        r = E.open_model(&file, &id, pref);
    } else {
        EdenModelOptions options;
        memset(&options, 0, sizeof(options));
        options.modelPreference = pref;
        options.word16 = 5;
        options.word20 = 25000;
        options.word24 = -1;
        options.word28 = 1;
        r = E.open_eden_model(&file, &id, &options);
    }
    printf("open: %d, model id %u (%.1f ms, includes the on-device compile)\n", r, id, now_ms() - t0);
    if (r) { E.shutdown(); return 1; }
    if (E.version) {
        int32_t v = -1;
        printf("eden version: ret %d, value %d\n", E.version(id, &v), v);
    }

    EdenBuffer *in = NULL, *out = NULL;
    int32_t nin = 0, nout = 0;
    r = E.allocate_input(id, &in, &nin);
    printf("allocate inputs: %d, %d buffers\n", r, nin);
    if (r || nin <= 0) goto close;
    r = E.allocate_output(id, &out, &nout);
    printf("allocate outputs: %d, %d buffers\n", r, nout);
    if (r || nout <= 0) goto free_in;
    describe("input", id, E.input_shape, in, nin);
    describe("output", id, E.output_shape, out, nout);

    for (int i = 0; i < nin; i++) {
        uint8_t* p = in[i].addr;
        for (int32_t k = 0; p && k < in[i].size; k++) p[k] = (uint8_t)(k * 7 + i);
    }
    if (input_path) {
        FILE* f = fopen(input_path, "rb");
        size_t got = f ? fread(in[0].addr, 1, (size_t)in[0].size, f) : 0;
        if (f) fclose(f);
        printf("input 0 from %s: %zu of %d bytes\n", input_path, got, in[0].size);
    }

    EdenCallback callback = {0};
    callback.notify = notify;
    EdenRequest req = {id, in, out, &callback, 0};
    double ms = 0, total = 0, best = 1e9, worst = 0;
    r = run_once(&req, pref, &ms);
    printf("warm-up run: %d (%.2f ms)\n", r, ms);
    if (r) goto free_out;
    int done = 0;
    for (; done < runs; done++) {
        if ((r = run_once(&req, pref, &ms))) { printf("run %d: %d\n", done, r); break; }
        total += ms;
        if (ms < best) best = ms;
        if (ms > worst) worst = ms;
    }
    if (done) printf("%d runs: min %.2f ms, mean %.2f ms, max %.2f ms\n", done, best, total / done, worst);
    summarize(out, nout);

free_out:
    printf("free outputs: %d\n", E.free_buffers(id, out));
free_in:
    printf("free inputs: %d\n", E.free_buffers(id, in));
close:
    printf("close: %d\n", E.close_model(id));
    printf("shutdown: %d\n", E.shutdown());
    return r ? 1 : 0;
}
