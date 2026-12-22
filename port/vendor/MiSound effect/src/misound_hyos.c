// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990 MiSound effect: our own implementation of Xiaomi's misoundfx effect (implementation UUID
// 5b8e36a5-144a-4c38-b1d7-0002a5d5c51b), the effect behind android.media.audiofx.MiSound
// (miui-framework.jar) that the MiSound app and the HyperOS AudioEffectCenter drive. Xiaomi's
// engines need the Qualcomm DSP (nezha) or an AArch64-only library (mist); this one is plain C for
// both ABIs of the Exynos audio HALs.
//
// Protocol (docs/misound.md): setParameter(int id, int value) for the switches; the equalizer is
// setLevel(band, float) = parameter [2, band] with the value as ASCII text
// (String.valueOf(float).getBytes()), and getLevel reads 10 bytes and parses them as text. The
// MiSound app (MiSoundUtils, picked with ro.vendor.audio.soundfx.type=mi) sends its 10-band graphic
// equalizer this way, -6..+6 dB per band. getEnabled reads parameter 25.
//
// Every parameter is kept (GET returns what SET stored) and shared by the instances, because
// AudioFlinger recreates the HAL instance on output changes without sending the parameters again.
// The parameters except "enabled" are saved in /data/vendor/hyos_dolby/misound (directory, rc and
// SELinux type of vendor/HyperOS Dolby control), so the equalizer survives a reboot.
//
// DSP: misound_dsp.c (equalizer, pre-gain, limiter). The effect fades in on enable and fades out on
// disable, then answers -ENODATA so AudioFlinger stops calling it.
//
// Credits: effect library ABI from AOSP hardware/audio_effect.h (Apache-2.0), with the structures
// redeclared here with the fields used; parameter ids from android.media.audiofx.MiSound (Xiaomi),
// read from the class, no code copied.
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "misound_dsp.h"

#ifdef HYOS_HOST_TEST
#define LOGI(...) (fprintf(stderr, "I HyosMiSound: " __VA_ARGS__), fputc('\n', stderr))
#define LOGD(...) ((void)0)
#define LOGE(...) (fprintf(stderr, "E HyosMiSound: " __VA_ARGS__), fputc('\n', stderr))
#else
#include <android/log.h>
#define TAG "HyosMiSound"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)
#endif

#ifndef MISOUND_STATE_DIR
#define MISOUND_STATE_DIR "/data/vendor/hyos_dolby"
#endif
#define STATE_FILE MISOUND_STATE_DIR "/misound"

// ---- Stable ABI from hardware/audio_effect.h (only what is needed) ----------------------------
struct effect_interface_s;
typedef struct effect_interface_s **effect_handle_t;
struct effect_interface_s {
    int32_t (*process)(effect_handle_t self, void *in, void *out);
    int32_t (*command)(effect_handle_t self, uint32_t cmd, uint32_t size, void *data, uint32_t *reply_size,
                       void *reply);
    int32_t (*get_descriptor)(effect_handle_t self, void *descriptor);
    int32_t (*process_reverse)(effect_handle_t self, void *in, void *out);
};
typedef struct {
    uint32_t tag;
    uint32_t version;
    const char *name;
    const char *implementor;
    int32_t (*create_effect)(const void *uuid, int32_t session, int32_t io, effect_handle_t *handle);
    int32_t (*release_effect)(effect_handle_t handle);
    int32_t (*get_descriptor)(const void *uuid, void *descriptor);
} audio_effect_library_t;
typedef struct {
    int32_t status;
    uint32_t psize;
    uint32_t vsize;
    char data[];
} effect_param_t;
typedef struct { size_t frame_count; void *raw; } audio_buffer_t;
typedef struct { void *get_buffer; void *release_buffer; void *cookie; } buffer_provider_t;
typedef struct {
    audio_buffer_t buffer;
    uint32_t sampling_rate;
    uint32_t channels;
    buffer_provider_t provider;
    uint8_t format;
    uint8_t access_mode;
    uint16_t mask;
} buffer_config_t;
typedef struct { buffer_config_t in, out; } effect_config_t;
typedef struct {
    uint32_t time_low;
    uint16_t time_mid, time_hi;
    uint16_t clock_seq;
    uint8_t node[6];
} uuid_t_;
typedef struct {
    uuid_t_ type, uuid;
    uint32_t api_version, flags;
    uint16_t cpu_load, memory_usage;
    char name[64], implementor[64];
} effect_descriptor_t;

enum {
    CMD_INIT = 0, CMD_SET_CONFIG = 1, CMD_RESET = 2, CMD_ENABLE = 3, CMD_DISABLE = 4, CMD_SET_PARAM = 5,
    CMD_SET_PARAM_DEFERRED = 6, CMD_SET_PARAM_COMMIT = 7, CMD_GET_PARAM = 8, CMD_SET_DEVICE = 9,
    CMD_SET_VOLUME = 10, CMD_SET_AUDIO_MODE = 11, CMD_SET_INPUT_DEVICE = 13, CMD_GET_CONFIG = 14,
    CMD_SET_AUDIO_SOURCE = 19, CMD_OFFLOAD = 20, CMD_DUMP = 21,
};
enum { FORMAT_PCM_16 = 1, FORMAT_PCM_FLOAT = 5, ACCESS_ACCUMULATE = 2 };
// EFFECT_FLAG_TYPE_INSERT | EFFECT_FLAG_INSERT_LAST | EFFECT_FLAG_DEVICE_IND
#define FX_FLAGS ((0u << 0) | (2u << 2) | (1u << 8))

// ---- MiSound parameters (android.media.audiofx.MiSound constants) -----------------------------
enum {
    P_HEADSET_TYPE = 1, P_EQ_LEVEL = 2, P_EQ_COMP_LEFT = 10, P_EQ_COMP_RIGHT_SAVE = 13, P_SOUNDID_GAIN = 23,
    P_ENABLE = 25,
};
// Parameters whose value travels as the text of a float (setLevel, ears compensation, SoundID).
static int text_float(int32_t id) {
    return id == P_EQ_LEVEL || (id >= P_EQ_COMP_LEFT && id <= P_EQ_COMP_RIGHT_SAVE) || id == P_SOUNDID_GAIN;
}

// ---- Parameter store shared by the instances --------------------------------------------------
#define KV_MAX 96
#define KV_VAL 128
#define NO_SUB INT32_MIN
struct kv {
    int32_t id, sub;  // sub: second int of an 8-byte parameter, NO_SUB for a 4-byte one
    uint32_t len;
    int32_t text;  // value kept as a float, answered as text
    uint8_t val[KV_VAL];
};
static struct kv g_kv[KV_MAX];
static int g_kv_n;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_state_loaded;

// Equalizer gains read by the processing threads: written under g_lock, published with g_eq_ver.
static float g_eq_db[MSD_BANDS];
static volatile uint32_t g_eq_ver = 1;

static struct kv *kv_find(int32_t id, int32_t sub) {
    for (int i = 0; i < g_kv_n; i++)
        if (g_kv[i].id == id && g_kv[i].sub == sub) return &g_kv[i];
    return NULL;
}

static void eq_publish(void) {
    for (int k = 0; k < MSD_BANDS; k++) {
        struct kv *e = kv_find(P_EQ_LEVEL, k);
        float g = 0;
        if (e) memcpy(&g, e->val, sizeof(g));
        g_eq_db[k] = g;
    }
    __atomic_add_fetch(&g_eq_ver, 1, __ATOMIC_RELEASE);
}

// State file: magic, version, count, then the entries as kept in memory.
#define STATE_MAGIC 0x53494d48u  // "HMIS"
#define STATE_VERSION 1u
struct state_head { uint32_t magic, version, count, entry_size; };

// Called with g_lock held (the buffers are static for that reason).
static struct kv g_io[KV_MAX];

static void state_save(void) {
    struct kv *out = g_io;
    uint32_t n = 0;
    for (int i = 0; i < g_kv_n; i++)
        if (g_kv[i].id != P_ENABLE) out[n++] = g_kv[i];
    struct state_head h = {STATE_MAGIC, STATE_VERSION, n, sizeof(struct kv)};
    const char *tmp = STATE_FILE ".tmp";
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) {
        LOGE("cannot write %s: %s", tmp, strerror(errno));
        return;
    }
    size_t body = n * sizeof(struct kv);
    int ok = write(fd, &h, sizeof(h)) == (ssize_t)sizeof(h) && write(fd, out, body) == (ssize_t)body && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp, STATE_FILE)) {
        LOGE("cannot save %s: %s", STATE_FILE, strerror(errno));
        unlink(tmp);
    }
}

// Reads the saved parameters once, when /data is there; values set in this process win.
static void state_load(void) {
    if (g_state_loaded || access(MISOUND_STATE_DIR, F_OK)) return;
    g_state_loaded = 1;
    int fd = open(STATE_FILE, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (errno != ENOENT) LOGE("cannot read %s: %s", STATE_FILE, strerror(errno));
        return;
    }
    struct state_head h;
    struct kv *in = g_io;
    int ok = read(fd, &h, sizeof(h)) == (ssize_t)sizeof(h) && h.magic == STATE_MAGIC && h.version == STATE_VERSION &&
             h.entry_size == sizeof(struct kv) && h.count <= KV_MAX &&
             read(fd, in, h.count * sizeof(struct kv)) == (ssize_t)(h.count * sizeof(struct kv));
    close(fd);
    if (!ok) {
        LOGE("ignoring invalid %s", STATE_FILE);
        return;
    }
    for (uint32_t i = 0; i < h.count; i++) {
        if (in[i].len > KV_VAL || in[i].id == P_ENABLE || kv_find(in[i].id, in[i].sub) || g_kv_n >= KV_MAX) continue;
        g_kv[g_kv_n++] = in[i];
    }
    eq_publish();
    LOGI("%u parameters restored", h.count);
}

// Formats a float as text that fits in size bytes (getLevel reads 10).
static void format_float(float v, char *buf, uint32_t size) {
    char tmp[32];
    memset(buf, 0, size);
    for (int prec = 4; prec >= 0; prec--) {
        int n = snprintf(tmp, sizeof(tmp), "%.*f", prec, (double)v);
        if (n > 0 && (uint32_t)n <= size) {
            memcpy(buf, tmp, n);
            return;
        }
    }
    if (size >= 1) buf[0] = '0';
}

static int param_key(const effect_param_t *p, uint32_t size, int32_t *id, int32_t *sub) {
    if (size < sizeof(effect_param_t) + 4 || (p->psize != 4 && p->psize != 8) || size < sizeof(effect_param_t) + p->psize)
        return -EINVAL;
    memcpy(id, p->data, 4);
    *sub = NO_SUB;
    if (p->psize == 8) memcpy(sub, p->data + 4, 4);
    return 0;
}

static int param_set(const effect_param_t *p, uint32_t size) {
    int32_t id, sub;
    if (param_key(p, size, &id, &sub)) return -EINVAL;
    uint32_t voff = (p->psize + 3) & ~3u;
    if (p->vsize > KV_VAL || size < sizeof(effect_param_t) + voff + p->vsize) return -EINVAL;
    const uint8_t *v = (const uint8_t *)p->data + voff;
    struct kv e = {id, sub, p->vsize, 0, {0}};
    if (text_float(id)) {
        char buf[33];
        uint32_t n = p->vsize < 32 ? p->vsize : 32;
        memcpy(buf, v, n);
        buf[n] = 0;
        char *end;
        float f = strtof(buf, &end);
        if (end == buf || !isfinite(f)) {
            LOGE("parameter %d[%d]: not a number", id, sub);
            return -EINVAL;
        }
        e.text = 1;
        e.len = sizeof(f);
        memcpy(e.val, &f, sizeof(f));
        LOGD("parameter %d[%d] = %.2f", id, sub, (double)f);
    } else {
        memcpy(e.val, v, p->vsize);
        if (p->vsize == 4) {
            int32_t i;
            memcpy(&i, v, 4);
            if (sub == NO_SUB) LOGI("parameter %d = %d", id, i);
            else LOGI("parameter %d[%d] = %d", id, sub, i);
        }
    }
    pthread_mutex_lock(&g_lock);
    struct kv *slot = kv_find(id, sub);
    if (!slot && g_kv_n < KV_MAX) slot = &g_kv[g_kv_n++];
    if (!slot) {
        pthread_mutex_unlock(&g_lock);
        LOGE("parameter table full, %d dropped", id);
        return -ENOMEM;
    }
    *slot = e;
    if (id == P_EQ_LEVEL) eq_publish();
    if (id != P_ENABLE) state_save();
    pthread_mutex_unlock(&g_lock);
    return 0;
}

static int param_get(const effect_param_t *p, uint32_t size, effect_param_t *rp, uint32_t *reply_size) {
    int32_t id, sub;
    if (!rp || !reply_size || param_key(p, size, &id, &sub)) return -EINVAL;
    uint32_t voff = (p->psize + 3) & ~3u;
    uint32_t need = sizeof(effect_param_t) + voff + p->vsize;
    if (*reply_size < need) return -EINVAL;
    memmove(rp, p, sizeof(effect_param_t) + p->psize);
    rp->status = 0;
    uint8_t *v = (uint8_t *)rp->data + voff;
    memset(v, 0, p->vsize);
    pthread_mutex_lock(&g_lock);
    struct kv *e = kv_find(id, sub);
    if (text_float(id)) {
        float f = 0;
        if (e && e->text) memcpy(&f, e->val, sizeof(f));
        format_float(f, (char *)v, p->vsize);
    } else if (e) {
        memcpy(v, e->val, e->len < p->vsize ? e->len : p->vsize);
    }
    pthread_mutex_unlock(&g_lock);
    *reply_size = need;
    return 0;
}

// ---- Effect instance --------------------------------------------------------------------------
#define CHUNK 256
enum { ST_IDLE, ST_ACTIVE, ST_STOPPING };
struct fx {
    const struct effect_interface_s *itf;  // first field: the handle points to it
    effect_config_t config;
    int state;
    int configured;
    uint32_t eq_ver;
    uint32_t device;
    struct msd dsp;
    float scratch_in[CHUNK * MSD_MAX_CH], scratch_out[CHUNK * MSD_MAX_CH];
};

#define MISOUND_UUID_INIT {0x5b8e36a5, 0x144a, 0x4c38, 0xb1d7, {0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b}}
// Own type (MiSound asks by the implementation UUID, with a null type); the same as the neutral
// effect of vendor/HyperOS Dolby control.
#define MISOUND_TYPE_INIT {0x1d9a8f0e, 0x6c1b, 0x4b7e, 0x9a51, {0x48, 0x79, 0x4f, 0x53, 0x39, 0x30}}
static const uuid_t_ MISOUND_UUID = MISOUND_UUID_INIT;
static const effect_descriptor_t fx_desc = {
    .type = MISOUND_TYPE_INIT,
    .uuid = MISOUND_UUID_INIT,
    .api_version = 0x00020000,  // EFFECT_CONTROL_API_VERSION
    .flags = FX_FLAGS,
    .cpu_load = 20,  // 0.1 MIPS units
    .memory_usage = 64,  // KB
    .name = "HyOS990 MiSound",
    .implementor = "HyOS990",
};

static int channels_of(uint32_t mask) { return __builtin_popcount(mask); }

static void eq_sync(struct fx *e) {
    uint32_t ver = __atomic_load_n(&g_eq_ver, __ATOMIC_ACQUIRE);
    if (ver == e->eq_ver) return;
    e->eq_ver = ver;
    float db[MSD_BANDS];
    for (int k = 0; k < MSD_BANDS; k++) db[k] = g_eq_db[k];
    msd_set_target(&e->dsp, db);
}

static int set_config(struct fx *e, const effect_config_t *c) {
    const buffer_config_t *i = &c->in, *o = &c->out;
    int ch = channels_of(i->channels);
    if (i->sampling_rate != o->sampling_rate || i->format != o->format || channels_of(o->channels) != ch ||
        (i->format != FORMAT_PCM_FLOAT && i->format != FORMAT_PCM_16) || ch < 1 || ch > MSD_MAX_CH) {
        LOGE("unsupported config: rate %u/%u, format %u/%u, channels %#x/%#x", i->sampling_rate, o->sampling_rate,
             i->format, o->format, i->channels, o->channels);
        return -EINVAL;
    }
    int r = msd_init(&e->dsp, i->sampling_rate, ch);
    if (r) return r;
    e->config = *c;
    e->configured = 1;
    e->eq_ver = 0;
    eq_sync(e);
    msd_reset(&e->dsp);
    msd_fade(&e->dsp, e->state == ST_ACTIVE);
    e->dsp.mix = e->state == ST_ACTIVE ? 1.0f : 0.0f;
    LOGI("config: %u Hz, %d channels, %s", i->sampling_rate, ch, i->format == FORMAT_PCM_FLOAT ? "float" : "16-bit");
    return 0;
}

static void copy_through(struct fx *e, audio_buffer_t *in, audio_buffer_t *out, size_t frames) {
    if (in->raw == out->raw || e->config.out.access_mode == ACCESS_ACCUMULATE) return;
    size_t bytes = e->config.in.format == FORMAT_PCM_16 ? 2 : 4;
    int ch = channels_of(e->config.in.channels);
    memmove(out->raw, in->raw, frames * (ch ? ch : 2) * bytes);
}

static int32_t fx_process(effect_handle_t self, void *i, void *o) {
    struct fx *e = (struct fx *)self;
    audio_buffer_t *in = i, *out = o;
    if (!in || !out || !in->raw || !out->raw) return -EINVAL;
    size_t frames = in->frame_count < out->frame_count ? in->frame_count : out->frame_count;
    if (!e->configured || e->state == ST_IDLE) {
        if (e->configured) copy_through(e, in, out, frames);
        return -ENODATA;
    }
    eq_sync(e);
    const int ch = e->dsp.ch;
    const int acc = e->config.out.access_mode == ACCESS_ACCUMULATE;
    if (e->config.in.format == FORMAT_PCM_FLOAT && !acc) {
        msd_process(&e->dsp, in->raw, out->raw, frames);
    } else {
        for (size_t f0 = 0; f0 < frames; f0 += CHUNK) {
            size_t n = frames - f0 < CHUNK ? frames - f0 : CHUNK, ns = n * ch;
            if (e->config.in.format == FORMAT_PCM_FLOAT) {
                memcpy(e->scratch_in, (float *)in->raw + f0 * ch, ns * sizeof(float));
            } else {
                const int16_t *s = (const int16_t *)in->raw + f0 * ch;
                for (size_t k = 0; k < ns; k++) e->scratch_in[k] = s[k] * (1.0f / 32768.0f);
            }
            msd_process(&e->dsp, e->scratch_in, e->scratch_out, n);
            if (e->config.out.format == FORMAT_PCM_FLOAT) {
                float *d = (float *)out->raw + f0 * ch;
                for (size_t k = 0; k < ns; k++) d[k] = acc ? d[k] + e->scratch_out[k] : e->scratch_out[k];
            } else {
                int16_t *d = (int16_t *)out->raw + f0 * ch;
                for (size_t k = 0; k < ns; k++) {
                    float y = e->scratch_out[k] * 32768.0f + (acc ? d[k] : 0);
                    d[k] = y > 32767.0f ? 32767 : y < -32768.0f ? -32768 : (int16_t)lrintf(y);
                }
            }
        }
    }
    if (e->state == ST_STOPPING && msd_faded_out(&e->dsp)) {
        e->state = ST_IDLE;
        return -ENODATA;
    }
    return 0;
}

static void reply_status(uint32_t *reply_size, void *reply, int32_t status) {
    if (reply && reply_size && *reply_size >= sizeof(int32_t)) {
        *(int32_t *)reply = status;
        *reply_size = sizeof(int32_t);
    }
}

static int32_t fx_command(effect_handle_t self, uint32_t cmd, uint32_t size, void *data, uint32_t *reply_size,
                          void *reply) {
    struct fx *e = (struct fx *)self;
    switch (cmd) {
        case CMD_INIT:
            if (e->configured) msd_reset(&e->dsp);
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_SET_CONFIG:
            if (!data || size < sizeof(effect_config_t)) return -EINVAL;
            reply_status(reply_size, reply, set_config(e, data));
            return 0;
        case CMD_GET_CONFIG:
            if (!reply || !reply_size || *reply_size < sizeof(effect_config_t)) return -EINVAL;
            memcpy(reply, &e->config, sizeof(effect_config_t));
            *reply_size = sizeof(effect_config_t);
            return 0;
        case CMD_RESET:
            if (e->configured) msd_reset(&e->dsp);
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_ENABLE:
            if (e->state == ST_IDLE && e->configured) {
                eq_sync(e);
                msd_reset(&e->dsp);
                e->dsp.mix = 0;
            }
            e->state = ST_ACTIVE;
            if (e->configured) msd_fade(&e->dsp, 1);
            LOGI("enabled");
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_DISABLE:
            if (e->state == ST_ACTIVE) e->state = e->configured ? ST_STOPPING : ST_IDLE;
            if (e->configured) msd_fade(&e->dsp, 0);
            LOGI("disabled");
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_SET_PARAM:
            if (!data) return -EINVAL;
            reply_status(reply_size, reply, param_set(data, size));
            return 0;
        case CMD_SET_PARAM_DEFERRED:
            if (data) param_set(data, size);
            return 0;
        case CMD_SET_PARAM_COMMIT:
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_GET_PARAM:
            if (!data) return -EINVAL;
            return param_get(data, size, reply, reply_size);
        case CMD_SET_DEVICE:
            if (data && size >= sizeof(uint32_t)) {
                memcpy(&e->device, data, sizeof(uint32_t));
                LOGI("device %#x", e->device);
            }
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_SET_VOLUME:
        case CMD_SET_AUDIO_MODE:
        case CMD_SET_INPUT_DEVICE:
        case CMD_SET_AUDIO_SOURCE:
            reply_status(reply_size, reply, 0);
            return 0;
        case CMD_OFFLOAD: {
            // Not offloadable: refuse an offloaded output, so AudioFlinger keeps calling process.
            uint8_t offloaded = data && size >= 1 ? *(const uint8_t *)data : 0;
            reply_status(reply_size, reply, offloaded ? -ENOSYS : 0);
            return 0;
        }
        case CMD_DUMP:
            return 0;
        default:
            return -EINVAL;
    }
}

static int32_t fx_get_descriptor(effect_handle_t self, void *d) {
    (void)self;
    if (!d) return -EINVAL;
    memcpy(d, &fx_desc, sizeof(fx_desc));
    return 0;
}

static const struct effect_interface_s fx_itf = {
    .process = fx_process,
    .command = fx_command,
    .get_descriptor = fx_get_descriptor,
};

// ---- Library ----------------------------------------------------------------------------------
static int same_uuid(const void *a, const uuid_t_ *b) { return a && !memcmp(a, b, sizeof(*b)); }

static int32_t lib_create(const void *uuid, int32_t session, int32_t io, effect_handle_t *handle) {
    if (!handle || !same_uuid(uuid, &MISOUND_UUID)) return -EINVAL;
    struct fx *e = calloc(1, sizeof(*e));
    if (!e) return -ENOMEM;
    e->itf = &fx_itf;
    e->state = ST_IDLE;
    pthread_mutex_lock(&g_lock);
    state_load();
    pthread_mutex_unlock(&g_lock);
    *handle = (effect_handle_t)e;
    LOGI("created (session %d, io %d)", session, io);
    return 0;
}

static int32_t lib_release(effect_handle_t handle) {
    if (!handle || *handle != &fx_itf) return -EINVAL;
    struct fx *e = (struct fx *)handle;
    msd_free(&e->dsp);
    free(e);
    return 0;
}

static int32_t lib_get_descriptor(const void *uuid, void *d) {
    if (!d || !same_uuid(uuid, &MISOUND_UUID)) return -EINVAL;
    memcpy(d, &fx_desc, sizeof(fx_desc));
    return 0;
}

__attribute__((visibility("default"))) audio_effect_library_t AELI = {
    .tag = ((uint32_t)'A' << 24) | ((uint32_t)'E' << 16) | ((uint32_t)'L' << 8) | 'T',  // AUDIO_EFFECT_LIBRARY_TAG
    .version = 0x00030000,  // EFFECT_LIBRARY_API_VERSION 3.0
    .name = "HyOS990 MiSound",
    .implementor = "HyOS990",
    .create_effect = lib_create,
    .release_effect = lib_release,
    .get_descriptor = lib_get_descriptor,
};
