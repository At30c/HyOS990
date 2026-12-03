/*
 * HyOS990: checks which Samsung camera devices the Exynos 990 HAL3 module runs at the same time
 * (input for the logical SAT camera of camera_wrapper.c). By At30c, GPL-3.0-or-later.
 *
 *   concurrency_test [module] WIDTH HEIGHT ID_A ID_B [SECONDS]   e.g. 1920 1080 0 52 3
 *
 * Opens both devices, configures one YUV output stream on each and streams preview requests on
 * both for SECONDS (default 3), printing the frames and errors per camera. It must run with the
 * provider identity and linker section: started as root from the provider path (bind mount in a
 * private mount namespace) with vendor.camera.provider and cameraserver stopped; it drops to
 * cameraserver and switches to hal_camera_default itself.
 */
#include <dlfcn.h>
#include <grp.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <android/hardware_buffer.h>
#include <hardware/camera3.h>
#include <hardware/camera_common.h>
#include <hardware/hardware.h>

#define MAX_BUFFERS 16

struct cam {
    camera3_callback_ops_t ops;  // first: the HAL hands back this pointer
    const char* id;
    camera3_device_t* dev;
    camera3_stream_t stream;
    AHardwareBuffer* ahb[MAX_BUFFERS];
    buffer_handle_t handle[MAX_BUFFERS];
    atomic_int busy[MAX_BUFFERS];
    atomic_int frames, errors, buffer_errors;
    uint32_t frame_number;
    const camera_metadata_t* settings;
};

static const native_handle_t* (*get_native_handle)(const AHardwareBuffer*);

static void cb_result(const struct camera3_callback_ops* o, const camera3_capture_result_t* r) {
    struct cam* c = (struct cam*)o;
    for (uint32_t i = 0; i < r->num_output_buffers; i++) {
        const camera3_stream_buffer_t* b = &r->output_buffers[i];
        if (b->status != CAMERA3_BUFFER_STATUS_OK) atomic_fetch_add(&c->buffer_errors, 1);
        else atomic_fetch_add(&c->frames, 1);
        for (int k = 0; k < MAX_BUFFERS; k++)
            if (b->buffer == &c->handle[k]) atomic_store(&c->busy[k], 0);
        if (b->release_fence >= 0) close(b->release_fence);
    }
}
static void cb_notify(const struct camera3_callback_ops* o, const camera3_notify_msg_t* m) {
    struct cam* c = (struct cam*)o;
    if (m->type == CAMERA3_MSG_ERROR) {
        if (atomic_fetch_add(&c->errors, 1) < 3) printf("  [%s] notify error %d frame %u\n", c->id,
                                                         m->message.error.error_code, m->message.error.frame_number);
    }
}
static camera3_buffer_request_status_t cb_request(const struct camera3_callback_ops* o, uint32_t n,
                                                  const camera3_buffer_request_t* req, uint32_t* out_n,
                                                  camera3_stream_buffer_ret_t* ret) {
    (void)o; (void)n; (void)req; (void)ret;
    *out_n = 0;
    return CAMERA3_BUF_REQ_FAILED_UNKNOWN;
}
static void cb_return(const struct camera3_callback_ops* o, uint32_t n, const camera3_stream_buffer_t* const* b) {
    (void)o; (void)n; (void)b;
}
static void m_status(const struct camera_module_callbacks* c, int id, int s) { (void)c; (void)id; (void)s; }
static void m_torch(const struct camera_module_callbacks* c, const char* id, int s) { (void)c; (void)id; (void)s; }
static camera_module_callbacks_t g_mcb = {.camera_device_status_change = m_status, .torch_mode_status_change = m_torch};

static camera_module_t* g_module;
static int g_width = 1920, g_height = 1080;

static int setup(struct cam* c, const char* id) {
    memset(c, 0, sizeof(*c));
    c->id = id;
    c->ops.process_capture_result = cb_result;
    c->ops.notify = cb_notify;
    c->ops.request_stream_buffers = cb_request;
    c->ops.return_stream_buffers = cb_return;
    hw_device_t* d = NULL;
    int r = g_module->common.methods->open(&g_module->common, id, &d);
    if (r || !d) { printf("  [%s] open: %d\n", id, r); return -1; }
    c->dev = (camera3_device_t*)d;
    if ((r = c->dev->ops->initialize(c->dev, &c->ops))) { printf("  [%s] initialize: %d\n", id, r); return -1; }
    camera3_stream_t* s = &c->stream;
    s->stream_type = CAMERA3_STREAM_OUTPUT;
    s->width = (uint32_t)g_width;
    s->height = (uint32_t)g_height;
    s->format = HAL_PIXEL_FORMAT_YCbCr_420_888;
    s->usage = GRALLOC_USAGE_SW_READ_OFTEN;
    s->data_space = HAL_DATASPACE_V0_JFIF;
    s->physical_camera_id = "";
    camera3_stream_t* list[1] = {s};
    camera3_stream_configuration_t cfg = {.num_streams = 1, .streams = list,
                                          .operation_mode = CAMERA3_STREAM_CONFIGURATION_NORMAL_MODE};
    if ((r = c->dev->ops->configure_streams(c->dev, &cfg))) { printf("  [%s] configure: %d\n", id, r); return -1; }
    uint32_t n = s->max_buffers < MAX_BUFFERS ? s->max_buffers : MAX_BUFFERS;
    for (uint32_t i = 0; i < n; i++) {
        AHardwareBuffer_Desc desc = {.width = s->width, .height = s->height, .layers = 1,
                                     .format = AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
                                     .usage = s->usage | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN};
        if ((r = AHardwareBuffer_allocate(&desc, &c->ahb[i]))) { printf("  [%s] allocate: %d\n", id, r); return -1; }
        c->handle[i] = get_native_handle(c->ahb[i]);
    }
    c->settings = c->dev->ops->construct_default_request_settings(c->dev, CAMERA3_TEMPLATE_PREVIEW);
    printf("  [%s] ready: %u buffers, usage 0x%llx\n", id, n, (unsigned long long)s->usage);
    return c->settings ? 0 : -1;
}

static void submit(struct cam* c) {
    for (int k = 0; k < MAX_BUFFERS && c->handle[k]; k++) {
        if (atomic_load(&c->busy[k])) continue;
        camera3_stream_buffer_t b = {.stream = &c->stream, .buffer = &c->handle[k],
                                     .status = CAMERA3_BUFFER_STATUS_OK, .acquire_fence = -1, .release_fence = -1};
        camera3_capture_request_t req = {.frame_number = c->frame_number, .settings = c->frame_number ? NULL : c->settings,
                                         .num_output_buffers = 1, .output_buffers = &b};
        atomic_store(&c->busy[k], 1);
        int r = c->dev->ops->process_capture_request(c->dev, &req);
        if (r) {
            atomic_store(&c->busy[k], 0);
            if (atomic_fetch_add(&c->errors, 1) < 3) printf("  [%s] request %u: %d\n", c->id, c->frame_number, r);
            return;
        }
        c->frame_number++;
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getuid() == 0) {  // the provider identity: cameraserver with its rc groups, then the HAL domain
        gid_t groups[] = {1005, 1006, 1004, 1026, 1018};  // audio camera input drmrpc usb
        if (setgroups(5, groups) || setgid(1047) || setuid(1047)) { perror("drop to cameraserver"); return 1; }
        FILE* con = fopen("/proc/thread-self/attr/current", "we");
        if (!con || fputs("u:r:hal_camera_default:s0", con) < 0 || fclose(con)) { perror("setcon"); return 1; }
    }
    const char* path = "/vendor/lib64/hw/camera.exynos990.so";
    int arg = 1;
    if (argc > arg && argv[arg][0] == '/') path = argv[arg++];
    if (argc < arg + 4) { printf("usage: %s [module] W H A B [SECONDS]\n", argv[0]); return 2; }
    g_width = atoi(argv[arg]);
    g_height = atoi(argv[arg + 1]);
    int seconds = argc > arg + 4 ? atoi(argv[arg + 4]) : 3;
    void* nw = dlopen("libnativewindow.so", RTLD_NOW);
    get_native_handle = nw ? dlsym(nw, "AHardwareBuffer_getNativeHandle") : NULL;
    if (!get_native_handle) { printf("no AHardwareBuffer_getNativeHandle\n"); return 1; }
    void* h = dlopen(path, RTLD_NOW);
    if (!h) { printf("dlopen %s: %s\n", path, dlerror()); return 1; }
    g_module = (camera_module_t*)dlsym(h, HAL_MODULE_INFO_SYM_AS_STR);
    if (!g_module) { printf("no HMI\n"); return 1; }
    if (g_module->init) g_module->init();
    if (g_module->set_callbacks) g_module->set_callbacks(&g_mcb);

    static struct cam a, b;
    printf("pair %s + %s, %dx%d, %d s\n", argv[arg + 2], argv[arg + 3], g_width, g_height, seconds);
    if (setup(&a, argv[arg + 2]) || setup(&b, argv[arg + 3])) { printf("  RESULT: setup failed\n"); _exit(1); }
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    do {
        submit(&a);
        submit(&b);
        usleep(2000);
        clock_gettime(CLOCK_MONOTONIC, &now);
    } while (now.tv_sec - start.tv_sec < seconds);
    usleep(300000);
    int fa = atomic_load(&a.frames), fb = atomic_load(&b.frames);
    printf("  [%s] frames %d (%.1f fps), errors %d, buffer errors %d\n", a.id, fa, fa / (double)seconds,
           atomic_load(&a.errors), atomic_load(&a.buffer_errors));
    printf("  [%s] frames %d (%.1f fps), errors %d, buffer errors %d\n", b.id, fb, fb / (double)seconds,
           atomic_load(&b.errors), atomic_load(&b.buffer_errors));
    printf("  RESULT %s+%s: %s\n", a.id, b.id,
           fa > 10 * seconds && fb > 10 * seconds ? "both stream at the same time" : "NOT concurrent");
    // No close: the process exits (the HAL flush on close is not exercised here).
    _exit(0);
}
