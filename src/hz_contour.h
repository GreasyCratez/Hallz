// hz_contour.h - Hallz: the start of the reverb. Turns Shape, Spread, Size and Reverb Time into sixteen + four taps a side.
//
// SPDX-License-Identifier: MIT
//
// The wanted loudness curve E(t) is drawn first (power, 1 = the first plateau):
//     Shape 0..8     straight up, then the plain decay; Spread does nothing
//     Shape 32       a softer start, a short sustain; Spread hardly matters
//     Shape 64       a slow rise, a sustain that lasts about Spread
//     Shape 128      a second, lower plateau: a soft reflection from the back wall
//     Shape 255      that reflection is louder than the start: an inverse sound
// A room that is fed with p(t) sounds with E(t) = p(t) * exp(-kt), k = 13.8 / RT, so the feed is p = E' + kE, never below zero: where the
// curve falls faster than the room dies, nothing is fed and the tail shows. That is why the shape is only heard when Reverb Time is short.
// The energy of all taps together is always 1: Shape and Spread do not change the level. Used by the engine and by the picture on the glass.
#ifndef HZ_CONTOUR_H
#define HZ_CONTOUR_H

#include "hz_params.h"

namespace hz {

constexpr int kOnsets = 4, kSpans = 16, kTaps = kOnsets + kSpans;

inline float ease(float x) { x = clamp01(x); return x * x * (3.0f - 2.0f * x); }

struct Contour { float at[kTaps]; float power[kTaps]; float sustainEnd, lastEnd; };      // seconds after Predelay; the powers add up to 1

struct Curve                                    // E(t) before the room's own decay is taken into account
{
    float rise = 0, end1 = 0, start2 = 0, rise2 = 0, end2 = 0, level2 = 0;
    void set(float shape, float spread)
    {
        const float m = ease((shape - 24.0f) / 40.0f), s = 0.040f + (spread - 0.040f) * m, a = clamp01((shape - 8.0f) / 56.0f);
        const float S = std::max(s, 0.004f);
        rise = 0.42f * S * a;
        end1 = std::max(rise, S * a);
        const float u = clamp01((shape - 128.0f) / 127.0f);
        start2 = end1 + S * (0.55f - 0.40f * u);
        rise2 = S * (0.30f + 0.35f * u);
        end2 = start2 + rise2 + S * 0.65f;
        const float db = shape < 128.0f ? -24.0f + 18.5f * (shape - 64.0f) / 64.0f : -5.5f + 14.5f * u;
        level2 = shape <= 64.0f ? 0.0f : std::pow(10.0f, 0.1f * db) * ease((shape - 64.0f) / 24.0f);
    }
    float at(float t) const
    {
        float e = 0.0f;
        if (t < end1) e = rise > 0.0f && t < rise ? ease(t / rise) : 1.0f;
        if (level2 > 0.0f && t >= start2 && t < end2) e = std::max(e, level2 * ease((t - start2) / rise2));
        return e;
    }
};

// `rt` in seconds. `back` 0..1 is the bend Backward: the curve turns into one long rise that stops dead.
inline void contourOf(float shape, float spreadMs, float size, float rt, float onsetMs, float back, Contour& c)
{
    static constexpr float kOnset[kOnsets] = { 0.0f, 0.31f, 0.62f, 1.0f };
    static constexpr float kJitter[kSpans] = { 0.42f, 0.61f, 0.33f, 0.55f, 0.48f, 0.69f, 0.38f, 0.58f, 0.44f, 0.64f, 0.52f, 0.36f, 0.60f, 0.46f, 0.66f, 0.40f };
    Curve e;
    e.set(shape, spreadMs * 0.001f);
    const float k = 13.8155f / std::min(std::max(rt, 0.30f), 2.6f);
    const bool two = e.level2 > 0.004f;
    const int first = two ? 10 : kSpans;
    const float b = std::max(ease((shape - 4.0f) / 14.0f), ease(back * 3.0f));
    for (int i = 0; i < kOnsets; ++i)
    {
        c.at[i] = 0.001f * onsetMs * kOnset[i] * (0.35f + 0.65f * size / kMaxSize) * (1.0f + 0.12f * std::min(shape, 8.0f));
        c.power[i] = (1.0f - b) * (0.34f - 0.06f * (float)i);
    }
    constexpr int kFine = 24;                    // steps inside one span
    float now = 0.0f, last = 0.0f, sum = 0.0f;
    const float len = 0.12f + 0.55f * back;      // Backward: how long the rise takes
    for (int i = 0; i < kSpans; ++i)
    {
        float t0, t1;
        if (i < first) { t0 = e.end1 * (float)i / (float)first; t1 = e.end1 * (float)(i + 1) / (float)first; }
        else { const float w = (e.end2 - e.start2) / (float)(kSpans - first); t0 = e.start2 + w * (float)(i - first); t1 = t0 + w; }
        float p = 0.0f;
        for (int j = 0; j < kFine; ++j)
        {
            const float t = t0 + (t1 - t0) * ((float)j + 0.5f) / (float)kFine;
            now *= std::exp(-k * std::max(t - last, 0.0f));
            last = t;
            const float want = e.at(t);
            if (want > now) { p += want - now; now = want; }
        }
        float at = t0 + (t1 - t0) * kJitter[i];
        if (back > 0.0f)
        {
            const float w = ease(back * 3.0f), x = ((float)i + kJitter[i]) / (float)kSpans;
            at += w * (len * x - at);
            p += w * (std::pow(10.0f, 2.4f * (x - 1.0f)) - p);
        }
        c.at[i + kOnsets] = at;
        c.power[i + kOnsets] = p;
        sum += p;
    }
    const float n = b / std::max(sum, 1.0e-6f);
    for (int i = kOnsets; i < kTaps; ++i) c.power[i] *= n;
    c.sustainEnd = e.end1; c.lastEnd = two ? e.end2 : e.end1;
}

// Ambience: twenty taps that build in a moment and fall away over the size of the room, then stop.
inline void ambienceOf(float size, Contour& c)
{
    const float len = 0.0034f * size + 0.004f;   // 38 m: 133 ms
    static constexpr float kJit[kTaps] = { 0.0f, 0.3f, 0.62f, 0.41f, 0.55f, 0.35f, 0.6f, 0.47f, 0.66f, 0.38f, 0.52f, 0.44f, 0.63f, 0.36f, 0.57f, 0.49f, 0.4f, 0.61f, 0.45f, 0.54f };
    float sum = 0.0f;
    for (int i = 0; i < kTaps; ++i)
    {
        const float x = ((float)i + kJit[i]) / (float)kTaps, warped = x * (0.55f + 0.45f * x);
        c.at[i] = len * warped;
        c.power[i] = (0.35f + 0.65f * ease(x / 0.15f)) * std::pow(10.0f, -1.5f * warped) * (0.55f + 0.9f * x);
        sum += c.power[i];
    }
    for (float& p : c.power) p /= sum;
    c.sustainEnd = c.lastEnd = len;
}

// What the glass shows: the loudness of the answer to one short click over its first second, 0..1 per bar (1 = the loudest moment, 0 = 40 dB below).
inline void pictureOf(const float* v, float predelayMs, float* bars)
{
    const bool linked = v[kLink] < 0.5f, bent = v[kBend] >= 0.5f;
    const float size = v[kSize], set = timeAt(v[kTime], size, linked), rt = set >= kInfinite ? 1000.0f : set;
    const bool amb = (int)(v[kAlgo] + 0.5f) == Ambience;
    Contour c;
    if (amb) ambienceOf(std::min(size, 90.0f * rt), c);
    else contourOf(v[kShape], spreadAt(v[kSpread], size, linked), size, rt, 6.0f, bent ? 0.01f * v[kBackward] : 0.0f, c);
    const float k = v[kHold] >= 0.5f ? 0.0f : 13.8155f / rt, tail = amb ? 0.12f * v[kTail] / 70.0f : 1.0f;
    constexpr int kSub = 4;                      // looks per bar
    float e[kBars] = {}, top = 1.0e-9f;
    for (int b = 0; b < kBars; ++b)
    {
        for (int j = 0; j < kSub; ++j)
        {
            const float t = ((float)b + ((float)j + 0.5f) / kSub) / (float)kBars - 0.001f * predelayMs;
            float p = 0.0f;
            for (int i = 0; i < kTaps; ++i)
            {
                const float u = t - c.at[i];
                if (u < -0.004f) continue;
                p += c.power[i] * (amb ? std::exp(-std::max(u, 0.0f) * 160.0f) + tail * std::exp(-k * std::max(u, 0.0f)) : std::exp(-k * std::max(u, 0.0f)));
            }
            e[b] = std::max(e[b], p);
        }
        top = std::max(top, e[b]);
    }
    for (int b = 0; b < kBars; ++b) bars[b] = clamp01(1.0f + 10.0f * std::log10(e[b] / top + 1.0e-9f) / 40.0f);
    for (int i = 0; i < 4; ++i)                  // the four echoes stand where Predelay does not reach them
        if (v[kLevLL + i] > -100.0f)
        {
            const int b = (int)(v[kDelLL + i] * 0.001f * (float)kBars);
            if (b < kBars) bars[b] = std::max(bars[b], clamp01(1.0f + v[kLevLL + i] / 40.0f));
        }
}

}  // namespace hz
#endif
