// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990 MiSound effect: signal processing (10-band graphic equalizer, automatic pre-gain and a
// look-ahead peak limiter), kept apart from the effect library so the host test can drive it.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define MSD_BANDS 10
#define MSD_MAX_CH 8
// Limiter ceiling: -0.5 dBFS.
#define MSD_CEILING 0.944f
// Gain range accepted per band, in dB (the MiSound screen sends -6..+6).
#define MSD_MAX_DB 12.0f

extern const float msd_band_hz[MSD_BANDS];

struct msd_biquad { double b0, b1, b2, a1, a2; };

struct msd {
    uint32_t rate;
    int ch;
    // Equalizer: gains move from cur_db towards target_db at a limited speed, so dragging a band
    // does not click.
    float target_db[MSD_BANDS], cur_db[MSD_BANDS];
    int nbands;  // bands below 0.45 * rate (the table is in ascending order)
    int dirty;
    struct msd_biquad bq[MSD_BANDS];
    double z[MSD_MAX_CH][MSD_BANDS][2];
    float pre, pre_target;  // pre-gain (linear): half of the peak boost of the curve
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

// Allocates the buffers for a rate and channel count; keeps the gains. Returns 0 or -errno.
int msd_init(struct msd *d, uint32_t rate, int ch);
void msd_free(struct msd *d);
// Clears the filters and the limiter; the gains jump to their targets.
void msd_reset(struct msd *d);
void msd_set_target(struct msd *d, const float db[MSD_BANDS]);
// Starts a fade towards the processed signal (on) or the input (off).
void msd_fade(struct msd *d, int on);
int msd_faded_out(const struct msd *d);
// Interleaved float frames; in and out may be the same buffer.
void msd_process(struct msd *d, const float *in, float *out, size_t frames);
// Equalizer response (current gains, pre-gain included) at a frequency, in dB.
double msd_response_db(const struct msd *d, double hz);
