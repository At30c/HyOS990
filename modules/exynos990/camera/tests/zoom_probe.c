/*
 * HyOS990: probes a Samsung Exynos 990 HAL3 logical camera (the hidden seamless zoom cameras, for
 * example 20 = main + tele + ultra wide) for the tele work of the camera module wrapper.
 * By At30c, GPL-3.0-or-later.
 *
 *   zoom_probe [module] ID [WIDTH HEIGHT [RATIO...]]   e.g. 20 1920 1080 1 0.5 2 3 4 10 1
 *
 * 1. Prints the static metadata of ID (every entry, vendor tags by name, long arrays cut short).
 * 2. Opens ID, configures one YUV stream and streams preview requests. For each zoom ratio
 *    (default 1 0.5 1 2 3 4 10 1) it sets samsung.android.scaler.zoomRatio (and
 *    android.control.zoomRatio when the camera lists it) and holds it for 2 s, printing the frames,
 *    the longest gap between frames (the switch hitch) and the result tags that tell the active
 *    lens (android.logicalMultiCamera.activePhysicalId and the Samsung zoom/lens result tags).
 *
 * Same run conditions as concurrency_test.c: started as root from the provider path in a private
 * mount namespace, with vendor.camera.provider and cameraserver stopped; it drops to cameraserver
 * and switches to hal_camera_default itself; pipe the output (| cat). It never closes the device
 * (the Samsung HAL crashes in ExynosCamera::flush on close in some states).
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
#include <system/camera_metadata.h>
#include <system/camera_vendor_tags.h>

// Exported by libcamera_metadata (camera_metadata_hidden.h in AOSP, not in the public headers).
int set_camera_metadata_vendor_ops(const vendor_tag_ops_t* query_ops);

#define MAX_BUFFERS 16

static const native_handle_t* (*get_native_handle)(const AHardwareBuffer*);
static camera_module_t* g_module;
static vendor_tag_ops_t g_vops;
static int g_have_vops;

/* --- Metadata printing. --- */

static const char* tag_section(uint32_t tag) {
    const char* s = get_camera_metadata_section_name(tag);
    return s ? s : "?";
}
static const char* tag_name(uint32_t tag) {
    const char* n = get_camera_metadata_tag_name(tag);
    return n ? n : "?";
}

static void print_entry(const camera_metadata_ro_entry_t* e, size_t max) {
    printf("  %s.%s (0x%08x) [%zu]:", tag_section(e->tag), tag_name(e->tag), e->tag, e->count);
    size_t n = e->count < max ? e->count : max;
    switch (e->type) {
        case TYPE_BYTE:
            if (e->count > 1 && e->data.u8[e->count - 1] == 0) {  // most byte arrays are strings
                printf(" \"%.*s\"", (int)e->count - 1, (const char*)e->data.u8);
                n = e->count;
                break;
            }
            for (size_t i = 0; i < n; i++) printf(" %u", e->data.u8[i]);
            break;
        case TYPE_INT32: for (size_t i = 0; i < n; i++) printf(" %d", e->data.i32[i]); break;
        case TYPE_FLOAT: for (size_t i = 0; i < n; i++) printf(" %g", e->data.f[i]); break;
        case TYPE_INT64: for (size_t i = 0; i < n; i++) printf(" %lld", (long long)e->data.i64[i]); break;
        case TYPE_DOUBLE: for (size_t i = 0; i < n; i++) printf(" %g", e->data.d[i]); break;
        case TYPE_RATIONAL:
            for (size_t i = 0; i < n; i++) printf(" %d/%d", e->data.r[i].numerator, e->data.r[i].denominator);
            break;
        default: printf(" (type %u)", e->type);
    }
    if (n < e->count) printf(" ...");
    printf("\n");
}

static void dump(const camera_metadata_t* m, size_t max) {
    size_t count = get_camera_metadata_entry_count(m);
    for (size_t i = 0; i < count; i++) {
        camera_metadata_ro_entry_t e;
        if (!get_camera_metadata_ro_entry(m, i, &e)) print_entry(&e, max);
    }
}

/* Tag id by "section.name" (vendor sections included). */
static int find_tag(const char* full, uint32_t* out) {
    const char* dot = strrchr(full, '.');
    if (!dot) return -1;
    size_t slen = (size_t)(dot - full);
    if (g_have_vops) {
        int n = g_vops.get_tag_count(&g_vops);
        uint32_t* tags = calloc((size_t)(n > 0 ? n : 1), sizeof(*tags));
        g_vops.get_all_tags(&g_vops, tags);
        for (int i = 0; i < n; i++) {
            const char* s = g_vops.get_section_name(&g_vops, tags[i]);
            const char* t = g_vops.get_tag_name(&g_vops, tags[i]);
            if (s && t && strlen(s) == slen && !strncmp(s, full, slen) && !strcmp(t, dot + 1)) {
                *out = tags[i];
                free(tags);
                return 0;
            }
        }
        free(tags);
    }
    if (!strcmp(full, "android.control.zoomRatio")) { *out = ANDROID_CONTROL_ZOOM_RATIO; return 0; }
    return -1;
}

/* --- Streaming. --- */

struct cam {
    camera3_callback_ops_t ops;  // first: the HAL hands back this pointer
    camera3_device_t* dev;
    camera3_stream_t stream;
    AHardwareBuffer* ahb[MAX_BUFFERS];
    buffer_handle_t handle[MAX_BUFFERS];
    atomic_int busy[MAX_BUFFERS];
    atomic_int frames, errors, buffer_errors;
    uint32_t frame_number;
    pthread_mutex_t lock;
    struct timespec last;
    double max_gap_ms;
    char active[64], last_report[512];
};

static double ms_since(const struct timespec* a, const struct timespec* b) {
    return (b->tv_sec - a->tv_sec) * 1e3 + (b->tv_nsec - a->tv_nsec) / 1e6;
}

/* Result tags worth printing: the active lens and anything Samsung says about zoom or lenses. */
static void report_result(struct cam* c, const camera_metadata_t* m) {
    char line[512] = "";
    size_t count = get_camera_metadata_entry_count(m);
    for (size_t i = 0; i < count; i++) {
        camera_metadata_ro_entry_t e;
        if (get_camera_metadata_ro_entry(m, i, &e)) continue;
        const char* s = tag_section(e.tag);
        const char* n = tag_name(e.tag);
        int wanted = e.tag == ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID || e.tag == ANDROID_CONTROL_ZOOM_RATIO ||
                     (!strncmp(s, "samsung", 7) && (strcasestr(n, "zoom") || strcasestr(n, "cam") ||
                                                    strcasestr(n, "lens") || strcasestr(n, "physical")));
        if (!wanted) continue;
        char v[96] = "";
        if (e.type == TYPE_BYTE) snprintf(v, sizeof(v), "\"%.*s\"", (int)(e.count > 40 ? 40 : e.count), (const char*)e.data.u8);
        else if (e.type == TYPE_INT32) snprintf(v, sizeof(v), "%d", e.count ? e.data.i32[0] : 0);
        else if (e.type == TYPE_FLOAT) snprintf(v, sizeof(v), "%g", e.count ? e.data.f[0] : 0.f);
        else if (e.type == TYPE_INT64) snprintf(v, sizeof(v), "%lld", e.count ? (long long)e.data.i64[0] : 0LL);
        else snprintf(v, sizeof(v), "(type %u)", e.type);
        size_t len = strlen(line);
        snprintf(line + len, sizeof(line) - len, " %s=%s", n, v);
        if (e.tag == ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID)
            snprintf(c->active, sizeof(c->active), "%.*s", (int)e.count, (const char*)e.data.u8);
    }
    if (line[0] && strcmp(line, c->last_report)) {  // print only changes
        printf("    result:%s\n", line);
        snprintf(c->last_report, sizeof(c->last_report), "%s", line);
    }
}

static void cb_result(const struct camera3_callback_ops* o, const camera3_capture_result_t* r) {
    struct cam* c = (struct cam*)o;
    pthread_mutex_lock(&c->lock);
    if (r->result) report_result(c, r->result);
    for (uint32_t i = 0; i < r->num_output_buffers; i++) {
        const camera3_stream_buffer_t* b = &r->output_buffers[i];
        if (b->status != CAMERA3_BUFFER_STATUS_OK) atomic_fetch_add(&c->buffer_errors, 1);
        else {
            atomic_fetch_add(&c->frames, 1);
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (c->last.tv_sec) {
                double gap = ms_since(&c->last, &now);
                if (gap > c->max_gap_ms) c->max_gap_ms = gap;
            }
            c->last = now;
        }
        for (int k = 0; k < MAX_BUFFERS; k++)
            if (b->buffer == &c->handle[k]) atomic_store(&c->busy[k], 0);
        if (b->release_fence >= 0) close(b->release_fence);
    }
    pthread_mutex_unlock(&c->lock);
}
static void cb_notify(const struct camera3_callback_ops* o, const camera3_notify_msg_t* m) {
    struct cam* c = (struct cam*)o;
    if (m->type == CAMERA3_MSG_ERROR && atomic_fetch_add(&c->errors, 1) < 5)
        printf("    notify error %d frame %u\n", m->message.error.error_code, m->message.error.frame_number);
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

static int setup(struct cam* c, const char* id, int w, int h) {
    c->ops.process_capture_result = cb_result;
    c->ops.notify = cb_notify;
    c->ops.request_stream_buffers = cb_request;
    c->ops.return_stream_buffers = cb_return;
    pthread_mutex_init(&c->lock, NULL);
    hw_device_t* d = NULL;
    int r = g_module->common.methods->open(&g_module->common, id, &d);
    if (r || !d) { printf("open %s: %d\n", id, r); return -1; }
    c->dev = (camera3_device_t*)d;
    if ((r = c->dev->ops->initialize(c->dev, &c->ops))) { printf("initialize: %d\n", r); return -1; }
    camera3_stream_t* s = &c->stream;
    memset(s, 0, sizeof(*s));  // the HAL refused a garbage rotation ("Invalid stream rotation 95")
    s->stream_type = CAMERA3_STREAM_OUTPUT;
    s->width = (uint32_t)w;
    s->height = (uint32_t)h;
    s->format = HAL_PIXEL_FORMAT_YCbCr_420_888;
    s->usage = GRALLOC_USAGE_SW_READ_OFTEN;
    s->data_space = HAL_DATASPACE_V0_JFIF;
    s->physical_camera_id = "";
    camera3_stream_t* list[1] = {s};
    camera3_stream_configuration_t cfg = {.num_streams = 1, .streams = list,
                                          .operation_mode = CAMERA3_STREAM_CONFIGURATION_NORMAL_MODE};
    if ((r = c->dev->ops->configure_streams(c->dev, &cfg))) { printf("configure: %d\n", r); return -1; }
    uint32_t n = s->max_buffers < MAX_BUFFERS ? s->max_buffers : MAX_BUFFERS;
    for (uint32_t i = 0; i < n; i++) {
        AHardwareBuffer_Desc desc = {.width = s->width, .height = s->height, .layers = 1,
                                     .format = AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
                                     .usage = s->usage | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN};
        if ((r = AHardwareBuffer_allocate(&desc, &c->ahb[i]))) { printf("allocate: %d\n", r); return -1; }
        c->handle[i] = get_native_handle(c->ahb[i]);
    }
    printf("streaming %dx%d with %u buffers\n", w, h, n);
    return 0;
}

static void submit(struct cam* c, const camera_metadata_t* settings) {
    for (int k = 0; k < MAX_BUFFERS && c->handle[k]; k++) {
        if (atomic_load(&c->busy[k])) continue;
        camera3_stream_buffer_t b = {.stream = &c->stream, .buffer = &c->handle[k],
                                     .status = CAMERA3_BUFFER_STATUS_OK, .acquire_fence = -1, .release_fence = -1};
        camera3_capture_request_t req = {.frame_number = c->frame_number, .settings = settings,
                                         .num_output_buffers = 1, .output_buffers = &b};
        atomic_store(&c->busy[k], 1);
        int r = c->dev->ops->process_capture_request(c->dev, &req);
        if (r) {
            atomic_store(&c->busy[k], 0);
            if (atomic_fetch_add(&c->errors, 1) < 5) printf("    request %u: %d\n", c->frame_number, r);
            return;
        }
        settings = NULL;  // sticky after the first request of a step
        c->frame_number++;
    }
}

/* Settings for one zoom step: the defaults plus the zoom tags. */
static camera_metadata_t* zoom_settings(const camera_metadata_t* base, uint32_t samsung_tag, int has_samsung,
                                        int android_zoom, float ratio) {
    camera_metadata_t* m = allocate_camera_metadata(get_camera_metadata_entry_count(base) + 4,
                                                    get_camera_metadata_data_count(base) + 64);
    append_camera_metadata(m, base);
    camera_metadata_entry_t e;
    if (has_samsung) {
        if (!find_camera_metadata_entry(m, samsung_tag, &e)) update_camera_metadata_entry(m, e.index, &ratio, 1, NULL);
        else add_camera_metadata_entry(m, samsung_tag, &ratio, 1);
    }
    if (android_zoom) {
        if (!find_camera_metadata_entry(m, ANDROID_CONTROL_ZOOM_RATIO, &e))
            update_camera_metadata_entry(m, e.index, &ratio, 1, NULL);
        else add_camera_metadata_entry(m, ANDROID_CONTROL_ZOOM_RATIO, &ratio, 1);
    }
    return m;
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
    if (argc < arg + 1) { printf("usage: %s [module] ID [W H [RATIO...]]\n", argv[0]); return 2; }
    const char* id = argv[arg++];
    int w = argc > arg + 1 ? atoi(argv[arg]) : 1920, h = argc > arg + 1 ? atoi(argv[arg + 1]) : 1080;
    if (argc > arg + 1) arg += 2;
    float ratios[32] = {1, 0.5f, 1, 2, 3, 4, 10, 1};
    int nratios = 8;
    if (argc > arg) {
        nratios = 0;
        for (; arg < argc && nratios < 32; arg++) ratios[nratios++] = strtof(argv[arg], NULL);
    }

    void* nw = dlopen("libnativewindow.so", RTLD_NOW);
    get_native_handle = nw ? dlsym(nw, "AHardwareBuffer_getNativeHandle") : NULL;
    if (!get_native_handle) { printf("no AHardwareBuffer_getNativeHandle\n"); return 1; }
    void* lib = dlopen(path, RTLD_NOW);
    if (!lib) { printf("dlopen %s: %s\n", path, dlerror()); return 1; }
    g_module = (camera_module_t*)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
    if (!g_module) { printf("no HMI\n"); return 1; }
    if (g_module->init) g_module->init();
    if (g_module->set_callbacks) g_module->set_callbacks(&g_mcb);
    if (g_module->get_vendor_tag_ops) {
        g_module->get_vendor_tag_ops(&g_vops);
        g_have_vops = !set_camera_metadata_vendor_ops(&g_vops);
    }

    // 1. Static metadata.
    struct camera_info info;
    memset(&info, 0, sizeof(info));
    int r = g_module->get_camera_info(atoi(id), &info);
    printf("camera %s: get_camera_info %d, facing %d, orientation %d, cost %d\n", id, r, info.facing,
           info.orientation, info.resource_cost);
    if (r || !info.static_camera_characteristics) return 1;
    for (size_t i = 0; i < info.conflicting_devices_length; i++) printf("  conflicts with %s\n", info.conflicting_devices[i]);
    printf("static metadata:\n");
    dump(info.static_camera_characteristics, 24);

    uint32_t samsung_zoom = 0;
    int has_samsung = !find_tag("samsung.android.scaler.zoomRatio", &samsung_zoom);
    camera_metadata_ro_entry_t e;
    int android_zoom = !find_camera_metadata_ro_entry(info.static_camera_characteristics, ANDROID_CONTROL_ZOOM_RATIO_RANGE, &e);
    printf("zoom control: samsung.android.scaler.zoomRatio %s, android.control.zoomRatio %s\n",
           has_samsung ? "found" : "missing", android_zoom ? "listed" : "not listed");

    // 2. Zoom sweep.
    static struct cam c;
    if (setup(&c, id, w, h)) { printf("RESULT: setup failed\n"); _exit(1); }
    const camera_metadata_t* defaults = c.dev->ops->construct_default_request_settings(c.dev, CAMERA3_TEMPLATE_PREVIEW);
    if (!defaults) { printf("RESULT: no default settings\n"); _exit(1); }
    printf("default preview settings (Samsung entries):\n");
    for (size_t i = 0; i < get_camera_metadata_entry_count(defaults); i++)
        if (!get_camera_metadata_ro_entry(defaults, i, &e) && !strncmp(tag_section(e.tag), "samsung", 7)) print_entry(&e, 8);

    for (int s = 0; s < nratios; s++) {
        camera_metadata_t* settings = zoom_settings(defaults, samsung_zoom, has_samsung, android_zoom, ratios[s]);
        pthread_mutex_lock(&c.lock);
        c.max_gap_ms = 0;
        pthread_mutex_unlock(&c.lock);
        int f0 = atomic_load(&c.frames);
        printf("step %d: zoom %g\n", s, ratios[s]);
        struct timespec start, now;
        clock_gettime(CLOCK_MONOTONIC, &start);
        int first = 1;
        do {
            submit(&c, first ? settings : NULL);
            first = 0;
            usleep(2000);
            clock_gettime(CLOCK_MONOTONIC, &now);
        } while (ms_since(&start, &now) < 2000);
        pthread_mutex_lock(&c.lock);
        printf("  frames %d, longest gap %.0f ms, active %s, errors %d, buffer errors %d\n",
               atomic_load(&c.frames) - f0, c.max_gap_ms, c.active[0] ? c.active : "-",
               atomic_load(&c.errors), atomic_load(&c.buffer_errors));
        pthread_mutex_unlock(&c.lock);
        // The settings stay referenced by in-flight requests in some HALs: keep them alive.
    }
    usleep(300000);
    printf("RESULT: sweep done\n");
    _exit(0);
}
