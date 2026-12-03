/*
 * HyOS990 logical (SAT) camera of the camera module wrapper. By At30c, GPL-3.0-or-later.
 *
 * The Samsung Exynos 990 HAL exposes each lens as its own camera. The HyperOS camera app only zooms
 * across lenses through a logical camera (Xiaomi SAT role 60). This file publishes one logical
 * camera made of physical Samsung cameras (main first) and runs it:
 *
 *   - static info: the main camera's, plus LOGICAL_MULTI_CAMERA, the physical ids and a zoom ratio
 *     range that spans every lens (each lens' magnification against the main one comes from its
 *     focal length and sensor width);
 *   - requests: the logical zoom picks the lens (the widest lens whose magnification it reaches,
 *     with a small hysteresis); that lens gets the zoom divided by its magnification and a full
 *     crop region. Framework buffers go straight to the active lens through per-lens shadow streams
 *     (each HAL instance keeps its own stream private data);
 *   - results: frame numbers and streams are mapped back, the zoom ratio is turned back into the
 *     logical value and android.logicalMultiCamera.activePhysicalId is added;
 *   - a lens switch waits for the in-flight requests of the previous lens, so shutters and results
 *     stay in frame order;
 *   - the other lenses are opened and configured on first use: the Samsung HAL crashes when a
 *     device that never streamed is closed (ExynosCamera::flush).
 */

#define LOG_TAG "hyos_camera"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <android/log.h>
#include <system/camera_metadata.h>

#include "logical_camera.h"

#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define MAX_STREAMS 8
#define RING 128
#define MAX_BUFS 8

struct logical_def g_logical = {.id = -1};

struct lens_geometry {
    float mag;         // magnification against the main lens
    float zmin, zmax;  // the lens' own zoom ratio range
    int32_t active[4];
};

struct inflight {
    int used;
    uint32_t phys_frame, logical_frame;
    int buffers_left, meta_done;
};

struct logical_dev;

struct phys {
    camera3_callback_ops_t ops;
    struct logical_dev* owner;
    int index;
    int id;
    char name[12];
    camera3_device_t* dev;
    int configured_gen;
    int streamed;
    int need_full_settings;
    camera3_stream_t shadow[MAX_STREAMS];
    struct lens_geometry geo;
    uint32_t next_frame;
    int inflight;
    struct inflight ring[RING];
};

struct logical_dev {
    camera3_device_t dev;  // first: the framework's handle
    const camera3_callback_ops_t* cb;
    camera_module_t* real;
    struct phys p[LOGICAL_MAX_PHYSICAL];
    int n;
    int active;
    camera3_stream_t* streams[MAX_STREAMS];
    int nstreams;
    uint32_t op_mode;
    camera_metadata_t* session_params;
    int config_gen;
    camera_metadata_t* sticky;
    float zoom;
    uint32_t partial_count;  // android.request.partialResultCount of the main lens
    pthread_mutex_t lock;
    pthread_cond_t cond;
};

/* --- Metadata helpers. --- */

static int ro_entry(const camera_metadata_t* m, uint32_t tag, camera_metadata_ro_entry_t* e) {
    return m ? find_camera_metadata_ro_entry(m, tag, e) : -1;
}

static float meta_f(const camera_metadata_t* m, uint32_t tag, int i, float fallback) {
    camera_metadata_ro_entry_t e;
    return ro_entry(m, tag, &e) == 0 && (int)e.count > i ? e.data.f[i] : fallback;
}

static int32_t meta_i(const camera_metadata_t* m, uint32_t tag, int i, int32_t fallback) {
    camera_metadata_ro_entry_t e;
    return ro_entry(m, tag, &e) == 0 && (int)e.count > i ? e.data.i32[i] : fallback;
}

/* Sets (adds or replaces) an entry; the metadata must have room. */
static int put(camera_metadata_t* m, uint32_t tag, const void* data, size_t count) {
    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(m, tag, &e) == 0) return update_camera_metadata_entry(m, e.index, data, count, NULL);
    return add_camera_metadata_entry(m, tag, data, count);
}

static camera_metadata_t* clone_with_room(const camera_metadata_t* src, size_t entries, size_t data) {
    camera_metadata_t* m = allocate_camera_metadata(get_camera_metadata_entry_count(src) + entries,
                                                    get_camera_metadata_data_count(src) + data);
    if (m && append_camera_metadata(m, src) != 0) { free_camera_metadata(m); m = NULL; }
    return m;
}

/* Adds tags to an int32 key list (availableCharacteristicsKeys...), skipping the present ones. */
static void add_keys(camera_metadata_t* m, uint32_t list, const int32_t* keys, int n) {
    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(m, list, &e) != 0) return;
    int32_t* all = calloc(e.count + (size_t)n, sizeof(int32_t));
    if (!all) return;
    memcpy(all, e.data.i32, e.count * sizeof(int32_t));
    size_t count = e.count;
    for (int k = 0; k < n; k++) {
        int present = 0;
        for (size_t i = 0; i < e.count; i++) present |= all[i] == keys[k];
        if (!present) all[count++] = keys[k];
    }
    update_camera_metadata_entry(m, e.index, all, count, NULL);
    free(all);
}

static int geometry(camera_module_t* real, int id, struct lens_geometry* g, float* ratio) {
    struct camera_info info;
    if (real->get_camera_info(id, &info) != 0 || !info.static_camera_characteristics) return -1;
    const camera_metadata_t* m = info.static_camera_characteristics;
    float f = meta_f(m, ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, 0, 0);
    float w = meta_f(m, ANDROID_SENSOR_INFO_PHYSICAL_SIZE, 0, 0);
    int32_t pixel_w = meta_i(m, ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, 0, 0);
    for (int i = 0; i < 4; i++) g->active[i] = meta_i(m, ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, i, 0);
    if (f <= 0 || w <= 0 || pixel_w <= 0 || g->active[2] <= 0) return -1;
    *ratio = f / (w * (float)g->active[2] / (float)pixel_w);  // focal length / active width
    g->zmin = meta_f(m, ANDROID_CONTROL_ZOOM_RATIO_RANGE, 0, 1.0f);
    g->zmax = meta_f(m, ANDROID_CONTROL_ZOOM_RATIO_RANGE, 1, meta_f(m, ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, 0, 1.0f));
    return 0;
}

static int all_geometry(camera_module_t* real, struct lens_geometry* g) {
    float ratio[LOGICAL_MAX_PHYSICAL];
    for (int i = 0; i < g_logical.count; i++)
        if (geometry(real, g_logical.physical[i], &g[i], &ratio[i]) != 0) return -1;
    for (int i = 0; i < g_logical.count; i++) g[i].mag = ratio[i] / ratio[0];
    return 0;
}

int logical_camera_info(camera_module_t* real, struct camera_info* info, camera_metadata_t** out) {
    struct lens_geometry g[LOGICAL_MAX_PHYSICAL];
    if (g_logical.count < 2 || all_geometry(real, g) != 0) return -EINVAL;
    struct camera_info main_info;
    if (real->get_camera_info(g_logical.physical[0], &main_info) != 0) return -EINVAL;
    camera_metadata_t* m = clone_with_room(main_info.static_camera_characteristics, 8, 512);
    if (!m) return -ENOMEM;

    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(m, ANDROID_REQUEST_AVAILABLE_CAPABILITIES, &e) == 0) {
        uint8_t caps[64];
        size_t n = e.count < 63 ? e.count : 63;
        memcpy(caps, e.data.u8, n);
        int present = 0;
        for (size_t i = 0; i < n; i++) present |= caps[i] == ANDROID_REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA;
        if (!present) caps[n++] = ANDROID_REQUEST_AVAILABLE_CAPABILITIES_LOGICAL_MULTI_CAMERA;
        update_camera_metadata_entry(m, e.index, caps, n, NULL);
    }
    char ids[64];
    size_t len = 0;
    for (int i = 0; i < g_logical.count; i++)
        len += (size_t)snprintf(ids + len, sizeof(ids) - len, "%d", g_logical.physical[i]) + 1;  // keeps the NULs
    put(m, ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, ids, len);
    uint8_t sync = ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE_APPROXIMATE;
    put(m, ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE, &sync, 1);
    float range[2] = {1e9f, 0};
    for (int i = 0; i < g_logical.count; i++) {
        range[0] = fminf(range[0], g[i].mag * g[i].zmin);
        range[1] = fmaxf(range[1], g[i].mag * g[i].zmax);
    }
    put(m, ANDROID_CONTROL_ZOOM_RATIO_RANGE, range, 2);
    int32_t ckeys[] = {ANDROID_LOGICAL_MULTI_CAMERA_PHYSICAL_IDS, ANDROID_LOGICAL_MULTI_CAMERA_SENSOR_SYNC_TYPE,
                       ANDROID_CONTROL_ZOOM_RATIO_RANGE};
    add_keys(m, ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, ckeys, 3);
    int32_t rkeys[] = {ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, ANDROID_CONTROL_ZOOM_RATIO};
    add_keys(m, ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, rkeys, 2);
    int32_t qkeys[] = {ANDROID_CONTROL_ZOOM_RATIO};
    add_keys(m, ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, qkeys, 1);

    *info = main_info;
    info->static_camera_characteristics = m;
    *out = m;
    for (int i = 0; i < g_logical.count; i++)
        ALOGI("logical %d: lens %d magnification %.3f zoom %.2f-%.2f", g_logical.id, g_logical.physical[i],
              g[i].mag, g[i].zmin, g[i].zmax);
    ALOGI("logical %d: zoom ratio range %.3f-%.2f", g_logical.id, range[0], range[1]);
    return 0;
}

/* --- Physical device plumbing. --- */

static struct phys* phys_of(const camera3_callback_ops_t* ops) {
    return (struct phys*)((char*)ops - offsetof(struct phys, ops));
}

static struct inflight* find_inflight(struct phys* p, uint32_t frame) {
    struct inflight* r = &p->ring[frame % RING];
    return r->used && r->phys_frame == frame ? r : NULL;
}

/* Called with the lock held. */
static void finish_if_done(struct phys* p, struct inflight* f) {
    if (f->used && f->buffers_left <= 0 && f->meta_done) {
        f->used = 0;
        p->inflight--;
        pthread_cond_broadcast(&p->owner->cond);
    }
}

static camera3_stream_t* framework_stream(struct logical_dev* d, struct phys* p, camera3_stream_t* s) {
    for (int i = 0; i < d->nstreams; i++)
        if (s == &p->shadow[i]) return d->streams[i];
    return s;
}

static void phys_result(const camera3_callback_ops_t* ops, const camera3_capture_result_t* r) {
    struct phys* p = phys_of(ops);
    struct logical_dev* d = p->owner;
    camera3_capture_result_t out = *r;
    camera3_stream_buffer_t bufs[MAX_BUFS];
    camera3_stream_buffer_t input;
    camera_metadata_t* meta = NULL;

    pthread_mutex_lock(&d->lock);
    struct inflight* f = find_inflight(p, r->frame_number);
    if (!f) {
        pthread_mutex_unlock(&d->lock);
        ALOGE("lens %d: result for unknown frame %u", p->id, r->frame_number);
        return;
    }
    out.frame_number = f->logical_frame;
    uint32_t nb = r->num_output_buffers < MAX_BUFS ? r->num_output_buffers : MAX_BUFS;
    for (uint32_t i = 0; i < nb; i++) {
        bufs[i] = r->output_buffers[i];
        bufs[i].stream = framework_stream(d, p, bufs[i].stream);
    }
    out.output_buffers = nb ? bufs : NULL;
    out.num_output_buffers = nb;
    if (r->input_buffer) {
        input = *r->input_buffer;
        input.stream = framework_stream(d, p, input.stream);
        out.input_buffer = &input;
    }
    f->buffers_left -= (int)nb + (r->input_buffer ? 1 : 0);
    if (r->result) {
        meta = clone_with_room(r->result, 2, 64);
        if (meta) {
            float z = meta_f(r->result, ANDROID_CONTROL_ZOOM_RATIO, 0, 1.0f) * p->geo.mag;
            put(meta, ANDROID_CONTROL_ZOOM_RATIO, &z, 1);
            put(meta, ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, p->name, strlen(p->name) + 1);
            out.result = meta;
        }
        if (r->partial_result >= d->partial_count) f->meta_done = 1;
    }
    out.num_physcam_metadata = 0;
    out.physcam_ids = NULL;
    out.physcam_metadata = NULL;
    finish_if_done(p, f);
    pthread_mutex_unlock(&d->lock);

    d->cb->process_capture_result(d->cb, &out);
    if (meta) free_camera_metadata(meta);
}

static void phys_notify(const camera3_callback_ops_t* ops, const camera3_notify_msg_t* m) {
    struct phys* p = phys_of(ops);
    struct logical_dev* d = p->owner;
    camera3_notify_msg_t out = *m;
    pthread_mutex_lock(&d->lock);
    if (m->type == CAMERA3_MSG_SHUTTER) {
        struct inflight* f = find_inflight(p, m->message.shutter.frame_number);
        if (f) out.message.shutter.frame_number = f->logical_frame;
    } else if (m->type == CAMERA3_MSG_ERROR && m->message.error.error_code != CAMERA3_MSG_ERROR_DEVICE) {
        struct inflight* f = find_inflight(p, m->message.error.frame_number);
        if (f) {
            out.message.error.frame_number = f->logical_frame;
            if (m->message.error.error_code == CAMERA3_MSG_ERROR_REQUEST ||
                m->message.error.error_code == CAMERA3_MSG_ERROR_RESULT)
                f->meta_done = 1;
            finish_if_done(p, f);
        }
        if (m->message.error.error_stream)
            out.message.error.error_stream = framework_stream(d, p, m->message.error.error_stream);
    }
    pthread_mutex_unlock(&d->lock);
    d->cb->notify(d->cb, &out);
}

static camera3_buffer_request_status_t phys_request_buffers(const camera3_callback_ops_t* o, uint32_t n,
                                                            const camera3_buffer_request_t* req, uint32_t* out_n,
                                                            camera3_stream_buffer_ret_t* ret) {
    (void)o; (void)n; (void)req; (void)ret;
    *out_n = 0;
    return CAMERA3_BUF_REQ_FAILED_UNKNOWN;  // HAL buffer management is not offered
}

static void phys_return_buffers(const camera3_callback_ops_t* o, uint32_t n, const camera3_stream_buffer_t* const* b) {
    (void)o; (void)n; (void)b;
}

static int phys_open(struct logical_dev* d, struct phys* p) {
    if (p->dev) return 0;
    hw_device_t* hw = NULL;
    int r = d->real->common.methods->open(&d->real->common, p->name, &hw);
    if (r || !hw) { ALOGE("lens %d: open %d", p->id, r); return r ? r : -ENODEV; }
    p->dev = (camera3_device_t*)hw;
    if ((r = p->dev->ops->initialize(p->dev, &p->ops)) != 0) {
        ALOGE("lens %d: initialize %d", p->id, r);
        hw->close(hw);
        p->dev = NULL;
        return r;
    }
    return 0;
}

/* Configures the current framework streams on a lens through its shadow streams. */
static int phys_configure(struct logical_dev* d, struct phys* p) {
    if (p->configured_gen == d->config_gen) return 0;
    camera3_stream_t* list[MAX_STREAMS];
    for (int i = 0; i < d->nstreams; i++) {
        camera3_stream_t* s = d->streams[i];
        camera3_stream_t* c = &p->shadow[i];
        memset(c, 0, sizeof(*c));
        c->stream_type = s->stream_type;
        c->width = s->width;
        c->height = s->height;
        c->format = s->format;
        c->usage = s->usage;
        c->data_space = s->data_space;
        c->rotation = s->rotation;
        c->physical_camera_id = "";
        list[i] = c;
    }
    camera3_stream_configuration_t cfg = {.num_streams = (uint32_t)d->nstreams, .streams = list,
                                          .operation_mode = d->op_mode, .session_parameters = d->session_params};
    int r = p->dev->ops->configure_streams(p->dev, &cfg);
    if (r) { ALOGE("lens %d: configure_streams %d", p->id, r); return r; }
    p->configured_gen = d->config_gen;
    p->need_full_settings = 1;
    return 0;
}

/* --- Logical device ops. --- */

static struct logical_dev* L(const camera3_device_t* dev) { return (struct logical_dev*)dev; }

static int l_initialize(const camera3_device_t* dev, const camera3_callback_ops_t* cb) {
    L(dev)->cb = cb;
    return 0;
}

static int l_configure(const camera3_device_t* dev, camera3_stream_configuration_t* cfg) {
    struct logical_dev* d = L(dev);
    if (!cfg || cfg->num_streams == 0 || cfg->num_streams > MAX_STREAMS) return -EINVAL;
    pthread_mutex_lock(&d->lock);
    d->nstreams = (int)cfg->num_streams;
    for (int i = 0; i < d->nstreams; i++) d->streams[i] = cfg->streams[i];
    d->op_mode = cfg->operation_mode;
    if (d->session_params) free_camera_metadata(d->session_params);
    d->session_params = cfg->session_parameters ? clone_camera_metadata(cfg->session_parameters) : NULL;
    d->config_gen++;
    struct phys* p = &d->p[d->active];
    int r = phys_configure(d, p);
    if (r == 0) {
        for (int i = 0; i < d->nstreams; i++) {
            d->streams[i]->usage |= p->shadow[i].usage;
            d->streams[i]->max_buffers = p->shadow[i].max_buffers;
            d->streams[i]->data_space = p->shadow[i].data_space;
        }
    }
    pthread_mutex_unlock(&d->lock);
    ALOGI("logical: %d streams configured on lens %d: %d", d->nstreams, p->id, r);
    return r;
}

static const camera_metadata_t* l_default_settings(const camera3_device_t* dev, int type) {
    struct logical_dev* d = L(dev);
    struct phys* p = &d->p[d->active];  // the only lens kept open
    return p->dev ? p->dev->ops->construct_default_request_settings(p->dev, type) : NULL;
}

/* Logical zoom of the sticky settings: zoom ratio times the crop region zoom (main coordinates). */
static float logical_zoom(struct logical_dev* d) {
    float z = meta_f(d->sticky, ANDROID_CONTROL_ZOOM_RATIO, 0, 1.0f);
    camera_metadata_ro_entry_t e;
    if (ro_entry(d->sticky, ANDROID_SCALER_CROP_REGION, &e) == 0 && e.count >= 4 && e.data.i32[2] > 0) {
        float crop = (float)d->p[0].geo.active[2] / (float)e.data.i32[2];
        if (crop > 1.01f || crop < 0.99f) z *= crop;  // the app zooms out (0.6x) with a crop wider than the array
    }
    return z;
}

static int pick_lens(struct logical_dev* d, float z) {
    int best = -1;
    for (int i = 0; i < d->n; i++) {
        float need = d->p[i].geo.mag * (i == d->active ? 0.97f : 1.0f);  // hysteresis
        if (z >= need && (best < 0 || d->p[i].geo.mag > d->p[best].geo.mag)) best = i;
    }
    if (best < 0) {  // below every lens: the widest one
        best = 0;
        for (int i = 1; i < d->n; i++)
            if (d->p[i].geo.mag < d->p[best].geo.mag) best = i;
    }
    return best;
}

static int wait_drained(struct logical_dev* d, struct phys* p) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += 2;
    while (p->inflight > 0)
        if (pthread_cond_timedwait(&d->cond, &d->lock, &t) == ETIMEDOUT) return -ETIMEDOUT;
    return 0;
}

static int l_process(const camera3_device_t* dev, camera3_capture_request_t* req) {
    struct logical_dev* d = L(dev);
    if (!req || req->num_output_buffers > MAX_BUFS) return -EINVAL;
    pthread_mutex_lock(&d->lock);
    if (req->settings) {
        if (d->sticky) free_camera_metadata(d->sticky);
        d->sticky = clone_with_room(req->settings, 2, 64);
    }
    if (!d->sticky) { pthread_mutex_unlock(&d->lock); return -EINVAL; }
    float z = logical_zoom(d);
    if (fabsf(z - d->zoom) > 0.05f) ALOGI("logical: zoom %.2f -> %.2f", d->zoom, z);
    d->zoom = z;
    int target = pick_lens(d, d->zoom);
    if (target != d->active) {
        struct phys* old = &d->p[d->active];
        // The Samsung HAL keeps its last frames until new requests arrive, so waiting alone stalls:
        // flush returns the in-flight requests (dropped) synchronously and keeps the frame order.
        if (old->inflight > 0 && old->dev->ops->flush) {
            pthread_mutex_unlock(&d->lock);
            int fr = old->dev->ops->flush(old->dev);
            pthread_mutex_lock(&d->lock);
            if (fr) ALOGW("lens %d: flush %d", old->id, fr);
        }
        if (wait_drained(d, old) != 0) ALOGW("lens %d: %d requests still in flight", old->id, old->inflight);
        // Two configured lenses do not fit in the camera ION memory with full-size JPEG streams (the
        // tele failed FLITE buffer allocations while the main one stayed configured): close the old
        // lens; it streamed, so the Samsung close path is safe. It is reopened on the next switch.
        if (old->inflight == 0 && old->streamed) {
            old->dev->common.close(&old->dev->common);
            old->dev = NULL;
            old->configured_gen = -1;
            old->streamed = 0;
        }
        struct phys* nx = &d->p[target];
        int r = phys_open(d, nx);
        if (r == 0) r = phys_configure(d, nx);
        if (r == 0) {
            nx->need_full_settings = 1;
            ALOGI("logical: zoom %.2f, lens %d -> %d", d->zoom, old->id, nx->id);
            d->active = target;
        } else {
            ALOGE("logical: cannot switch to lens %d (%d); staying on %d", nx->id, r, old->id);
        }
    }
    struct phys* p = &d->p[d->active];

    camera_metadata_t* settings = NULL;
    if (req->settings || p->need_full_settings) {
        settings = clone_with_room(d->sticky, 2, 64);
        if (settings) {
            float z = d->zoom / p->geo.mag;
            if (z < p->geo.zmin) z = p->geo.zmin;
            if (z > p->geo.zmax) z = p->geo.zmax;
            put(settings, ANDROID_CONTROL_ZOOM_RATIO, &z, 1);
            camera_metadata_entry_t e;
            if (find_camera_metadata_entry(settings, ANDROID_SCALER_CROP_REGION, &e) == 0)
                update_camera_metadata_entry(settings, e.index, p->geo.active, 4, NULL);
        }
        p->need_full_settings = 0;
    }
    camera3_stream_buffer_t bufs[MAX_BUFS];
    camera3_stream_buffer_t input;
    camera3_capture_request_t out = *req;
    for (uint32_t i = 0; i < req->num_output_buffers; i++) {
        bufs[i] = req->output_buffers[i];
        for (int k = 0; k < d->nstreams; k++)
            if (bufs[i].stream == d->streams[k]) bufs[i].stream = &p->shadow[k];
    }
    out.output_buffers = bufs;
    if (req->input_buffer) {
        input = *req->input_buffer;
        for (int k = 0; k < d->nstreams; k++)
            if (input.stream == d->streams[k]) input.stream = &p->shadow[k];
        out.input_buffer = &input;
    }
    out.settings = settings;
    out.num_physcam_settings = 0;
    out.physcam_id = NULL;
    out.physcam_settings = NULL;
    uint32_t pf = p->next_frame++;
    out.frame_number = pf;
    struct inflight* f = &p->ring[pf % RING];
    if (f->used) ALOGW("lens %d: in-flight ring overflow at frame %u", p->id, pf);
    *f = (struct inflight){.used = 1, .phys_frame = pf, .logical_frame = req->frame_number,
                           .buffers_left = (int)req->num_output_buffers + (req->input_buffer ? 1 : 0)};
    p->inflight++;
    p->streamed = 1;
    pthread_mutex_unlock(&d->lock);

    int r = p->dev->ops->process_capture_request(p->dev, &out);
    if (settings) free_camera_metadata(settings);
    if (r) {
        pthread_mutex_lock(&d->lock);
        if (f->used && f->phys_frame == pf) { f->used = 0; p->inflight--; }
        pthread_mutex_unlock(&d->lock);
    }
    return r;
}

static void l_dump(const camera3_device_t* dev, int fd) {
    struct logical_dev* d = L(dev);
    dprintf(fd, "HyOS990 logical camera %d: active lens %d, zoom %.2f\n", g_logical.id, d->p[d->active].id, d->zoom);
    if (d->p[d->active].dev && d->p[d->active].dev->ops->dump) d->p[d->active].dev->ops->dump(d->p[d->active].dev, fd);
}

static int l_flush(const camera3_device_t* dev) {
    struct logical_dev* d = L(dev);
    int ret = 0;
    for (int i = 0; i < d->n; i++)
        if (d->p[i].dev && d->p[i].streamed && d->p[i].dev->ops->flush) {
            int r = d->p[i].dev->ops->flush(d->p[i].dev);
            if (r) ret = r;
        }
    return ret;
}

static int l_close(hw_device_t* hw) {
    struct logical_dev* d = (struct logical_dev*)hw;
    for (int i = 0; i < d->n; i++)
        if (d->p[i].dev) d->p[i].dev->common.close(&d->p[i].dev->common);
    if (d->sticky) free_camera_metadata(d->sticky);
    if (d->session_params) free_camera_metadata(d->session_params);
    pthread_mutex_destroy(&d->lock);
    pthread_cond_destroy(&d->cond);
    free(d);
    return 0;
}

static camera3_device_ops_t g_ops = {
        .initialize = l_initialize,
        .configure_streams = l_configure,
        .construct_default_request_settings = l_default_settings,
        .process_capture_request = l_process,
        .dump = l_dump,
        .flush = l_flush,
};

int logical_camera_open(camera_module_t* real, const hw_module_t* wrapper, hw_device_t** out) {
    struct lens_geometry g[LOGICAL_MAX_PHYSICAL];
    if (g_logical.count < 2 || all_geometry(real, g) != 0) return -EINVAL;
    struct logical_dev* d = calloc(1, sizeof(*d));
    if (!d) return -ENOMEM;
    d->real = real;
    d->n = g_logical.count;
    pthread_mutex_init(&d->lock, NULL);
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_cond_init(&d->cond, &ca);
    for (int i = 0; i < d->n; i++) {
        struct phys* p = &d->p[i];
        p->owner = d;
        p->index = i;
        p->id = g_logical.physical[i];
        snprintf(p->name, sizeof(p->name), "%d", p->id);
        p->geo = g[i];
        p->configured_gen = -1;
        p->ops.process_capture_result = phys_result;
        p->ops.notify = phys_notify;
        p->ops.request_stream_buffers = phys_request_buffers;
        p->ops.return_stream_buffers = phys_return_buffers;
    }
    struct camera_info mi;
    d->partial_count = real->get_camera_info(g_logical.physical[0], &mi) == 0
            ? (uint32_t)meta_i(mi.static_camera_characteristics, ANDROID_REQUEST_PARTIAL_RESULT_COUNT, 0, 1) : 1;
    int r = phys_open(d, &d->p[0]);
    if (r) { free(d); return r; }
    d->active = 0;
    d->zoom = 1.0f;
    d->dev.common.tag = HARDWARE_DEVICE_TAG;
    d->dev.common.version = d->p[0].dev->common.version;
    d->dev.common.module = (hw_module_t*)wrapper;
    d->dev.common.close = l_close;
    d->dev.ops = &g_ops;
    *out = &d->dev.common;
    ALOGI("logical %d opened (lenses: %d)", g_logical.id, d->n);
    return 0;
}
