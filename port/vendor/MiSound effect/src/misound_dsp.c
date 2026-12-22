// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990 MiSound effect: signal processing.
//
// - Equalizer: one peaking biquad per band (octave centres from 31.25 Hz to 16 kHz, Q = sqrt(2)),
//   formulas from Robert Bristow-Johnson's "Audio EQ Cookbook", transposed direct form II in
//   double precision.
// - Pre-gain: half of the highest boost of the whole curve (evaluated on a log grid), so a raised
//   equalizer does not hit the limiter all the time and still sounds louder.
// - Limiter: look-ahead peak limiter linked across channels; the gain is a sliding minimum of the
//   needed gain followed by a moving average, both 1 ms long, with a 80 ms release.
#include "misound_dsp.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const float msd_band_hz[MSD_BANDS] = {31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

#define MSD_Q 1.41421356
#define MSD_SLEW_DB_PER_S 48.0f
#define MSD_RELEASE_S 0.08
#define MSD_FADE_S 0.01
#define MSD_LOOKAHEAD_S 0.001

void msd_free(struct msd *d) {
    free(d->delay);
    free(d->hold);
    free(d->dq_val);
    free(d->dq_idx);
    d->delay = d->hold = d->dq_val = NULL;
    d->dq_idx = NULL;
}

int msd_init(struct msd *d, uint32_t rate, int ch) {
    if (!rate || rate > 768000 || ch < 1 || ch > MSD_MAX_CH) return -EINVAL;
    msd_free(d);
    d->rate = rate;
    d->ch = ch;
    uint32_t la = (uint32_t)(rate * MSD_LOOKAHEAD_S + 0.5);
    d->la = la < 1 ? 1 : la;
    d->delay = calloc((size_t)d->la * ch, sizeof(float));
    d->hold = calloc(d->la, sizeof(float));
    d->dq_val = calloc(d->la, sizeof(float));
    d->dq_idx = calloc(d->la, sizeof(uint32_t));
    if (!d->delay || !d->hold || !d->dq_val || !d->dq_idx) {
        msd_free(d);
        return -ENOMEM;
    }
    d->rel = (float)(1.0 - exp(-1.0 / (MSD_RELEASE_S * rate)));
    d->mix_step = (float)(1.0 / (MSD_FADE_S * rate));
    msd_reset(d);
    return 0;
}

void msd_reset(struct msd *d) {
    memset(d->z, 0, sizeof(d->z));
    if (d->delay) memset(d->delay, 0, (size_t)d->la * d->ch * sizeof(float));
    for (uint32_t i = 0; d->hold && i < d->la; i++) d->hold[i] = 1.0f;
    d->hsum = d->la;
    d->dpos = d->hpos = d->dq_head = d->dq_len = d->n = 0;
    d->env = 1.0f;
    memcpy(d->cur_db, d->target_db, sizeof(d->cur_db));
    d->dirty = 1;
    d->pre = -1.0f;  // taken from the first coefficient update, without a ramp
}

void msd_set_target(struct msd *d, const float db[MSD_BANDS]) {
    for (int k = 0; k < MSD_BANDS; k++) {
        float g = db[k];
        if (!(g == g)) g = 0;  // NaN
        d->target_db[k] = g > MSD_MAX_DB ? MSD_MAX_DB : g < -MSD_MAX_DB ? -MSD_MAX_DB : g;
    }
}

void msd_fade(struct msd *d, int on) { d->mix_target = on ? 1.0f : 0.0f; }

int msd_faded_out(const struct msd *d) { return d->mix_target == 0.0f && d->mix <= 0.0f; }

static void peaking(struct msd_biquad *b, double hz, double db, double rate) {
    double A = pow(10.0, db / 40.0);
    double w0 = 2.0 * M_PI * hz / rate;
    double alpha = sin(w0) / (2.0 * MSD_Q), c = cos(w0);
    double a0 = 1.0 + alpha / A;
    b->b0 = (1.0 + alpha * A) / a0;
    b->b1 = -2.0 * c / a0;
    b->b2 = (1.0 - alpha * A) / a0;
    b->a1 = -2.0 * c / a0;
    b->a2 = (1.0 - alpha / A) / a0;
}

static double biquad_db(const struct msd_biquad *b, double w) {
    double c1 = cos(w), c2 = cos(2.0 * w);
    double num = b->b0 * b->b0 + b->b1 * b->b1 + b->b2 * b->b2 + 2.0 * (b->b0 * b->b1 + b->b1 * b->b2) * c1 +
                 2.0 * b->b0 * b->b2 * c2;
    double den = 1.0 + b->a1 * b->a1 + b->a2 * b->a2 + 2.0 * (b->a1 + b->a1 * b->a2) * c1 + 2.0 * b->a2 * c2;
    return 10.0 * log10(num / den);
}

static double curve_db(const struct msd *d, double hz) {
    double w = 2.0 * M_PI * hz / d->rate, r = 0;
    for (int k = 0; k < d->nbands; k++) r += biquad_db(&d->bq[k], w);
    return r;
}

double msd_response_db(const struct msd *d, double hz) {
    double pre = d->pre_target > 0 ? 20.0 * log10(d->pre_target) : 0;
    return curve_db(d, hz) + pre;
}

// Moves the gains towards their targets and recomputes the filters when something changed.
static void update(struct msd *d, size_t frames) {
    float step = MSD_SLEW_DB_PER_S * (float)frames / (float)d->rate;
    int moved = d->dirty;
    for (int k = 0; k < MSD_BANDS; k++) {
        float diff = d->target_db[k] - d->cur_db[k];
        if (diff == 0) continue;
        d->cur_db[k] += diff > step ? step : diff < -step ? -step : diff;
        moved = 1;
    }
    if (!moved) return;
    d->dirty = 0;
    d->nbands = 0;
    for (int k = 0; k < MSD_BANDS; k++)
        if (msd_band_hz[k] < 0.45f * d->rate) d->nbands = k + 1;
    for (int k = 0; k < d->nbands; k++) peaking(&d->bq[k], msd_band_hz[k], d->cur_db[k], d->rate);
    double top = 0.45 * d->rate < 20000.0 ? 0.45 * d->rate : 20000.0, peak = 0;
    for (int i = 0; i < 64; i++) {
        double r = curve_db(d, 20.0 * pow(top / 20.0, i / 63.0));
        if (r > peak) peak = r;
    }
    d->pre_target = (float)pow(10.0, -0.5 * peak / 20.0);
    if (d->pre < 0) d->pre = d->pre_target;
}

void msd_process(struct msd *d, const float *in, float *out, size_t frames) {
    if (!frames) return;
    update(d, frames);
    const int ch = d->ch, nb = d->nbands;
    const uint32_t la = d->la;
    float pre = d->pre, pre_step = (d->pre_target - d->pre) / (float)frames;
    float mix = d->mix;
    for (size_t f = 0; f < frames; f++) {
        float x[MSD_MAX_CH], y[MSD_MAX_CH], peak = 0;
        pre += pre_step;
        for (int c = 0; c < ch; c++) {
            x[c] = in[f * ch + c];
            double s = (double)x[c] * pre;
            for (int k = 0; k < nb; k++) {
                const struct msd_biquad *b = &d->bq[k];
                double *z = d->z[c][k];
                double o = b->b0 * s + z[0];
                z[0] = b->b1 * s - b->a1 * o + z[1];
                z[1] = b->b2 * s - b->a2 * o;
                s = o;
            }
            if (!(s == s) || s > 1e6 || s < -1e6) {  // NaN or a runaway state: start the channel over
                memset(d->z[c], 0, sizeof(d->z[c]));
                s = 0;
            }
            y[c] = (float)s;
            float a = fabsf(y[c]);
            if (a > peak) peak = a;
        }
        // Gain the frame needs, then an instant attack and a slow release.
        float need = peak > MSD_CEILING ? MSD_CEILING / peak : 1.0f;
        float env = d->env + (1.0f - d->env) * d->rel;
        if (need < env) env = need;
        d->env = env;
        // Sliding minimum of env over the last la frames.
        uint32_t n = d->n;
        if (d->dq_len && n - d->dq_idx[d->dq_head] >= la) {
            d->dq_head = (d->dq_head + 1) % la;
            d->dq_len--;
        }
        while (d->dq_len && d->dq_val[(d->dq_head + d->dq_len - 1) % la] >= env) d->dq_len--;
        uint32_t tail = (d->dq_head + d->dq_len) % la;
        d->dq_val[tail] = env;
        d->dq_idx[tail] = n;
        d->dq_len++;
        float hold = d->dq_val[d->dq_head];
        // Moving average of the minimum over la frames.
        d->hsum += (double)hold - d->hold[d->hpos];
        d->hold[d->hpos] = hold;
        d->hpos = (d->hpos + 1) % la;
        float g = (float)(d->hsum / la);
        if (g > 1.0f) g = 1.0f;
        // Delay line: write this frame, read the one from la - 1 frames ago.
        float *slot = d->delay + (size_t)d->dpos * ch;
        for (int c = 0; c < ch; c++) slot[c] = y[c];
        uint32_t rpos = (d->dpos + 1) % la;
        const float *old = d->delay + (size_t)rpos * ch;
        d->dpos = rpos;
        if (mix < d->mix_target) {
            mix += d->mix_step;
            if (mix > d->mix_target) mix = d->mix_target;
        } else if (mix > d->mix_target) {
            mix -= d->mix_step;
            if (mix < d->mix_target) mix = d->mix_target;
        }
        for (int c = 0; c < ch; c++) {
            float wet = old[c] * g;
            wet = wet > 1.0f ? 1.0f : wet < -1.0f ? -1.0f : wet;
            out[f * ch + c] = mix >= 1.0f ? wet : x[c] + (wet - x[c]) * mix;
        }
        d->n = n + 1;
    }
    d->pre = d->pre_target;
    d->mix = mix;
    // Flush tiny filter states (silence) so they never become denormals.
    for (int c = 0; c < ch; c++)
        for (int k = 0; k < nb; k++)
            for (int i = 0; i < 2; i++)
                if (fabs(d->z[c][k][i]) < 1e-30) d->z[c][k][i] = 0;
}
