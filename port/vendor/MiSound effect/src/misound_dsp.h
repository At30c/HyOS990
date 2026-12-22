// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990 MiSound effect: signal processing (10-band equalizer with a curve per side, automatic
// pre-gain, mid/side stage with a stereo widener and a voice lift, and a look-ahead peak limiter),
// kept apart from the effect library so the host test can drive it.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define MSD_BANDS 10
#define MSD_MAX_CH 8
// Limiter ceiling: -0.5 dBFS.
#define MSD_CEILING 0.944f
// Gain range of the summed curve per band, in dB.
#define MSD_MAX_DB 15.0f
// Widener: extra side gain above the crossover (0 = off, 1 = side doubled).
#define MSD_MAX_WIDTH 1.0f
#define MSD_MAX_VOICE_DB 6.0f

extern const float msd_band_hz[MSD_BANDS];

struct msd_biquad { double b0, b1, b2, a1, a2; };

// What the effect asks for: the equalizer curve of each side (left, right; mono and multichannel
// streams use side 0), the widener amount and the voice lift (mid channel, around 2.5 kHz).
struct msd_target {
    float db[2][MSD_BANDS];
    float width;
    float voice_db;
};

struct msd {
    uint32_t rate;
    int ch;
    // Targets and the current values that follow them at a limited speed (no clicks).
    struct msd_target target, cur;
    int nbands;  // bands below 0.45 * rate (the table is in ascending order)
    int dirty;
    struct msd_biquad bq[2][MSD_BANDS];
    double z[MSD_MAX_CH][MSD_BANDS][2];
    // Mid/side stage (stereo only): low-pass that keeps the bass out of the widener, voice peak.
    struct msd_biquad side_lp, voice;
    double zs[2], zv[2];
    float pre, pre_target;  // pre-gain (linear): half of the peak boost of the curves
    // Limiter: the gain is the moving average of a sliding minimum, both over the look-ahead
    // window, so it reaches the gain a peak needs by the time the delayed peak comes out.
    uint32_t la;  // look-ahead window in frames (1 ms)
    float *delay;  // la frames
    float *hold;  // la values
    float *dq_val;  // sliding minimum (monotonic queue)
    uint32_t *dq_idx;
    uint32_t dpos, hpos, dq_head, dq_len, n;
    double hsum;
    float env, rel;
    // Enable and disable fade between the input and the processed signal.
    float mix, mix_target, mix_step;
};

// Allocates the buffers for a rate and channel count; keeps the targets. Returns 0 or -errno.
int msd_init(struct msd *d, uint32_t rate, int ch);
void msd_free(struct msd *d);
// Clears the filters and the limiter; the current values jump to their targets.
void msd_reset(struct msd *d);
void msd_set_target(struct msd *d, const struct msd_target *t);
// Starts a fade towards the processed signal (on) or the input (off).
void msd_fade(struct msd *d, int on);
int msd_faded_out(const struct msd *d);
// Interleaved float frames; in and out may be the same buffer.
void msd_process(struct msd *d, const float *in, float *out, size_t frames);
// Equalizer response of a side (current values, pre-gain included) at a frequency, in dB.
double msd_response_db(const struct msd *d, int side, double hz);
