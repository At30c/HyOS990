// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: translator between the HyperOS Dolby control and the Samsung DAX3.
//
// MiSound (DolbyAudioEffect, type ec7178ec-..., implementation 9d4921da-...) speaks
// Xiaomi's DAX protocol: GET with the ID (key + 5) and SET with ID 5 and the value
// [key, count, values...]. The Samsung DAX3 (libswdap.so, DAX3_S_3.9.0.0_r2) uses the
// reference numbering: the getParam/setParam switch looks at the low 16 bits of the ID
// (0 profile, 19 enabled, ...), and SET IDs 2 to 5 go to head tracking. Without
// translation, the first GET (0x03000005) comes back invalid and the app closes.
//
// This library is loaded by the effects HAL instead of libswdap.so, opens the original
// and wraps it:
//  - translates the Xiaomi-format GET/SET (enabled and profile) to the Samsung DAX3;
//  - keeps that state for every instance, because AudioFlinger recreates the instance in
//    the HAL on every output change without resending the parameters;
//  - applies the MiSound graphic equalizer (20 bands, in 1/16 dB) after the Dolby
//    processing, because the Samsung DAX3 does not expose the equalizer;
//  - passes everything else (processing, configuration, Samsung parameters) unchanged.
//
// It also offers a neutral effect with the UUID of Xiaomi's misoundfx (5b8e36a5-...),
// used by android.media.audiofx.MiSound. With ro.vendor.audio.soundfx.type=mi (the donor
// value), MiSound requires this effect to open; the real misoundfx depends on the Qualcomm
// PAL. The neutral effect stores the values it receives, answers reads and copies the
// audio without processing.
//
// Credits and references:
//  - Effect library ABI: AOSP hardware/audio_effect.h (Apache-2.0); the structures were
//    redeclared here with only the fields used.
//  - Xiaomi DAX protocol: deduced from MiSound (Xiaomi) and equivalent to the
//    DolbyAudioEffect class used by LineageOS on Xiaomi/OnePlus devices (Apache-2.0); no
//    code copied.
//  - Samsung DAX3 numbering: obtained by disassembling libswdap.so (Dolby Laboratories/Samsung).
//  - Peaking filters: formulas from Robert Bristow-Johnson's "Audio EQ Cookbook".
//  - Frequencies of the 20 bands: dax-default.xml from the Samsung vendor (Dolby).
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <android/log.h>

#define TAG "HyosDap"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

#ifdef __LP64__
#define ORIGINAL "/vendor/lib64/soundfx/libswdap.so"
#else
#define ORIGINAL "/vendor/lib/soundfx/libswdap.so"
#endif

// ---- Stable ABI from hardware/audio_effect.h (only what is needed) --------------------
struct effect_interface_s;
typedef struct effect_interface_s **effect_handle_t;
struct effect_interface_s {
    int32_t (*process)(effect_handle_t self, void *in, void *out);
    int32_t (*command)(effect_handle_t self, uint32_t cmd, uint32_t size, void *data,
                       uint32_t *reply_size, void *reply);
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
    uint32_t time_low; uint16_t time_mid, time_hi; uint16_t clock_seq; uint8_t node[6];
} uuid_t_;
typedef struct {
    uuid_t_ type, uuid;
    uint32_t api_version, flags;
    uint16_t cpu_load, memory_usage;
    char name[64], implementor[64];
} effect_descriptor_t;

enum {
    CMD_INIT = 0, CMD_SET_CONFIG = 1, CMD_RESET = 2, CMD_ENABLE = 3, CMD_DISABLE = 4,
    CMD_SET_PARAM = 5, CMD_GET_PARAM = 8,
};
enum { FORMAT_PCM_16 = 1, FORMAT_PCM_FLOAT = 5, ACCESS_ACCUMULATE = 2 };

// ---- Protocols --------------------------------------------------------------------------
// Samsung DAX3 IDs (getParam/setParam of dolby::EffectContext).
enum { SEC_PROFILE = 0, SEC_ENABLE = 19 };

// Xiaomi protocol keys (MiSound e/a.smali).
#define XM_VALUES 5
#define XM_ENABLE 0x00000000
#define XM_PROFILE_PARAM 0x01000000
#define XM_PROFILE_COUNT 0x03000000
#define XM_PARAM_COUNT 0x04000000
#define XM_PROFILE 0x0A000000
#define XM_MONO 0x0D000000
#define XM_PARAM_GEQ_GAINS 110  // GraphicEqualizerBandGains (e/b.smali)

// MiSound profiles (dax_profile_values: 0, 1, 2, 8) and Samsung dax-default.xml profiles.
#define XM_PROFILES 9
static int xm_to_sec(int p) {
    switch (p) {
        case 1: return 1;  // Movie
        case 2: return 2;  // Music
        case 8: return 3;  // Voice
        default: return 0; // Dynamic
    }
}
static int sec_to_xm(int p) {
    switch (p) {
        case 1: return 1;
        case 2: return 2;
        case 3: return 8;
        default: return 0;
    }
}

// ---- State shared by the instances -----------------------------------------------------
// AudioFlinger recreates the instance in the HAL whenever the output changes (start and end
// of playback, headphones, speaker) and does not resend the parameters; without this,
// Dolby came back disabled ("Original"). Every new instance receives this state, and reads
// answer with it (the Samsung getParam also refuses reads with -ENOSYS until the effect is
// ready). -1 = not set.
static int32_t g_enabled = -1;
static int32_t g_profile_xm = -1;

// Graphic equalizer: 20 Dolby bands (frequencies from dax-default.xml), gain in 1/16 dB.
#define GEQ_BANDS 20
static const float geq_freq[GEQ_BANDS] = {
    47, 141, 234, 328, 469, 656, 844, 1031, 1313, 1688,
    2250, 3000, 3750, 4688, 5813, 7125, 9000, 11250, 13875, 19688,
};
#define GEQ_Q 1.4f
static int32_t g_geq[XM_PROFILES][GEQ_BANDS];
static volatile uint32_t g_geq_version = 1;

// ---- State kept across reboots ------------------------------------------------------------
// The state above lives in the audio HAL process, which starts again at every boot. Without a copy
// on disk, the first GET after a reboot answered the DAX3 default (disabled) and MiSound showed
// Dolby off every time (03/12/2026). It is kept in STATE_FILE (directory created by
// hyos_dolby.rc, SELinux type hyos_dolby_data_file): enabled, profile and the equalizer gains.
#define STATE_DIR "/data/vendor/hyos_dolby"
#define STATE_FILE STATE_DIR "/state"
#define STATE_MAGIC 0x4c4f4448u // "HDOL"
#define STATE_VERSION 1u
struct saved_state {
    uint32_t magic, version;
    int32_t enabled, profile;
    int32_t geq[XM_PROFILES][GEQ_BANDS];
};
static int g_state_loaded;

static int32_t clamp_gain(int32_t g) { return g > 12 * 16 ? 12 * 16 : g < -12 * 16 ? -12 * 16 : g; }

// Reads the saved state once. While the directory does not exist (/data not ready, or the rc did
// not run) it tries again on the next instance; values already set in this process win.
static void state_load(void) {
    if (g_state_loaded) return;
    if (access(STATE_DIR, F_OK)) return;
    g_state_loaded = 1;
    int fd = open(STATE_FILE, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (errno != ENOENT) LOGE("cannot read %s: %s", STATE_FILE, strerror(errno));
        return;
    }
    struct saved_state s;
    ssize_t n = read(fd, &s, sizeof(s));
    close(fd);
    if (n != (ssize_t)sizeof(s) || s.magic != STATE_MAGIC || s.version != STATE_VERSION) {
        LOGE("ignoring invalid %s", STATE_FILE);
        return;
    }
    if (g_enabled < 0) g_enabled = s.enabled ? 1 : 0;
    if (g_profile_xm < 0 && s.profile >= 0 && s.profile < XM_PROFILES) g_profile_xm = s.profile;
    for (int p = 0; p < XM_PROFILES; p++)
        for (int k = 0; k < GEQ_BANDS; k++) g_geq[p][k] = clamp_gain(s.geq[p][k]);
    g_geq_version++;
    LOGI("state restored (enabled %d, profile %d)", g_enabled, g_profile_xm);
}

// Writes the state to a temporary file and renames it over STATE_FILE.
static void state_save(void) {
    struct saved_state s = {STATE_MAGIC, STATE_VERSION, g_enabled, g_profile_xm, {{0}}};
    memcpy(s.geq, g_geq, sizeof(s.geq));
    const char *tmp = STATE_FILE ".tmp";
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) { LOGE("cannot write %s: %s", tmp, strerror(errno)); return; }
    int ok = write(fd, &s, sizeof(s)) == (ssize_t)sizeof(s) && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp, STATE_FILE)) {
        LOGE("cannot save %s: %s", STATE_FILE, strerror(errno));
        unlink(tmp);
    }
}

// ---- Wrapped Dolby instance ------------------------------------------------------------
#define MAX_CH 8
struct biquad { float b0, b1, b2, a1, a2; };
struct wrap {
    const struct effect_interface_s *itf;  // first field: the handle points to it
    struct effect_interface_s itf_storage;
    effect_handle_t inner;
    effect_config_t config;
    int active;
    uint32_t coef_version;
    int coef_profile;
    uint32_t coef_rate;
    int nbands;
    struct biquad bq[GEQ_BANDS];
    float z[MAX_CH][GEQ_BANDS][2];
    int as_proxy;
    int restore_pending;  // saved profile/enabled not applied yet (see lib_create)
};

static audio_effect_library_t *orig;

static int load(void) {
    if (orig) return 0;
    void *h = dlopen(ORIGINAL, RTLD_NOW | RTLD_LOCAL);
    if (!h) { LOGE("dlopen %s: %s", ORIGINAL, dlerror()); return -ENOENT; }
    orig = dlsym(h, "AELI");
    if (!orig) { LOGE("AELI missing in %s", ORIGINAL); return -ENOENT; }
    return 0;
}

// Reads a 4-byte Samsung ID from the original.
static int sec_get(effect_handle_t in, int32_t id, int32_t *val) {
    uint32_t buf[(sizeof(effect_param_t) + 8) / 4 + 1];
    effect_param_t *p = (effect_param_t *)buf;
    p->status = 0; p->psize = 4; p->vsize = 4;
    memcpy(p->data, &id, 4);
    uint32_t rsize = sizeof(effect_param_t) + 8;
    int r = (*in)->command(in, CMD_GET_PARAM, sizeof(effect_param_t) + 4, p, &rsize, p);
    if (r) return r;
    if (p->status) return p->status;
    memcpy(val, p->data + 4, 4);
    return 0;
}

static int sec_set(effect_handle_t in, int32_t id, int32_t val) {
    uint32_t buf[(sizeof(effect_param_t) + 8) / 4];
    effect_param_t *p = (effect_param_t *)buf;
    p->status = 0; p->psize = 4; p->vsize = 4;
    memcpy(p->data, &id, 4);
    memcpy(p->data + 4, &val, 4);
    int32_t status = 0;
    uint32_t rsize = sizeof(status);
    int r = (*in)->command(in, CMD_SET_PARAM, sizeof(buf), p, &rsize, &status);
    return r ? r : status;
}

static int xm_get(struct wrap *w, int32_t key, int32_t *val) {
    int32_t s;
    switch (key) {
        case XM_ENABLE:
            if (g_enabled >= 0) *val = g_enabled;
            else *val = sec_get(w->inner, SEC_ENABLE, &s) ? 0 : (s ? 1 : 0);
            return 0;
        case XM_PROFILE:
            if (g_profile_xm >= 0) *val = g_profile_xm;
            else *val = (sec_get(w->inner, SEC_PROFILE, &s) || s < 0) ? 0 : sec_to_xm(s);
            return 0;
        case XM_PROFILE_COUNT: *val = XM_PROFILES; return 0;
        case XM_PARAM_COUNT: *val = 1; return 0;
        case XM_MONO: *val = 0; return 0;
        default: return -EINVAL;
    }
}

// v = [key, count, values...], n integers.
static int xm_set(struct wrap *w, const int32_t *v, uint32_t n) {
    if (n < 3) return -EINVAL;
    switch (v[0]) {
        case XM_ENABLE:
            g_enabled = v[2] ? 1 : 0;
            state_save();
            return sec_set(w->inner, SEC_ENABLE, g_enabled);
        case XM_PROFILE:
            g_profile_xm = v[2];
            state_save();
            return sec_set(w->inner, SEC_PROFILE, xm_to_sec(v[2]));
        case XM_PROFILE_PARAM: {
            // [key, nvalues + 1, profile, parameter, values...]
            if (n < 5) return -EINVAL;
            int32_t profile = v[2], param = v[3];
            uint32_t nvals = n - 4;
            if (v[1] > 0 && (uint32_t)(v[1] - 1) < nvals) nvals = v[1] - 1;
            if (param != XM_PARAM_GEQ_GAINS || profile < 0 || profile >= XM_PROFILES) return 0;
            for (uint32_t k = 0; k < GEQ_BANDS; k++) g_geq[profile][k] = clamp_gain(k < nvals ? v[4 + k] : 0);
            g_geq_version++;
            state_save();
            return 0;
        }
        default:
            LOGI("Xiaomi key 0x%08x ignored", (unsigned)v[0]);
            return 0;
    }
}

// ---- Equalizer --------------------------------------------------------------------------
static void geq_update(struct wrap *w) {
    int profile = g_profile_xm >= 0 && g_profile_xm < XM_PROFILES ? g_profile_xm : 0;
    uint32_t rate = w->config.out.sampling_rate ? w->config.out.sampling_rate : 48000;
    uint32_t ver = g_geq_version;
    if (ver == w->coef_version && profile == w->coef_profile && rate == w->coef_rate) return;
    w->coef_version = ver; w->coef_profile = profile; w->coef_rate = rate;
    w->nbands = 0;
    for (int k = 0; k < GEQ_BANDS; k++) {
        int32_t g = g_geq[profile][k];
        if (!g || geq_freq[k] >= 0.45f * rate) continue;
        float A = powf(10.0f, g / 16.0f / 40.0f);
        float w0 = 2.0f * (float)M_PI * geq_freq[k] / rate;
        float alpha = sinf(w0) / (2.0f * GEQ_Q), c = cosf(w0);
        float a0 = 1.0f + alpha / A;
        struct biquad *b = &w->bq[w->nbands++];
        b->b0 = (1.0f + alpha * A) / a0;
        b->b1 = -2.0f * c / a0;
        b->b2 = (1.0f - alpha * A) / a0;
        b->a1 = -2.0f * c / a0;
        b->a2 = (1.0f - alpha / A) / a0;
    }
    memset(w->z, 0, sizeof(w->z));
}

static inline float geq_sample(struct wrap *w, int ch, float x) {
    for (int k = 0; k < w->nbands; k++) {
        const struct biquad *b = &w->bq[k];
        float *z = w->z[ch][k];
        float y = b->b0 * x + z[0];
        z[0] = b->b1 * x - b->a1 * y + z[1];
        z[1] = b->b2 * x - b->a2 * y;
        x = y;
    }
    return x;
}

static void geq_process(struct wrap *w, audio_buffer_t *out) {
    if (!out || !out->raw || w->config.out.access_mode == ACCESS_ACCUMULATE) return;
    geq_update(w);
    if (!w->nbands) return;
    int ch = __builtin_popcount(w->config.out.channels);
    if (ch <= 0 || ch > MAX_CH) return;
    size_t n = out->frame_count;
    if (w->config.out.format == FORMAT_PCM_FLOAT) {
        float *s = out->raw;
        for (size_t f = 0; f < n; f++)
            for (int c = 0; c < ch; c++, s++) *s = geq_sample(w, c, *s);
    } else if (w->config.out.format == FORMAT_PCM_16) {
        int16_t *s = out->raw;
        for (size_t f = 0; f < n; f++)
            for (int c = 0; c < ch; c++, s++) {
                float y = geq_sample(w, c, *s / 32768.0f) * 32768.0f;
                *s = y > 32767.0f ? 32767 : y < -32768.0f ? -32768 : (int16_t)y;
            }
    }
}

// ---- Interface of the wrapped instance ------------------------------------------------
static int32_t w_command(effect_handle_t self, uint32_t cmd, uint32_t size, void *data,
                         uint32_t *reply_size, void *reply) {
    struct wrap *w = (struct wrap *)self;
    effect_handle_t in = w->inner;
    effect_param_t *p = data;
    if (cmd == CMD_GET_PARAM && p && size >= sizeof(effect_param_t) + 4 && p->psize == 4) {
        int32_t id; memcpy(&id, p->data, 4);
        // GET 5 does not exist in the Samsung DAX3; with key 0 (enabled), the ID is 5 itself.
        if ((id & 0xffff) == XM_VALUES) {
            effect_param_t *rp = reply;
            uint32_t need = sizeof(effect_param_t) + 8;
            if (!rp || !reply_size || *reply_size < need) return -EINVAL;
            int32_t val = 0;
            int r = xm_get(w, id - XM_VALUES, &val);
            rp->status = r; rp->psize = 4; rp->vsize = r ? 0 : 4;
            memcpy(rp->data, &id, 4);
            if (!r) memcpy(rp->data + 4, &val, 4);
            *reply_size = r ? sizeof(effect_param_t) + 4 : need;
            return 0;
        }
    }
    if (cmd == CMD_SET_PARAM && p && size >= sizeof(effect_param_t) + 4 && p->psize == 4) {
        int32_t id; memcpy(&id, p->data, 4);
        if (id == XM_VALUES) {
            if (!reply || !reply_size || *reply_size < sizeof(int32_t)) return -EINVAL;
            uint32_t n = p->vsize / 4;
            if (size < sizeof(effect_param_t) + 4 + n * 4) return -EINVAL;
            int32_t v[64] = {0};
            if (n > 64) n = 64;
            memcpy(v, p->data + 4, n * 4);
            *(int32_t *)reply = xm_set(w, v, n);
            *reply_size = sizeof(int32_t);
            return 0;
        }
    }
    if (cmd == CMD_SET_CONFIG && data && size >= sizeof(effect_config_t)) {
        memcpy(&w->config, data, sizeof(effect_config_t));
        w->coef_version = 0;
    } else if (cmd == CMD_ENABLE) {
        w->active = 1;
    } else if (cmd == CMD_DISABLE) {
        w->active = 0;
    } else if (cmd == CMD_RESET) {
        memset(w->z, 0, sizeof(w->z));
    }
    int32_t r = (*in)->command(in, cmd, size, data, reply_size, reply);
    if (r == 0 && w->restore_pending && (cmd == CMD_SET_CONFIG || cmd == CMD_ENABLE)) {
        w->restore_pending = 0;
        if (g_profile_xm >= 0) sec_set(in, SEC_PROFILE, xm_to_sec(g_profile_xm));
        if (g_enabled >= 0) sec_set(in, SEC_ENABLE, g_enabled);
        LOGI("saved state applied after command %u (enabled %d, profile %d)", cmd, g_enabled, g_profile_xm);
    }
    return r;
}

static int32_t w_process(effect_handle_t self, void *i, void *o) {
    struct wrap *w = (struct wrap *)self;
    int32_t r = (*w->inner)->process(w->inner, i, o);
    if (r == 0 && w->active && g_enabled == 1) geq_process(w, o);
    return r;
}
static int32_t w_process_reverse(effect_handle_t self, void *i, void *o) {
    effect_handle_t in = ((struct wrap *)self)->inner;
    return (*in)->process_reverse(in, i, o);
}
static void rename_desc(void *d);
static int32_t w_get_descriptor(effect_handle_t self, void *d) {
    struct wrap *w = (struct wrap *)self;
    int32_t r = (*w->inner)->get_descriptor(w->inner, d);
    if (!r && w->as_proxy) rename_desc(d);
    return r;
}

// ---- Neutral misoundfx effect ---------------------------------------------------------
#define MISOUND_UUID_INIT {0x5b8e36a5, 0x144a, 0x4c38, 0xb1d7, {0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b}}
// Own type (MiSound asks by the implementation UUID, with a null type).
#define MISOUND_TYPE_INIT {0x1d9a8f0e, 0x6c1b, 0x4b7e, 0x9a51, {0x48, 0x79, 0x4f, 0x53, 0x39, 0x30}}
static const uuid_t_ MISOUND_UUID = MISOUND_UUID_INIT;
static const effect_descriptor_t misound_desc = {
    .type = MISOUND_TYPE_INIT, .uuid = MISOUND_UUID_INIT,
    .api_version = 0x00020000,  // EFFECT_CONTROL_API_VERSION
    .flags = 0,                 // EFFECT_FLAG_TYPE_INSERT, no volume or device control
    .name = "HyOS990 neutral MiSound", .implementor = "HyOS990",
};

#define NEUTRAL_PARAMS 64
struct neutral {
    const struct effect_interface_s *itf;
    effect_config_t config;
};
// Values shared by the instances, for the same reason as the Dolby state.
static int32_t n_ids[NEUTRAL_PARAMS], n_vals[NEUTRAL_PARAMS];
static int n_count;

static int same_uuid(const void *a, const uuid_t_ *b) { return a && !memcmp(a, b, sizeof(*b)); }

// The Samsung effect proxy (9d4921da-...) diverts processing to the offload effect on the
// DSP whenever AudioFlinger sends EFFECT_CMD_OFFLOAD with 1, which HyperOS does even on
// mixer outputs. Then the software DAX3 processes nothing, and the DSP effect receives the
// Xiaomi commands untranslated. That is why audio_effects_sec.xml maps the proxy UUID
// straight to this library, which creates the software DAX3 (6ab06da4-...) and presents
// itself with the proxy UUID, which is what MiSound asks for.
static const uuid_t_ PROXY_UUID = {0x9d4921da, 0x8225, 0x4f29, 0xaefa, {0x39, 0x53, 0x7a, 0x04, 0xbc, 0xaa}};
static const uuid_t_ SW_UUID = {0x6ab06da4, 0xc516, 0x4611, 0x8166, {0x45, 0x27, 0x99, 0x21, 0x85, 0x39}};
static void rename_desc(void *d) { memcpy(&((effect_descriptor_t *)d)->uuid, &PROXY_UUID, sizeof(PROXY_UUID)); }

static int32_t n_process(effect_handle_t self, void *i, void *o) {
    struct neutral *e = (struct neutral *)self;
    audio_buffer_t *in = i, *out = o;
    if (!in || !out || !in->raw || !out->raw) return -EINVAL;
    if (in->raw == out->raw || e->config.out.access_mode == ACCESS_ACCUMULATE) return 0;
    size_t sample_size = e->config.in.format == FORMAT_PCM_16 ? 2 : 4;
    size_t channels = __builtin_popcount(e->config.in.channels);
    if (!channels) channels = 2;
    size_t frames = in->frame_count < out->frame_count ? in->frame_count : out->frame_count;
    memmove(out->raw, in->raw, frames * channels * sample_size);
    return 0;
}

static int32_t n_command(effect_handle_t self, uint32_t cmd, uint32_t size, void *data,
                         uint32_t *reply_size, void *reply) {
    struct neutral *e = (struct neutral *)self;
    if (cmd == CMD_GET_PARAM) {
        effect_param_t *p = data, *rp = reply;
        if (!p || size < sizeof(effect_param_t) + 4 || !rp || !reply_size) return -EINVAL;
        uint32_t ppad = (p->psize + 3) & ~3u;
        uint32_t need = sizeof(effect_param_t) + ppad + p->vsize;
        if (*reply_size < need) return -EINVAL;
        int32_t id; memcpy(&id, p->data, 4);
        memmove(rp, p, sizeof(effect_param_t) + p->psize);
        rp->status = 0;
        memset(rp->data + ppad, 0, p->vsize);
        for (int k = 0; k < n_count; k++)
            if (n_ids[k] == id && p->vsize >= 4) memcpy(rp->data + ppad, &n_vals[k], 4);
        *reply_size = need;
        return 0;
    }
    if (cmd == CMD_SET_PARAM) {
        effect_param_t *p = data;
        if (p && size >= sizeof(effect_param_t) + 8 && p->psize >= 4 && p->vsize >= 4) {
            int32_t id, v; uint32_t ppad = (p->psize + 3) & ~3u;
            memcpy(&id, p->data, 4); memcpy(&v, p->data + ppad, 4);
            int k = 0;
            while (k < n_count && n_ids[k] != id) k++;
            if (k < NEUTRAL_PARAMS) { n_ids[k] = id; n_vals[k] = v; if (k == n_count) n_count++; }
        }
    } else if (cmd == CMD_SET_CONFIG && data && size >= sizeof(effect_config_t)) {
        memcpy(&e->config, data, sizeof(effect_config_t));
    }
    if (reply && reply_size && *reply_size >= sizeof(int32_t)) {
        *(int32_t *)reply = 0;
        *reply_size = sizeof(int32_t);
    }
    return 0;
}

static int32_t n_get_descriptor(effect_handle_t self, void *d) {
    (void)self;
    memcpy(d, &misound_desc, sizeof(misound_desc));
    return 0;
}

static const struct effect_interface_s neutral_itf = {
    .process = n_process, .command = n_command, .get_descriptor = n_get_descriptor,
};

// ---- Library ----------------------------------------------------------------------------
static int32_t lib_create(const void *uuid, int32_t session, int32_t io, effect_handle_t *handle) {
    if (same_uuid(uuid, &MISOUND_UUID)) {
        struct neutral *e = calloc(1, sizeof(*e));
        if (!e) return -ENOMEM;
        e->itf = &neutral_itf;
        *handle = (effect_handle_t)e;
        LOGI("neutral MiSound created (session %d, io %d)", session, io);
        return 0;
    }
    int r = load();
    if (r) return r;
    state_load();
    effect_handle_t in = NULL;
    int as_proxy = same_uuid(uuid, &PROXY_UUID);
    r = orig->create_effect(as_proxy ? (const void *)&SW_UUID : uuid, session, io, &in);
    if (r || !in) return r ? r : -ENOMEM;
    struct wrap *w = calloc(1, sizeof(*w));
    if (!w) { orig->release_effect(in); return -ENOMEM; }
    w->inner = in;
    w->as_proxy = as_proxy;
    w->coef_profile = -1;
    w->itf_storage.process = w_process;
    w->itf_storage.command = w_command;
    w->itf_storage.get_descriptor = w_get_descriptor;
    w->itf_storage.process_reverse = (*in)->process_reverse ? w_process_reverse : NULL;
    w->itf = &w->itf_storage;
    *handle = (effect_handle_t)w;
    // The saved profile and enabled state are applied once the effect is configured (w_command):
    // set here, right after create_effect, the Samsung DAP could still have no processing instance
    // and setProfile crashed audio.service in dap_cpdp_ieq_amount_set (null mutex, 16/12/2026),
    // over and over (every new effect), so videos could not open an audio track.
    w->restore_pending = g_profile_xm >= 0 || g_enabled >= 0;
    LOGI("effect created (session %d, io %d, enabled %d, profile %d)", session, io, g_enabled, g_profile_xm);
    return 0;
}

static int32_t lib_release(effect_handle_t handle) {
    if (!handle) return -EINVAL;
    if (*handle == &neutral_itf) { free(handle); return 0; }
    struct wrap *w = (struct wrap *)handle;
    int r = orig->release_effect(w->inner);
    free(w);
    return r;
}

static int32_t lib_get_descriptor(const void *uuid, void *d) {
    if (same_uuid(uuid, &MISOUND_UUID)) { memcpy(d, &misound_desc, sizeof(misound_desc)); return 0; }
    int r = load();
    if (r) return r;
    if (same_uuid(uuid, &PROXY_UUID)) {
        r = orig->get_descriptor(&SW_UUID, d);
        if (!r) rename_desc(d);
        return r;
    }
    return orig->get_descriptor(uuid, d);
}

__attribute__((visibility("default")))
audio_effect_library_t AELI = {
    .tag = ((uint32_t)'A' << 24) | ((uint32_t)'E' << 16) | ((uint32_t)'L' << 8) | 'T',  // AUDIO_EFFECT_LIBRARY_TAG
    .version = 0x00030000,  // EFFECT_LIBRARY_API_VERSION 3.0, same as libswdap.so
    .name = "HyOS990 Dolby DAX3 (HyperOS control)",
    .implementor = "HyOS990",
    .create_effect = lib_create,
    .release_effect = lib_release,
    .get_descriptor = lib_get_descriptor,
};
