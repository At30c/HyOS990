// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of the HyOS990 MiSound effect (port/vendor/MiSound effect): drives the effect library
// through its AELI table like the effects HAL does, with the MiSound parameter formats.
// Usage: misound_effect_host write|reload (reload checks the state saved by write).
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// What the effect last wrote to persist.vendor.audio.3dsurround.enable (host build of misound_hyos.c).
extern char misound_host_surround_prop[8];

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
    uint32_t tag, version;
    const char *name, *implementor;
    int32_t (*create_effect)(const void *uuid, int32_t session, int32_t io, effect_handle_t *handle);
    int32_t (*release_effect)(effect_handle_t handle);
    int32_t (*get_descriptor)(const void *uuid, void *descriptor);
} audio_effect_library_t;
typedef struct { int32_t status; uint32_t psize, vsize; char data[]; } effect_param_t;
typedef struct { size_t frame_count; void *raw; } audio_buffer_t;
typedef struct {
    audio_buffer_t buffer;
    uint32_t sampling_rate, channels;
    void *p[3];
    uint8_t format, access_mode;
    uint16_t mask;
} buffer_config_t;
typedef struct { buffer_config_t in, out; } effect_config_t;
typedef struct {
    uint8_t type[16], uuid[16];
    uint32_t api_version, flags;
    uint16_t cpu_load, memory_usage;
    char name[64], implementor[64];
} effect_descriptor_t;

extern audio_effect_library_t AELI;

static const uint8_t UUID[16] = {0xa5, 0x36, 0x8e, 0x5b, 0x4a, 0x14, 0x38, 0x4c,
                                 0xd7, 0xb1, 0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b};
static int failures;
#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (!(cond)) {                                       \
            failures++;                                      \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                    \
            fputc('\n', stderr);                             \
        }                                                    \
    } while (0)

static int32_t cmd(effect_handle_t h, uint32_t c, uint32_t size, void *data, uint32_t rsize, void *reply) {
    return (*h)->command(h, c, size, data, reply ? &rsize : NULL, reply);
}

static int32_t set_param(effect_handle_t h, const int32_t *key, uint32_t klen, const void *v, uint32_t vlen) {
    static uint32_t buf[1100];
    memset(buf, 0, sizeof(buf));
    effect_param_t *p = (effect_param_t *)buf;
    p->psize = klen * 4;
    p->vsize = vlen;
    memcpy(p->data, key, klen * 4);
    memcpy(p->data + ((p->psize + 3) & ~3u), v, vlen);
    int32_t status = 12345;
    int32_t r = cmd(h, 5, sizeof(effect_param_t) + ((p->psize + 3) & ~3u) + vlen, p, sizeof(status), &status);
    return r ? r : status;
}

static int32_t set_int(effect_handle_t h, int32_t id, int32_t v) { return set_param(h, &id, 1, &v, 4); }

// Like MiSound.setLevel: [id, sub] and the float as text.
static int32_t set_text(effect_handle_t h, int32_t id, int32_t sub, const char *text) {
    int32_t key[2] = {id, sub};
    return set_param(h, key, 2, text, (uint32_t)strlen(text));
}

static int32_t get_param(effect_handle_t h, const int32_t *key, uint32_t klen, void *v, uint32_t vlen) {
    static uint32_t buf[64], rbuf[1100];
    memset(buf, 0, sizeof(buf));
    memset(rbuf, 0, sizeof(rbuf));
    effect_param_t *p = (effect_param_t *)buf, *rp = (effect_param_t *)rbuf;
    p->psize = klen * 4;
    p->vsize = vlen;
    memcpy(p->data, key, klen * 4);
    uint32_t voff = (p->psize + 3) & ~3u;
    uint32_t rsize = sizeof(effect_param_t) + voff + vlen;
    int32_t r = (*h)->command(h, 8, sizeof(effect_param_t) + p->psize, p, &rsize, rp);
    if (r) return r;
    if (rp->status) return rp->status;
    memcpy(v, rp->data + voff, rp->vsize < vlen ? rp->vsize : vlen);
    return 0;
}

static int32_t get_int(effect_handle_t h, int32_t id) {
    int32_t v = -999;
    return get_param(h, &id, 1, &v, 4) ? -998 : v;
}

// Like MiSound.getLevel: 10 bytes parsed as text (Java trims the NULs).
static float get_text(effect_handle_t h, int32_t id, int32_t sub, char *raw) {
    int32_t key[2] = {id, sub};
    char v[11] = {0};
    if (get_param(h, key, 2, v, 10)) return NAN;
    if (raw) memcpy(raw, v, 11);
    char *end;
    float f = strtof(v, &end);
    return end == v ? NAN : f;
}

static int32_t configure(effect_handle_t h, uint32_t rate, uint32_t mask, uint8_t format) {
    effect_config_t c;
    memset(&c, 0, sizeof(c));
    c.in.sampling_rate = c.out.sampling_rate = rate;
    c.in.channels = c.out.channels = mask;
    c.in.format = c.out.format = format;
    c.out.access_mode = 0;  // EFFECT_BUFFER_ACCESS_WRITE
    int32_t status = 12345;
    int32_t r = cmd(h, 1, sizeof(c), &c, sizeof(status), &status);
    return r ? r : status;
}

static void set_bands(effect_handle_t h, const float *db) {
    char t[32];
    for (int k = 0; k < 10; k++) {
        snprintf(t, sizeof(t), "%g", db[k]);
        CHECK(set_text(h, 2, k, t) == 0, "set band %d", k);
    }
}

// Plays a stereo sine (float) in 480-frame blocks; returns the output/input RMS ratio in dB over the
// second half and the output peak over the whole run.
static double play_sine(effect_handle_t h, double hz, double amp, double seconds, float *peak_out) {
    const int rate = 48000, block = 480, blocks = (int)(seconds * rate / block);
    static float buf[480 * 2];
    double sin_acc = 0, sout_acc = 0, ph = 0;
    float peak = 0;
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < block; f++, ph += 2 * M_PI * hz / rate) buf[2 * f] = buf[2 * f + 1] = (float)(amp * sin(ph));
        double in2 = 0;
        for (int i = 0; i < 2 * block; i++) in2 += (double)buf[i] * buf[i];
        audio_buffer_t ab = {block, buf};
        (*h)->process(h, &ab, &ab);
        for (int i = 0; i < 2 * block; i++) {
            float a = fabsf(buf[i]);
            if (a > peak) peak = a;
        }
        if (b >= blocks / 2) {
            sin_acc += in2;
            for (int i = 0; i < 2 * block; i++) sout_acc += (double)buf[i] * buf[i];
        }
    }
    if (peak_out) *peak_out = peak;
    return 10 * log10(sout_acc / sin_acc);
}

static double play_sine16(effect_handle_t h, double hz, double amp, double seconds) {
    const int rate = 48000, block = 480, blocks = (int)(seconds * rate / block);
    static int16_t buf[480 * 2];
    double sin_acc = 0, sout_acc = 0, ph = 0;
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < block; f++, ph += 2 * M_PI * hz / rate)
            buf[2 * f] = buf[2 * f + 1] = (int16_t)lrint(amp * 32767 * sin(ph));
        double in2 = 0;
        for (int i = 0; i < 2 * block; i++) in2 += (double)buf[i] * buf[i];
        audio_buffer_t ab = {block, buf};
        (*h)->process(h, &ab, &ab);
        if (b >= blocks / 2) {
            sin_acc += in2;
            for (int i = 0; i < 2 * block; i++) sout_acc += (double)buf[i] * buf[i];
        }
    }
    return 10 * log10(sout_acc / sin_acc);
}

// Plays a float stereo sine with its own amplitude per channel (a negative right amplitude makes a
// side signal) and returns the output/input RMS ratio of each channel in dB over the second half.
static void play_stereo(effect_handle_t h, double hz, double amp_l, double amp_r, double seconds, double gain[2]) {
    const int rate = 48000, block = 480, blocks = (int)(seconds * rate / block);
    static float buf[480 * 2];
    double in2[2] = {0}, out2[2] = {0}, ph = 0;
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < block; f++, ph += 2 * M_PI * hz / rate) {
            buf[2 * f] = (float)(amp_l * sin(ph));
            buf[2 * f + 1] = (float)(amp_r * sin(ph));
        }
        double i2[2] = {0};
        for (int f = 0; f < block; f++)
            for (int c = 0; c < 2; c++) i2[c] += (double)buf[2 * f + c] * buf[2 * f + c];
        audio_buffer_t ab = {block, buf};
        (*h)->process(h, &ab, &ab);
        if (b >= blocks / 2)
            for (int c = 0; c < 2; c++) {
                in2[c] += i2[c];
                for (int f = 0; f < block; f++) out2[c] += (double)buf[2 * f + c] * buf[2 * f + c];
            }
    }
    for (int c = 0; c < 2; c++) gain[c] = 10 * log10(out2[c] / in2[c]);
}

static double play_mono_db(effect_handle_t h, double hz) {
    double g[2];
    play_stereo(h, hz, 0.1, 0.1, 0.6, g);
    return 0.5 * (g[0] + g[1]);
}

static void set_device(effect_handle_t h, uint32_t device) {
    int32_t st = 1;
    CHECK(cmd(h, 9, sizeof(device), &device, 4, &st) == 0 && st == 0, "set device %#x", device);
}

// The MiSound controls beyond the equalizer (phase 3).
static void test_controls(effect_handle_t h) {
    float zero[10] = {0};
    int32_t st;
    double g[2];
    CHECK(configure(h, 48000, 0x3, 5) == 0, "float stereo for the controls");
    set_bands(h, zero);
    CHECK(cmd(h, 3, 0, NULL, 4, &st) == 0, "enable for the controls");
    set_device(h, 0x8);  // wired headphones

    // Scenario vocal: +2.5 dB at 2 kHz, -2 dB at 62.5 Hz (with the neighbouring bands).
    CHECK(set_int(h, 15, 3) == 0, "vocal scenario");
    double v2k = play_mono_db(h, 2000), v62 = play_mono_db(h, 62.5);
    printf("vocal scenario: 2 kHz %+.2f dB, 62.5 Hz %+.2f dB\n", v2k, v62);
    CHECK(v2k - v62 > 4.0 && v2k - v62 < 7.5, "vocal scenario tilt %.2f", v2k - v62);
    CHECK(set_int(h, 15, 0) == 0, "default scenario");
    CHECK(fabs(play_mono_db(h, 1000)) < 0.1, "default scenario is flat");

    // Super effect profile 1 (bass).
    CHECK(set_int(h, 31, 1) == 0, "bass profile");
    double b62 = play_mono_db(h, 62.5), b1k = play_mono_db(h, 1000);
    printf("bass profile: 62.5 Hz %+.2f dB, 1 kHz %+.2f dB\n", b62, b1k);
    CHECK(b62 - b1k > 5.0 && b62 - b1k < 9.0, "bass profile tilt %.2f", b62 - b1k);
    CHECK(set_int(h, 31, 0) == 0, "default profile");

    // SoundID: gain 4 is the 1 kHz band; only while SoundID is on.
    for (int i = 0; i < 9; i++) CHECK(set_text(h, 23, i, i == 4 ? "6" : "0") == 0, "SoundID gain %d", i);
    CHECK(fabs(play_mono_db(h, 1000)) < 0.1, "SoundID off: flat");
    CHECK(set_int(h, 24, 1) == 0, "SoundID on");
    double s1k = play_mono_db(h, 1000), s125 = play_mono_db(h, 125);
    printf("SoundID: 1 kHz %+.2f dB, 125 Hz %+.2f dB\n", s1k, s125);
    CHECK(s1k - s125 > 5.5 && s1k - s125 < 6.5, "SoundID band %.2f", s1k - s125);
    CHECK(set_int(h, 24, 0) == 0, "SoundID off");

    // Ears compensation, as setEarsCompensationAllEQLeft sends it (bands 1..5 with the _SAVE id, 6
    // with the plain id): 12 dB of loss at 4 kHz on the left gives 6 dB more there on headphones.
    const char *left[6] = {"-42", "-42", "-42", "-42", "-30", "-42"};
    for (int b = 1; b <= 6; b++) {
        CHECK(set_text(h, b < 6 ? 12 : 10, b, left[b - 1]) == 0, "left band %d", b);
        CHECK(set_text(h, b < 6 ? 13 : 11, b, "-42") == 0, "right band %d", b);
    }
    play_stereo(h, 4000, 0.1, 0.1, 0.6, g);
    CHECK(fabs(g[0] - g[1]) < 0.1, "compensation off: same on both ears");
    CHECK(set_int(h, 9, 1) == 0, "compensation on");
    play_stereo(h, 4000, 0.1, 0.1, 0.6, g);
    printf("ears compensation, headphones: left %+.2f dB, right %+.2f dB\n", g[0], g[1]);
    CHECK(g[0] - g[1] > 5.5 && g[0] - g[1] < 6.5, "left ear lift %.2f", g[0] - g[1]);
    set_device(h, 0x2);  // speaker: the mean of both ears
    play_stereo(h, 4000, 0.1, 0.1, 0.6, g);
    printf("ears compensation, speaker: left %+.2f dB, right %+.2f dB\n", g[0], g[1]);
    CHECK(fabs(g[0] - g[1]) < 0.2, "speaker uses the mean (%.2f)", g[0] - g[1]);
    set_device(h, 0x8);
    CHECK(set_text(h, 10, 5, "-42") == 0, "newer plain value of band 5");
    play_stereo(h, 4000, 0.1, 0.1, 0.6, g);
    CHECK(fabs(g[0] - g[1]) < 0.2, "the newer of the two ids wins (%.2f)", g[0] - g[1]);
    CHECK(set_int(h, 9, 0) == 0, "compensation off");

    // 3D surround: a side signal gets 20*log10(1.7) = 4.6 dB above 200 Hz, a centred one nothing.
    CHECK(set_int(h, 20, 1) == 0, "3D surround on");
    CHECK(!strcmp(misound_host_surround_prop, "true"), "surround switch published for the app (%s)",
          misound_host_surround_prop);
    play_stereo(h, 1000, 0.1, -0.1, 1.0, g);
    printf("3D surround: side signal %+.2f/%+.2f dB\n", g[0], g[1]);
    CHECK(g[0] > 4.0 && g[0] < 5.0 && fabs(g[0] - g[1]) < 0.1, "widened side %.2f", g[0]);
    play_stereo(h, 1000, 0.1, 0.1, 0.6, g);
    CHECK(fabs(g[0]) < 0.2, "centred signal untouched (%.2f)", g[0]);
    play_stereo(h, 60, 0.1, -0.1, 0.6, g);
    CHECK(g[0] < 1.0, "bass side stays narrow (%.2f)", g[0]);
    CHECK(set_int(h, 29, 1) == 0, "no-spatial flag");
    play_stereo(h, 1000, 0.1, -0.1, 1.0, g);
    CHECK(fabs(g[0]) < 0.2, "no-spatial flag turns the widener off (%.2f)", g[0]);
    CHECK(set_int(h, 29, 0) == 0 && set_int(h, 20, 0) == 0, "surround off");
    CHECK(!strcmp(misound_host_surround_prop, "false"), "surround off published for the app (%s)",
          misound_host_surround_prop);

    // Video scenario: lighter widening (side 2.6 dB more than the centre at 1 kHz).
    CHECK(set_int(h, 15, 2) == 0, "video scenario");
    double side[2], mid[2];
    play_stereo(h, 1000, 0.1, -0.1, 1.0, side);
    play_stereo(h, 1000, 0.1, 0.1, 0.6, mid);
    printf("video scenario: side %+.2f dB, centre %+.2f dB\n", side[0], mid[0]);
    CHECK(side[0] - mid[0] > 2.1 && side[0] - mid[0] < 3.1, "video widening %.2f", side[0] - mid[0]);
    CHECK(set_int(h, 15, 0) == 0, "default scenario again");

    // Ear scan values: 1024 raw floats.
    static float scan[1024], back[1024];
    for (int i = 0; i < 1024; i++) scan[i] = (float)i * 0.25f;
    int32_t id = 27;
    CHECK(set_param(h, &id, 1, scan, sizeof(scan)) == 0, "ear scan values (4096 bytes)");
    CHECK(get_param(h, &id, 1, back, sizeof(back)) == 0 && !memcmp(scan, back, sizeof(scan)), "ear scan read back");

    // Values the reload run expects.
    CHECK(set_text(h, 2, 5, "6.0") == 0 && set_text(h, 23, 2, "3.5") == 0, "values for the reload run");
}

static void test_write(const char *state_dir) {
    effect_descriptor_t d;
    CHECK(AELI.tag == 0x41454c54, "library tag %#x", AELI.tag);
    CHECK(AELI.get_descriptor(UUID, &d) == 0 && !strcmp(d.name, "HyOS990 MiSound"), "descriptor");
    CHECK((d.flags & 3) == 0 && ((d.flags >> 2) & 7) == 2, "insert last flags %#x", d.flags);
    uint8_t other[16] = {1};
    effect_handle_t h = NULL;
    CHECK(AELI.get_descriptor(other, &d) == -EINVAL, "foreign descriptor");
    CHECK(AELI.create_effect(other, 0, 1, &h) == -EINVAL, "foreign create");
    CHECK(AELI.create_effect(UUID, 0, 13, &h) == 0 && h, "create");
    int32_t st = 1;
    CHECK(cmd(h, 0, 0, NULL, 4, &st) == 0 && st == 0, "init");
    CHECK(configure(h, 48000, 0x3, 5) == 0, "float stereo config");
    CHECK(configure(h, 48000, 0x1ff, 5) == -EINVAL, "9 channels refused");
    CHECK(configure(h, 48000, 0x3f, 5) == 0, "6 channels accepted");
    CHECK(configure(h, 48000, 0x3, 3) == -EINVAL, "32-bit integer refused");
    CHECK(configure(h, 48000, 0x3, 5) == 0, "float stereo again");

    // Parameters as MiSound sends them.
    CHECK(set_text(h, 2, 5, "6.0") == 0, "setLevel text");
    CHECK(fabsf(get_text(h, 2, 5, NULL) - 6.0f) < 1e-4f, "getLevel 5");
    char raw[11];
    CHECK(get_text(h, 2, 0, raw) == 0.0f, "unset band reads 0 (%s)", raw);
    CHECK(set_text(h, 2, 1, "-5.25") == 0 && get_text(h, 2, 1, raw) == -5.25f && strlen(raw) <= 10,
          "negative band (%s)", raw);
    CHECK(set_text(h, 2, 1, "1.0E-4") == 0 && fabsf(get_text(h, 2, 1, NULL)) < 1e-3f, "exponent text");
    CHECK(set_text(h, 2, 1, "abc") == -EINVAL, "text that is not a number refused");
    CHECK(set_text(h, 23, 2, "3.5") == 0 && get_text(h, 23, 2, NULL) == 3.5f, "SoundID gain");
    CHECK(set_int(h, 15, 2) == 0 && get_int(h, 15) == 2 && set_int(h, 15, 0) == 0, "scenario");
    CHECK(set_int(h, 1, 6) == 0 && get_int(h, 1) == 6, "headset type");
    CHECK(get_int(h, 20) == 0, "unset int reads 0");
    CHECK(set_int(h, 25, 1) == 0 && get_int(h, 25) == 1, "enable parameter");
    int32_t bad[3] = {2, 1, 0};
    char v[10];
    CHECK(get_param(h, bad, 3, v, 10) == -EINVAL, "12-byte parameter refused");
    int32_t hl = 19;
    static int32_t list[75];
    CHECK(get_param(h, &hl, 1, list, sizeof(list)) == 0, "headset list (300 bytes)");

    // Equalizer: band 5 (1 kHz) at +6 dB, pre-gain -3 dB.
    float zero[10] = {0}, one[10] = {0};
    one[5] = 6;
    set_bands(h, one);
    CHECK(cmd(h, 3, 0, NULL, 4, &st) == 0 && st == 0, "enable");
    float pk;
    double g1k = play_sine(h, 1000, 0.1, 1.0, &pk);
    double g125 = play_sine(h, 125, 0.1, 1.0, &pk);
    printf("1 kHz band +6 dB: %+.2f dB at 1 kHz, %+.2f dB at 125 Hz\n", g1k, g125);
    CHECK(fabs(g1k - 3.0) < 0.3, "1 kHz gain %.2f", g1k);
    CHECK(fabs(g125 + 3.0) < 0.4, "125 Hz gain %.2f", g125);

    // Flat: unity.
    set_bands(h, zero);
    double gflat = play_sine(h, 440, 0.1, 1.0, &pk);
    CHECK(fabs(gflat) < 0.05, "flat gain %.3f", gflat);

    // Limiter: every band +6 dB and a full-scale 100 Hz sine.
    float all[10];
    for (int k = 0; k < 10; k++) all[k] = 6;
    set_bands(h, all);
    double glim = play_sine(h, 100, 0.99, 2.0, &pk);
    printf("limiter: peak %.4f, gain %+.2f dB\n", pk, glim);
    CHECK(pk <= 0.946f, "limiter peak %.4f", pk);
    CHECK(glim > -3.0, "limiter keeps the level (%.2f dB)", glim);

    // Disable during a steady sine: fade out, then -ENODATA and a plain copy.
    static float buf[480 * 2];
    double ph = 0;
    float last = 0, maxstep = 0;
    int frames = 0, r = 0, disabled = 0;
    for (int b = 0; b < 200; b++) {
        if (b == 20) {
            CHECK(cmd(h, 4, 0, NULL, 4, &st) == 0 && st == 0, "disable");
            disabled = 1;
        }
        for (int f = 0; f < 480; f++, ph += 2 * M_PI * 100 / 48000.0) buf[2 * f] = buf[2 * f + 1] = (float)(0.3 * sin(ph));
        audio_buffer_t ab = {480, buf};
        r = (*h)->process(h, &ab, &ab);
        for (int f = 0; f < 480; f++) {
            if (b >= 10 && fabsf(buf[2 * f] - last) > maxstep) maxstep = fabsf(buf[2 * f] - last);
            last = buf[2 * f];
        }
        if (disabled) frames += 480;
        if (r == -ENODATA) break;
    }
    printf("fade out: %d frames, largest step %.4f\n", frames, maxstep);
    CHECK(r == -ENODATA && frames <= 960, "fade out ended after %d frames (r %d)", frames, r);
    CHECK(maxstep < 0.02f, "fade out without a jump (%.4f)", maxstep);
    static float in2[480 * 2], out2[480 * 2];
    for (int i = 0; i < 960; i++) in2[i] = (float)i / 960;
    audio_buffer_t ai = {480, in2}, ao = {480, out2};
    CHECK((*h)->process(h, &ai, &ao) == -ENODATA && !memcmp(in2, out2, sizeof(in2)), "idle copies the input");

    // 16-bit stream.
    CHECK(configure(h, 48000, 0x3, 1) == 0, "16-bit config");
    set_bands(h, one);
    CHECK(cmd(h, 3, 0, NULL, 4, &st) == 0, "enable 16-bit");
    double g16 = play_sine16(h, 1000, 0.1, 1.0);
    printf("16-bit: %+.2f dB at 1 kHz\n", g16);
    CHECK(fabs(g16 - 3.0) < 0.4, "16-bit gain %.2f", g16);
    test_controls(h);
    CHECK(AELI.release_effect(h) == 0, "release");

    char path[512];
    struct stat sb;
    snprintf(path, sizeof(path), "%s/misound", state_dir);
    CHECK(stat(path, &sb) == 0 && sb.st_size > 0, "state saved in %s", path);
}

static void test_reload(void) {
    effect_handle_t h = NULL;
    CHECK(AELI.create_effect(UUID, 0, 13, &h) == 0, "create");
    CHECK(fabsf(get_text(h, 2, 5, NULL) - 6.0f) < 1e-4f, "band 5 restored");
    CHECK(get_text(h, 23, 2, NULL) == 3.5f, "SoundID gain restored");
    CHECK(get_int(h, 1) == 6, "headset type restored");
    static float back[1024];
    int32_t id = 27;
    CHECK(get_param(h, &id, 1, back, sizeof(back)) == 0 && back[1023] == 1023 * 0.25f, "ear scan restored");
    CHECK(get_int(h, 25) == 0, "enable parameter not restored");
    CHECK(configure(h, 44100, 0x3, 5) == 0, "44.1 kHz config");
    int32_t st;
    CHECK(cmd(h, 3, 0, NULL, 4, &st) == 0, "enable");
    float pk;
    double g = play_sine(h, 1000, 0.1, 1.0, &pk);  // 48 kHz samples on a 44.1 kHz effect: 919 Hz
    CHECK(g > 2.0 && g < 3.5, "restored equalizer is applied (%.2f dB)", g);
    AELI.release_effect(h);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s write|reload STATE_DIR\n", argv[0]);
        return 2;
    }
    if (!strcmp(argv[1], "write")) test_write(argv[2]);
    else test_reload();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("misound_effect_host %s: OK\n", argv[1]);
    return 0;
}
