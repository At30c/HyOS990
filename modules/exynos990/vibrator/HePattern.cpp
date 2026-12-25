/*
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * See HePattern.h. No Android dependency: tests/test_vibrator_he.sh builds it for the host.
 */
#include "HePattern.h"

#include <algorithm>
#include <utility>

namespace hyos {
namespace haptics {

namespace {

constexpr int kTransientEvent = 0x1001;
constexpr int kContinuousEvent = 0x1000;
constexpr int kMaxPatterns = 64;
constexpr int kMaxEvents = 16;      // DynamicEffect MAX_EVENT_COUNT
constexpr int kMaxPoints = 16;      // DynamicEffect MAX_POINT_COUNT
constexpr int kMaxCurves = 16;
constexpr int kMaxEventMs = 5000;   // MAX_PATERN_EVENT_LAST_TIME
constexpr int kMaxEffectMs = 50000; // MAX_PATERN_LAST_TIME

int clampPercent(int v) { return std::clamp(v, 0, 100); }
int clampMs(int v, int max) { return std::clamp(v, 0, max); }

// Linear interpolation of a curve at time ms; 100 without points.
int curveAt(const std::vector<CurvePoint>& curve, int ms) {
    if (curve.empty()) return 100;
    if (ms <= curve.front().ms) return curve.front().value;
    for (size_t i = 1; i < curve.size(); ++i) {
        const CurvePoint& a = curve[i - 1];
        const CurvePoint& b = curve[i];
        if (ms <= b.ms) {
            if (b.ms == a.ms) return b.value;
            return a.value + (b.value - a.value) * (ms - a.ms) / (b.ms - a.ms);
        }
    }
    return curve.back().value;
}

void sortCurve(std::vector<CurvePoint>* curve) {
    std::stable_sort(curve->begin(), curve->end(),
                     [](const CurvePoint& a, const CurvePoint& b) { return a.ms < b.ms; });
}

class Reader {
  public:
    explicit Reader(const std::vector<int32_t>& d) : mData(d) {}
    bool has(size_t n) const { return mPos + n <= mData.size(); }
    int32_t next() { return mData[mPos++]; }
    int32_t at(size_t offset) const { return mData[mPos + offset]; }
    void skip(size_t n) { mPos += n; }
    size_t pos() const { return mPos; }

  private:
    const std::vector<int32_t>& mData;
    size_t mPos{0};
};

bool fail(std::string* why, const char* text) {
    if (why) *why = text;
    return false;
}

// HE patterns layout (see HePattern.h).
bool parseHePatterns(const std::vector<int32_t>& d, HeEffect* out, std::string* why) {
    Reader r(d);
    r.skip(4);
    if (!r.has(4) || r.at(0) != 2) return fail(why, "not the HE pattern layout");
    r.skip(3);
    int patterns = r.next();
    if (patterns < 0 || patterns > kMaxPatterns) return fail(why, "bad pattern count");
    for (int p = 0; p < patterns; ++p) {
        if (!r.has(3)) return fail(why, "truncated pattern");
        r.next();  // index
        int patternStart = clampMs(r.next(), kMaxEffectMs);
        int events = r.next();
        if (events < 0 || events > kMaxEvents) return fail(why, "bad event count");
        for (int e = 0; e < events; ++e) {
            if (!r.has(7)) return fail(why, "truncated event");
            int type = r.at(0);
            size_t length = static_cast<size_t>(r.at(1)) + 2;
            HeEvent ev;
            ev.startMs = clampMs(patternStart + r.at(3), kMaxEffectMs);
            ev.intensity = clampPercent(r.at(4));
            ev.sharpness = clampPercent(r.at(5));
            ev.durationMs = clampMs(r.at(6), kMaxEventMs);
            if (type == kTransientEvent) {
                if (length != 7) return fail(why, "bad transient event length");
            } else if (type == kContinuousEvent) {
                if (!r.has(8)) return fail(why, "truncated continuous event");
                int points = r.at(7);
                if (points < 0 || points > kMaxPoints || length != static_cast<size_t>(8 + 3 * points))
                    return fail(why, "bad continuous event length");
                if (!r.has(length)) return fail(why, "truncated curve");
                ev.continuous = true;
                for (int k = 0; k < points; ++k) {
                    CurvePoint pt;
                    pt.ms = clampMs(r.at(8 + 3 * k), kMaxEventMs);
                    pt.value = clampPercent(r.at(9 + 3 * k));
                    ev.intensityCurve.push_back(pt);
                }
                sortCurve(&ev.intensityCurve);
            } else {
                return fail(why, "unknown event type");
            }
            if (!r.has(length)) return fail(why, "truncated event");
            r.skip(length);
            out->events.push_back(ev);
        }
    }
    if (r.pos() != d.size()) return fail(why, "trailing data after the HE patterns");
    return true;
}

bool readCurve(Reader& r, int* type, std::vector<CurvePoint>* points, std::string* why) {
    if (!r.has(3)) return fail(why, "truncated curve");
    *type = r.next();
    int start = r.next();
    int n = r.next();
    if (n < 0 || n > kMaxPoints || !r.has(static_cast<size_t>(2 * n))) return fail(why, "bad curve");
    for (int k = 0; k < n; ++k) {
        CurvePoint pt;
        pt.ms = clampMs(start + r.next(), kMaxEffectMs);
        pt.value = clampPercent(r.next());
        points->push_back(pt);
    }
    sortCurve(points);
    return true;
}

// Primitives layout (see HePattern.h).
bool parsePrimitives(const std::vector<int32_t>& d, HeEffect* out, std::string* why) {
    Reader r(d);
    r.skip(4);
    if (!r.has(1)) return fail(why, "truncated primitive effect");
    int curves = r.next();
    if (curves < 0 || curves > kMaxCurves) return fail(why, "bad global curve count");
    for (int c = 0; c < curves; ++c) {
        int type = 0;
        std::vector<CurvePoint> points;
        if (!readCurve(r, &type, &points, why)) return false;
        if (type == 0) out->globalIntensityCurve.insert(out->globalIntensityCurve.end(), points.begin(), points.end());
    }
    sortCurve(&out->globalIntensityCurve);
    if (!r.has(1)) return fail(why, "truncated primitive effect");
    int effects = r.next();
    if (effects < 0 || effects > kMaxEvents * kMaxPatterns) return fail(why, "bad primitive count");
    for (int e = 0; e < effects; ++e) {
        if (!r.has(6)) return fail(why, "truncated primitive");
        int type = r.next();
        if (type != 0 && type != 1) return fail(why, "unknown primitive type");
        HeEvent ev;
        ev.continuous = type == 1;
        ev.startMs = clampMs(r.next(), kMaxEffectMs);
        ev.intensity = clampPercent(r.next());
        ev.sharpness = clampPercent(r.next());
        ev.durationMs = clampMs(r.next(), kMaxEventMs);
        int eventCurves = r.next();
        if (eventCurves < 0 || eventCurves > kMaxCurves) return fail(why, "bad primitive curve count");
        for (int c = 0; c < eventCurves; ++c) {
            int ctype = 0;
            std::vector<CurvePoint> points;
            if (!readCurve(r, &ctype, &points, why)) return false;
            if (ctype == 0) ev.intensityCurve.insert(ev.intensityCurve.end(), points.begin(), points.end());
        }
        sortCurve(&ev.intensityCurve);
        out->events.push_back(ev);
    }
    if (r.pos() != d.size()) return fail(why, "trailing data after the primitives");
    return true;
}

}  // namespace

int HeEffect::durationMs() const {
    int end = 0;
    for (const HeEvent& e : events) end = std::max(end, e.startMs + e.durationMs);
    return end;
}

int HeEffect::intensityAt(const HeEvent& e, int ms) const {
    long value = e.intensity;
    if (!e.intensityCurve.empty()) value = value * curveAt(e.intensityCurve, ms - e.startMs) / 100;
    value = value * globalIntensity / 100;
    if (!globalIntensityCurve.empty()) value = value * curveAt(globalIntensityCurve, ms) / 100;
    return clampPercent(static_cast<int>(value));
}

bool parseDynamicEffect(const std::vector<int32_t>& data, HeEffect* out, std::string* why) {
    if (data.size() < 5) return fail(why, "too short");
    if (data[0] != static_cast<int32_t>(data.size())) return fail(why, "length field differs from the array");
    for (bool patterns : {true, false}) {
        HeEffect effect;
        // A global intensity of 0 would silence everything: taken as unset.
        effect.globalIntensity = data[2] > 0 ? clampPercent(data[2]) : 100;
        std::string reason;
        bool ok = patterns ? parseHePatterns(data, &effect, &reason) : parsePrimitives(data, &effect, &reason);
        if (ok) {
            std::stable_sort(effect.events.begin(), effect.events.end(),
                             [](const HeEvent& a, const HeEvent& b) { return a.startMs < b.startMs; });
            *out = std::move(effect);
            return true;
        }
        if (why) *why += (why->empty() ? "" : "; ") + reason;
    }
    return false;
}

}  // namespace haptics
}  // namespace hyos
