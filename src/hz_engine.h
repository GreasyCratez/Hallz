// hz_engine.h - Hallz: a studio hall of the 1980s. Two inputs, one network, five voicings.
//
// SPDX-License-Identifier: MIT
//
// Signal flow (our own design, made to the description in the original's manual; docs/DESIGN.md):
//
//   in > low stop > Convert > 4 all-pass diffusers a side > one long line a side
//          |                                                 | 20 taps a side (Shape, Spread, Size, Predelay): "the contour", hz_contour.h
//          |                                                 +--> early sound, left stays left > 2 all-passes a side ----------------+
//          |                                                 +--> the tank: 16 lines, an all-pass in each, 8 turning pairs,         |
//          |                                                 |    16 x 16 Hadamard, three-band losses                               |
//          |                                                 |      > all lines summed once > 3 different all-passes a side --------+
//          |                                                 +--> 4 echoes (level + delay, not moved by Predelay) ------------------+
//          |                                                                                                                       |
//          +-- dry ---------------------- Mix (cosine / sine) <-- Duck < Width < Low Cut < HF Cutoff + Shelf <----------------------+
//
// Moving taps without a change of pitch. In the tank two lines are TURNED into each other by an angle, one of the two is delayed by Wander,
// and they are turned again. The angles walk at random at the rate of Spin. A turn keeps the energy exactly, so the sound cross-fades to
// new places in the loop without any loss (Reverb Time stays true, Infinite stays infinite), and no delay ever slides (no Doppler). The
// contour's taps cross-fade to random places within Wander as well. Every delay is a whole number of samples: no interpolation anywhere.
//
// Everything runs in chunks of up to 16 samples on a fixed grid, so the host's block size does not change a bit of the result. All memory is
// one block, allocated in the constructor (3.7 MB, enough for 96 kHz). process() allocates nothing and calls no libm in its loops.
#ifndef HZ_ENGINE_H
#define HZ_ENGINE_H

#include "gc_dyn.h"
#include "hz_contour.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hz {

using gcd::clampf; using gcd::mixf; using gcd::fastExp2; using gcd::fastLog2; using gcd::dbToAmp; using gcd::Rng;

constexpr int kChunk = 16, kLines = 16, kPairs = 8;
typedef float V4 __attribute__((vector_size(16)));
inline V4 ld(const float* p) { V4 v; std::memcpy(&v, p, 16); return v; }
inline void st(float* p, V4 v) { std::memcpy(p, &v, 16); }
inline V4 all(float x) { return V4{ x, x, x, x }; }

struct Settings { float v[kNumUser]; };          // real values (hz_params.h)
struct Clock { bool valid = false, playing = false; double bpm = 120.0, ppq = 0.0; };

// ---- memory: rings that share one write position; the first samples are repeated behind the end, so a chunk can be read in one piece -----
struct Ring
{
    float* b = nullptr;
    int mask = 0;
    const float* at(uint32_t w, int d) const { return b + ((w - (uint32_t)d) & (uint32_t)mask); }
    void write(uint32_t w, const float* x, int n)
    {
        const int p = (int)(w & (uint32_t)mask);
        std::memcpy(b + p, x, (size_t)n * sizeof(float));
        if (p < 2 * kChunk) std::memcpy(b + p + mask + 1, x, (size_t)std::min(n, 2 * kChunk - p) * sizeof(float));
    }
    int longest() const { return mask + 1 - 3 * kChunk; }
};

inline float smooth3(float x) { return x * x * (3.0f - 2.0f * x); }

struct Head                                      // a read place that cross-fades to a new one
{
    int a = 16, b = 16, want = 16;
    float f = 1.0f, df = 0.0f, g0 = 1.0f, g1 = 1.0f, gd = 0.0f;       // f = 1: at rest on b. g0 + i * gd: how much of b is heard
    void put(int d) { a = b = want = d; f = g0 = g1 = 1.0f; gd = 0.0f; }
    bool idle() const { return g0 >= 1.0f; }
    void step(float speed)                       // once a chunk
    {
        if (f >= 1.0f)
        {
            a = b; g0 = g1 = 1.0f; gd = 0.0f;
            if (want == b) return;
            b = want; f = 0.0f; df = speed; g1 = 0.0f;
        }
        g0 = g1; f = std::min(1.0f, f + df); g1 = smooth3(f); gd = (g1 - g0) * (1.0f / kChunk);
    }
};

struct Voicing
{
    float lineLo, lineHi;                        // ms at 38 m: the shortest and the longest of the sixteen lines
    float loopLo, loopHi, loopG;                 // the all-pass in each line
    float dif[4], difG;                          // the diffusers in front (ms), and the most they do
    float onset;                                 // ms over which the first four taps lie at 38 m
    float dieHf;                                 // the band above RT HF Cut dies this many times faster
    bool moves;                                  // Spin and Wander work
    float early;                                 // how much of the start is carried by the early sound, in mean line lengths
    float longer;                                // measured: the all-passes make the late tail this much longer than the plain sum says
};
constexpr Voicing kVoice[kNumAlgos] = {
    { 41.0f, 109.0f, 9.0f, 26.0f, 0.50f, { 4.7f, 7.9f, 12.6f, 19.3f }, 0.74f, 9.0f, 8.0f, true,  0.62f, 1.005f },     // R Hall: open, moving
    { 43.0f, 104.0f, 8.0f, 24.0f, 0.52f, { 4.3f, 7.3f, 11.9f, 18.1f }, 0.74f, 9.0f, 5.0f, false, 0.62f, 1.012f },     // Hall: the same room, standing still
    { 25.0f,  71.0f, 7.0f, 19.0f, 0.60f, { 3.1f, 5.3f,  8.9f, 13.7f }, 0.76f, 6.0f, 5.0f, false, 0.62f, 1.028f },     // Room: smaller loops, denser
    { 31.0f,  79.0f, 9.0f, 31.0f, 0.70f, { 1.9f, 3.7f,  6.1f,  9.7f }, 0.80f, 2.4f, 3.0f, false, 0.70f, 1.080f },     // Plate: dense at once, bright, a colour of its own
    { 29.0f,  83.0f, 7.0f, 22.0f, 0.55f, { 1.7f, 3.3f,  5.9f,  9.1f }, 0.72f, 6.0f, 6.0f, true,  1.0f, 1.010f },      // Ambience: the early sound leads
};

inline float fastSin(float x)                    // x in turns, any size; error under 2e-6... good enough for a turn of the pairs
{
    x -= std::floor(x + 0.5f);                   // -0.5 .. 0.5
    const float y = x < -0.25f ? -0.5f - x : (x > 0.25f ? 0.5f - x : x), z = 6.28318531f * y, q = z * z;
    return z * (1.0f + q * (-0.166666546f + q * (0.00833216076f + q * (-0.000195152959f + q * 2.6e-6f))));
}

struct Turn                                      // an angle that walks at random
{
    float a = 0.0f, b = 0.0f, f = 1.0f, df = 0.0f, c0 = 1.0f, s0 = 0.0f, dc = 0.0f, ds = 0.0f;
    void step(float rate, float reach, Rng& rng)
    {
        if (f >= 1.0f)
        {
            a = b;
            if (rate > 0.0f && reach > 0.0f)     // an eighth to a half turn away, either way; stays within half a turn of home
            {
                const float r = rng.next(), hop = (0.10f + 0.15f * std::fabs(r)) * reach;
                b = a + ((a > 0.25f || (a > -0.25f && r > 0.0f)) ? -hop : hop);
                f = 0.0f; df = 0.75f + 0.5f * rng.uni();
            }
            else { dc = ds = 0.0f; return; }
        }
        f = std::min(1.0f, f + df * std::max(rate, 2.0e-5f));
        const float x = a + (b - a) * smooth3(f), c1 = fastSin(x + 0.25f), s1 = fastSin(x);
        dc = (c1 - c0) * (1.0f / kChunk); ds = (s1 - s0) * (1.0f / kChunk);
        next_c = c1; next_s = s1;
    }
    float next_c = 1.0f, next_s = 0.0f;
    void done() { if (dc != 0.0f || ds != 0.0f) { c0 = next_c; s0 = next_s; } }
};

struct Tap
{
    Head h;
    int base = 0;                                // where it belongs
    bool knob = false;                           // this move answers a knob, not Spin
    float g = 0.0f, wantG = 0.0f;                // gain
    float wa = 0.0f, wb = 0.0f, da = 0.0f, db = 0.0f, na = 0.0f, nb = 0.0f;       // weights of the two places in this chunk
};

struct Ramp                                      // a value that glides, sample by sample, and lands exactly
{
    float y = 0.0f, d = 0.0f, to = 0.0f, next = 0.0f, lead = 0.0f;
    void put(float x) { y = to = next = lead = x; d = 0.0f; }
    void step(float k) { lead += (to - lead) * k; const float e = lead - y; next = std::fabs(e) < 2.0e-5f && std::fabs(to - y) < 4.0e-5f ? to : y + e * k; d = (next - y) * (1.0f / kChunk); }
    void done() { y = next; }
    float at(int i) const { return y + d * (float)i; }
};

struct Screen { std::atomic<float> inL{ 0.0f }, inR{ 0.0f }; };       // the loudest sample since the last look

class Engine
{
public:
    Engine()
    {
        size_t total = 0;
        auto need = [&](int size) { total += (size_t)size + 3 * kChunk + 97; };
        for (int i = 0; i < 2; ++i) need(1 << 18);
        for (int i = 0; i < kLines; ++i) { need(1 << 14); need(1 << 12); }
        for (int i = 0; i < kPairs; ++i) need(1 << 12);
        for (int i = 0; i < 8; ++i) need(1 << 12);
        for (int i = 0; i < 10; ++i) need(1 << 11);
        for (int i = 0; i < 2; ++i) need(1 << 12);
        mem_.assign(total + 64, 0.0f);
        size_t at = 0;
        auto take = [&](Ring& r, int size) { r.b = mem_.data() + at; r.mask = size - 1; at += (size_t)size + 3 * kChunk + 97; };   // + 97: no two lines on one cache set
        for (Ring& r : long_) take(r, 1 << 18);
        for (int i = 0; i < kLines; ++i) { take(line_[i], 1 << 14); take(loop_[i], 1 << 12); }
        for (Ring& r : wander_) take(r, 1 << 12);
        for (auto& s : dif_) for (Ring& r : s) take(r, 1 << 12);
        for (auto& s : earlyAp_) for (Ring& r : s) take(r, 1 << 11);
        for (auto& s : lateAp_) for (Ring& r : s) take(r, 1 << 11);
        for (Ring& r : comb_) take(r, 1 << 12);
        for (int i = 0; i < kNumUser; ++i) last_.v[i] = -12345.0f;
        prepare(48000.0f);
    }
    size_t memoryBytes() const { return mem_.size() * sizeof(float); }

    void prepare(float fs) { fs_ = clampf(fs, 8000.0f, 96000.0f); reset(); }

    void reset()
    {
        if (dirty_) std::fill(mem_.begin(), mem_.end(), 0.0f);
        dirty_ = false;
        w_ = 0; phase_ = net_ = 0; beat_ = 0; fresh_ = true;
        std::memset(s1_, 0, sizeof s1_); std::memset(s2_, 0, sizeof s2_);
        for (int c = 0; c < 2; ++c) { hpX_[c] = hpY_[c] = hp2X_[c] = hp2Y_[c] = conv_[c] = hf_[c] = 0.0f; lc1_[c] = lc2_[c] = 0.0f; clockIn_[c] = clockA_[c] = clockB_[c] = 0.0f; }
        rng_ = Rng(0x48414c4cu); bend_ = Rng(0x42454e44u);
        for (Turn& t : turn_) t = Turn();
        duckEnv_ = tankEnv_ = tankPeak_ = 0.0f; easeG_ = 1.0f; clockPos_ = 0.0; clockRate_ = 1.0f; clockOn_ = false;
        for (float& s : solder_) s = 1.0f;
        solderLeft_ = 0; solderWho_ = 0; ringLeft_ = 0;
        last_.v[0] = -12345.0f;
    }

    Screen& screen() { return screen_; }

    void process(const Settings& s, const Clock& clk, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        settings(s, clk);
        dirty_ = true;
        float peakL = 0.0f, peakR = 0.0f;
        for (int at = 0; at < n;)
        {
            if (phase_ == 0) beginChunk();
            const int m = std::min(n - at, kChunk - phase_);
            float x[2][kChunk] = {}, wet[2][kChunk] = {};
            for (int i = 0; i < m; ++i)
            {
                x[0][i] = gcd::finite(inL[at + i]); x[1][i] = gcd::finite(inR[at + i]);
                peakL = std::max(peakL, std::fabs(x[0][i])); peakR = std::max(peakR, std::fabs(x[1][i]));
            }
            if (clockOn_) sagging(x, wet, m); else run(x, wet, m);
            finishing(x, wet, m);
            for (int i = 0; i < m; ++i)
            {
                const float d = dry_.at(phase_ + i), w = wet_.at(phase_ + i), o = out_.at(phase_ + i);
                outL[at + i] = o * roof(d * x[0][i], w * wet[0][i]);
                outR[at + i] = o * roof(d * x[1][i], w * wet[1][i]);
            }
            phase_ += m; at += m;
            if (phase_ == kChunk) { phase_ = 0; dry_.done(); wet_.done(); out_.done(); shelf_.done(); side_.done(); hfPole_.done(); lowCut_.done(); }
        }
        meter(screen_.inL, peakL); meter(screen_.inR, peakR);
    }

    // The reverb never pushes the sum past full scale: what it adds above 0.85 bends towards 1. The dry sound itself is never touched.
    static float roof(float d, float w)
    {
        const float t = d + w, a = std::fabs(t);
        if (a <= 0.85f) return t;
        const float u = (a - 0.85f) * (1.0f / 0.15f), b = std::max(0.85f + 0.15f * u / (1.0f + u), std::min(std::fabs(d), a));
        return t > 0.0f ? b : -b;
    }

    // for the tests
    float meanLineMs() const { float s = 0; for (int i = 0; i < kLines; ++i) s += (float)(lineH_[i].want + loopH_[i].want); return 1000.0f * s / (kLines * fs_); }

private:
    static void meter(std::atomic<float>& a, float p) { if (p > a.load(std::memory_order_relaxed)) a.store(p, std::memory_order_relaxed); }

    // ---------------------------------------------------------------------------------------------------- settings: only when one changed
    int samples(float ms, const Ring& r, int least = kChunk) const { return std::min(std::max((int)(ms * 0.001f * fs_ + 0.5f), least), r.longest()); }
    static bool prime(int n) { if (n < 4) return n > 1; if (n % 2 == 0) return false; for (int d = 3; d * d <= n; d += 2) if (n % d == 0) return false; return true; }
    static int primeAt(int n) { while (!prime(n)) ++n; return n; }
    float poleOf(float hz) const { return hz >= 0.45f * fs_ ? 1.0f : 1.0f - fastExp2(-9.06472028f * hz / fs_); }

    void settings(const Settings& s, const Clock& clk)
    {
        const float beats = kNotes[std::min(std::max((int)(s.v[kSync] + 0.5f), 0), 13)].beats;
        const float pre = beats > 0.0f ? std::min(60000.0f * beats / (float)clampf((float)clk.bpm, 20.0f, 400.0f), 1500.0f) : s.v[kPredelay];
        if (!fresh_ && std::memcmp(&s, &last_, sizeof s) == 0 && pre == lastPre_) return;
        last_ = s; lastPre_ = pre;
        const bool on = s.v[kEngage] >= 0.5f, bent = s.v[kBend] >= 0.5f, linked = s.v[kLink] < 0.5f;
        const int algo = std::min(std::max((int)(s.v[kAlgo] + 0.5f), 0), kNumAlgos - 1);
        const Voicing& v = kVoice[algo];
        const float size = clampf(s.v[kSize], 1.0f, 39.0f), full = (size + 1.5f) / (kMaxSize + 1.5f);
        const float back = bent ? 0.01f * s.v[kBackward] : 0.0f;
        const float set = timeAt(s.v[kTime], size, linked);
        hold_ = s.v[kHold] >= 0.5f || set >= kInfinite;
        const float rt = set >= kInfinite ? 30.0f : clampf(set, 0.05f, 120.0f);
        amb_ = algo == Ambience;
        // A very short Reverb Time cannot live in long lines: the room shrinks as far as it must, and no all-pass may ring on for longer than the room.
        const float scale = std::min(full, 0.16f * rt / (0.0005f * (v.lineLo + v.lineHi + v.loopLo + v.loopHi)));
        auto quiet = [rt](float g, float ms) { return std::min(g, fastExp2(-9.96578428f * 0.001f * ms / (0.36f * rt))); };

        // the lines: sixteen lengths between lo and hi on a warped scale, each made a prime number of samples
        static constexpr float kWarp[kLines] = { 0.0f, 0.069f, 0.131f, 0.206f, 0.263f, 0.338f, 0.397f, 0.471f, 0.529f, 0.606f, 0.661f, 0.738f, 0.794f, 0.871f, 0.929f, 1.0f };
        static constexpr int kOrder[kLines] = { 0, 9, 4, 13, 2, 11, 6, 15, 8, 1, 12, 5, 10, 3, 14, 7 };      // pairs i and i + 8 differ in length
        const float wander = v.moves ? std::min(wanderAt(s.v[kWander], size), 40.0f * rt) : 0.0f;
        const float ratio = fastLog2(v.lineHi / v.lineLo), ratioA = fastLog2(v.loopHi / v.loopLo);
        float mean = 0.0f;
        for (int i = 0; i < kLines; ++i)
        {
            lineH_[i].want = primeAt(samples(scale * v.lineLo * fastExp2(ratio * kWarp[kOrder[i]]), line_[i], 2 * kChunk + 1));
            loopH_[i].want = primeAt(samples(scale * v.loopLo * fastExp2(ratioA * kWarp[kOrder[(i * 7 + 3) & 15]]), loop_[i], kChunk + 1));
            midH_[i].want = std::max(kChunk, (int)((float)lineH_[i].want * (0.18f + 0.60f * kWarp[kOrder[(i * 5 + 6) & 15]])));
        }
        for (int i = 0; i < kPairs; ++i) wanderH_[i].want = samples(wander * (0.55f + 0.45f * kWarp[(i * 5 + 2) & 15]), wander_[i], kChunk);
        wanderOn_ = wander > 0.0f;
        for (int i = 0; i < kLines; ++i)
        {
            len_[i] = (float)(lineH_[i].want + loopH_[i].want) + 0.5f * (float)wanderH_[i & 7].want;
            mean += len_[i] * (1.0f / kLines);
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 4; ++i) difH_[c][i].want = primeAt(samples(v.dif[i] * (0.45f + 0.55f * scale) * (c ? 1.043f : 1.0f), dif_[c][i], kChunk + 1));
        const float most = v.difG * (0.12f + 0.88f * std::sqrt(clamp01(s.v[kDiffusion] / 99.0f)));
        for (int i = 0; i < 4; ++i) difG_[i] = quiet(i < 2 ? most : 0.86f * most, v.dif[i] * (0.45f + 0.55f * scale));
        loopG_ = quiet(v.loopG, v.loopHi * scale);
        lateG_ = quiet(0.62f, 14.3f);

        // losses: Reverb Time is what you hear near the middle, whatever the two outer bands do
        const float fx = s.v[kXover], fh = std::max(s.v[kTimeHf], 200.0f), bassX = clampf(s.v[kBass], 0.2f, 4.0f);
        lowPole_ = fx >= kFullHz ? 1.0f : poleOf(fx);
        highPole_ = fh >= kFullHz ? 1.0f : poleOf(fh);
        const float f0 = clampf(std::sqrt(std::min(fx, 9000.0f) * std::min(fh, 9000.0f)), 700.0f, 1200.0f);
        const float cosw = fastSin(f0 / fs_ + 0.25f), sinw = fastSin(f0 / fs_);
        auto poleAt = [&](float p, float& re, float& im) { const float q = 1.0f - p, a = 1.0f - q * cosw, b = q * sinw, n = p / (a * a + b * b); re = a * n; im = -b * n; };
        float ar, ai, br, bi;
        poleAt(lowPole_, ar, ai); poleAt(highPole_, br, bi);
        const float unit = -9.96578428f * v.longer * (0.99f + 0.025f / rt) / fs_ / rt;                                 // log2 of the loss per sample
        for (int i = 0; i < kLines; ++i)                                                      // the middle gain that makes the loss at f0 exactly right
        {
            const float gl = fastExp2(unit / bassX * len_[i]), gh = fastExp2(unit * v.dieHf * len_[i]), want = fastExp2(unit * len_[i]);
            const float pr = gl * ar + gh * (1.0f - br), pi = gl * ai - gh * bi, qr = br - ar, qi = bi - ai;
            const float a = qr * qr + qi * qi, b = pr * qr + pi * qi, c = pr * pr + pi * pi - want * want, d = b * b - a * c;
            const float gm = a > 1.0e-4f && d > 0.0f ? (std::sqrt(d) - b) / a : want;
            wantLow_[i] = hold_ ? 1.0f : gl;
            wantMid_[i] = hold_ ? 1.0f : clampf(gm, gh, fastExp2(unit * 0.05f * len_[i]));
            wantHigh_[i] = hold_ ? 1.0f : gh;
        }

        // the contour
        Contour c;
        if (amb_) ambienceOf(std::min(size, 90.0f * rt), c); else contourOf(s.v[kShape], spreadAt(s.v[kSpread], size, linked), size, rt, v.onset, back, c);
        for (auto& side : tap_)                  // the same places on both sides: a sound in the middle can never lean. The all-passes before and after tell them apart
            for (int i = 0; i < kTaps; ++i)
            {
                side[i].base = std::min(std::max((int)((pre + 1000.0f * c.at[i]) * 0.001f * fs_ + 0.5f), 0), long_[0].longest());
                side[i].wantG = std::sqrt(c.power[i]) * ((0x5a36c >> i) & 1 ? -1.0f : 1.0f);
            }
        moveMs_ = v.moves ? wander : 0.0f;
        const float chunksPerSec = fs_ / (float)kChunk;
        glide_ = 1.0f - fastExp2(-1.44269504f / (0.020f * chunksPerSec));                    // 20 ms
        spinRate_ = fastExp2((s.v[kSpin] - 48.0f) * 0.125f) * 4.2f * (bent ? fastExp2(0.045f * s.v[kSpinOut]) : 1.0f) / chunksPerSec;     // Spin 48: a new place every 0.24 s
        reach_ = v.moves ? clamp01(wander / 5.0f) : 0.0f;
        if (bent && s.v[kSpinOut] > 0.5f) { reach_ = 1.0f; moveMs_ = std::max(moveMs_, 0.30f * s.v[kSpinOut]); }
        fadeRate_ = 1.0f / (0.050f * chunksPerSec);

        // levels: the whole answer to one sample has the energy of that sample, however long it rings
        const float meanSec = mean / fs_, k = 13.8155f / (set >= kInfinite ? 2.5f : rt);        // Infinite: the early sound of a normal room
        float early = 1.0f - fastExp2(-1.44269504f * k * meanSec * v.early);
        float feed = std::sqrt(std::max(1.0f - early, 0.05f) * 0.25f * k * meanSec);
        if (amb_)
        {
            const float t = clampf(s.v[kTail] / 70.0f, 0.0f, 1.82f);
            early = 0.80f; feed = std::sqrt(0.30f * 0.25f * k * meanSec) * t;
        }
        earlyG_ = std::sqrt(early);
        wantFeed_ = hold_ || !on ? 0.0f : std::min(feed, 1.1f);
        if (back > 0.0f) { earlyG_ = mixf(earlyG_, 0.80f, ease(3.0f * back)); wantFeed_ *= 1.0f - 0.75f * ease(3.0f * back); }

        // echoes: read before Predelay
        for (int i = 0; i < 4; ++i)
        {
            echo_[i].wantG = s.v[kLevLL + i] < -100.0f ? 0.0f : dbToAmp(s.v[kLevLL + i]) * 0.75f;
            echo_[i].base = samples(s.v[kDelLL + i], long_[0], 0);
        }

        // after the reverb
        hfPole_.to = s.v[kHfCut] >= kFullHz ? 1.0f : poleOf(s.v[kHfCut]);
        const float bright = clamp01(fastLog2(16000.0f / std::max(std::min(s.v[kHfCut], 16000.0f), 300.0f)) / 4.0f);
        wetTrim_ = dbToAmp(trimDb(algo) + 2.0f * bright);         // a dark reverb is a little louder, so that it is not lost
        shelf_.to = s.v[kShelf] < -100.0f ? 0.0f : dbToAmp(s.v[kShelf]);
        lowCut_.to = s.v[kLowCut] < 1.0f ? 0.0f : poleOf(s.v[kLowCut] * 0.80f);
        const float w = 0.01f * s.v[kWidth];
        side_.to = w;
        duck_ = 0.01f * s.v[kDuck];
        convert_ = 0.01f * s.v[kConvert];
        const float a = 0.25f * 0.01f * clampf(s.v[kMix], 0.0f, 100.0f);
        const bool allWet = s.v[kMix] >= 99.95f, none = s.v[kMix] <= 0.05f;
        mixDry_ = !on || none ? 1.0f : (allWet ? 0.0f : fastSin(a + 0.25f));
        mixWet_ = !on || none ? 0.0f : (allWet ? 1.0f : fastSin(a));
        dry_.to = mixDry_;
        out_.to = on ? dbToAmp(s.v[kOutput]) : 1.0f;
        if (on && std::fabs(s.v[kOutput]) < 0.01f) out_.to = 1.0f;
        opt_ = algo == RHall || algo == Ambience ? 0.0f : s.v[kDecayOpt] / 9.0f;

        // bends (all of them asleep while Bend is off)
        ring_ = bent ? 0.01f * s.v[kRing] : 0.0f;
        clockTo_ = bent ? 1.0f - 0.68f * 0.01f * s.v[kClock] : 1.0f;
        rot_ = bent && s.v[kBitRot] > 0.5f ? fastExp2(15.0f - 0.105f * s.v[kBitRot]) : 0.0f;
        solderAmt_ = bent ? 0.01f * s.v[kSolder] : 0.0f;
        const int wire = bent ? (int)(s.v[kWire] + 0.5f) : 0;
        cross_.to = wire == 1 ? 1.0f : 0.0f; hot_.to = wire == 2 ? 1.0f : 0.0f;

        if (fresh_) land();
    }
    static float trimDb(int algo) { static constexpr float k[kNumAlgos] = { -1.8f, -2.2f, -1.8f, -0.4f, -1.2f }; return k[algo]; }

    void land()                                  // the first settings after a reset: everything is there at once
    {
        for (int i = 0; i < kLines; ++i) { lineH_[i].put(lineH_[i].want); loopH_[i].put(loopH_[i].want); midH_[i].put(midH_[i].want); low_[i] = wantLow_[i]; mid_[i] = wantMid_[i]; high_[i] = wantHigh_[i]; }
        for (int i = 0; i < kPairs; ++i) wanderH_[i].put(wanderH_[i].want);
        for (auto& s : difH_) for (Head& h : s) h.put(h.want);
        for (auto& s : tap_) for (Tap& t : s) { t.h.put(t.base); t.g = t.nb = t.wantG; t.na = 0.0f; }
        for (Tap& t : echo_) { t.h.put(t.base); t.g = t.nb = t.wantG; t.na = 0.0f; }
        feedG_ = wantFeed_; earlyNow_ = earlyG_; std::memcpy(difNow_, difG_, sizeof difNow_); lateNow_ = lateG_; loopNow_ = loopG_; trimNow_ = wetTrim_;
        dry_.put(dry_.to); wet_.put(mixWet_); out_.put(out_.to); shelf_.put(shelf_.to); side_.put(side_.to); hfPole_.put(hfPole_.to); lowCut_.put(lowCut_.to); cross_.put(cross_.to); hot_.put(hot_.to);
        ringNow_ = ring_; clockRate_ = clockTo_; clockOn_ = clockTo_ < 0.999f;
        static constexpr float kE[2][2] = { { 2.31f, 5.17f }, { 2.87f, 4.43f } }, kL[2][3] = { { 3.13f, 7.61f, 12.7f }, { 4.37f, 6.29f, 14.3f } };
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < 2; ++i) earlyD_[c][i] = primeAt(samples(kE[c][i], earlyAp_[c][i]));
            for (int i = 0; i < 3; ++i) lateD_[c][i] = primeAt(samples(kL[c][i], lateAp_[c][i]));
            combH_[c].put(samples(c ? 6.9f : 5.3f, comb_[c]));
        }
        hpPole_ = 1.0f - 6.2831853f * 11.0f / fs_;
        shelf_.d = side_.d = 0.0f;
        fresh_ = false;
    }

    // ---------------------------------------------------------------------------------------------------- once every 16 samples
    void tapStep(Tap& t, float move, float rate)
    {
        const int away = std::abs(t.h.b - t.base), room = (int)(move * 0.001f * fs_) + 1;
        if (t.h.f < 1.0f)
        {
            if (away > room) t.knob = true;                                                   // a knob was turned meanwhile: get there fast
            t.h.f = std::min(1.0f, t.h.f + (t.knob ? 2.0f * fadeRate_ : t.h.df * std::max(rate, 2.0e-5f)));
        }
        else
        {
            t.h.a = t.h.b;
            if (away > room || (move > 0.0f && rate > 0.0f))
            {
                const int to = std::min(std::max(t.base + (int)(rng_.next() * move * 0.001f * fs_), 0), long_[0].longest());
                if (to != t.h.b) { t.h.b = to; t.h.f = 0.0f; t.knob = away > room; t.h.df = 0.7f + 0.6f * rng_.uni(); }
            }
        }
        t.g += (t.wantG - t.g) * glide_;
        if (std::fabs(t.wantG - t.g) < 1.0e-6f) t.g = t.wantG;
        const float f = smooth3(t.h.f), r = 1.0f - f;                                         // between a plain and an equal-power fade
        t.wa = t.na; t.wb = t.nb;
        t.na = t.g * r * (1.0f + 0.4f * f); t.nb = t.g * f * (1.0f + 0.4f * r);
        if (t.h.f == 0.0f) { t.wa = t.wb + t.wa; t.wb = 0.0f; }                               // the places were just swapped: b became a
        t.da = (t.na - t.wa) * (1.0f / kChunk); t.db = (t.nb - t.wb) * (1.0f / kChunk);
    }

    void netChunk()                              // the reverb's own clock: it runs slower under the bend Clock
    {
        for (auto& s : tap_)
            for (int i = 0; i < kTaps; ++i) tapStep(s[i], i < kOnsets ? 0.12f * moveMs_ : moveMs_, spinRate_);
        for (Tap& t : echo_) tapStep(t, 0.0f, 0.0f);
        for (Head& h : lineH_) h.step(fadeRate_);
        for (Head& h : loopH_) h.step(fadeRate_);
        for (Head& h : midH_) h.step(fadeRate_);
        for (Head& h : wanderH_) h.step(fadeRate_);
        for (auto& s : difH_) for (Head& h : s) h.step(fadeRate_);
        for (Turn& t : turn_) { t.done(); t.step(spinRate_, reach_, rng_); }
        auto glide = [this](float& y, float to) { y += (to - y) * glide_; };
        cross_.done(); hot_.done(); cross_.step(glide_); hot_.step(glide_);
        lossless_ = hold_;
        for (int i = 0; i < kLines; ++i)
        {
            glide(low_[i], wantLow_[i]); glide(mid_[i], wantMid_[i]); glide(high_[i], wantHigh_[i]);
            if (hold_)                                                                        // lands on exactly 1: nothing is lost
            {
                if (low_[i] > 0.9998f) low_[i] = 1.0f;
                if (mid_[i] > 0.9998f) mid_[i] = 1.0f;
                if (high_[i] > 0.9998f) high_[i] = 1.0f;
            }
            lossless_ = lossless_ && low_[i] == 1.0f && mid_[i] == 1.0f && high_[i] == 1.0f;
        }
        feed0_ = feedG_; early0_ = earlyNow_;
        glide(feedG_, wantFeed_); glide(earlyNow_, earlyG_);
        if (wantFeed_ == 0.0f && feedG_ < 1.0e-5f) feedG_ = 0.0f;
        feedD_ = (feedG_ - feed0_) * (1.0f / kChunk); earlyD0_ = (earlyNow_ - early0_) * (1.0f / kChunk);
        for (int i = 0; i < 4; ++i) glide(difNow_[i], difG_[i]);
        glide(lateNow_, lateG_); glide(trimNow_, wetTrim_); glide(ringNow_, ring_);
        if (ring_ == 0.0f && ringNow_ < 1.0e-4f) ringNow_ = 0.0f;

        // Decay Opt: as the reverb sinks below its loudest moment, the all-passes in the loop let go
        const float hush = opt_ > 0.0f && !hold_ ? clamp01((fastLog2((tankPeak_ + 1.0e-7f) / (tankEnv_ + 1.0e-7f)) * 6.0206f - 6.0f) / 30.0f) : 0.0f;
        easeG_ += ((1.0f - 0.75f * opt_ * hush) - easeG_) * 0.02f * glide_;
        glide(loopNow_, loopG_ * easeG_);
        tankPeak_ = std::max(tankPeak_ * (1.0f - 0.25f * kChunk / fs_), tankEnv_);

        if (solderAmt_ > 0.0f || solderLeft_ > 0) badSolder();
        if (ringNow_ > 0.0f)
        {
            for (Head& h : combH_) h.step(4.0f * fadeRate_);
            if (--ringLeft_ < 0)
            {
                ringLeft_ = (int)((0.35f + 1.3f * bend_.uni()) / std::max(spinRate_, 1.0e-5f) * 1.5f);
                static constexpr float kStuck[6] = { 3.4f, 4.6f, 5.3f, 6.9f, 9.1f, 11.7f };
                for (int c = 0; c < 2; ++c) combH_[c].want = samples(kStuck[(int)(bend_.uni() * 5.99f)] * (c ? 1.03f : 1.0f), comb_[c]);
            }
        }
    }

    void beginChunk()                            // the outside world's clock
    {
        // Duck
        duckGain_ = duck_ > 0.0f ? dbToAmp(-26.0f * duck_ * std::sqrt(clamp01(duckEnv_ * 3.0f))) : 1.0f;
        wet_.to = mixWet_ * duckGain_;
        dry_.step(glide_); wet_.step(duck_ > 0.0f ? 2.0f * glide_ : glide_); out_.step(glide_); shelf_.step(glide_); side_.step(glide_); hfPole_.step(glide_); lowCut_.step(glide_);

        ++beat_;
        if (clockTo_ < 1.0f || clockOn_)
        {
            const float wob = clockTo_ < 1.0f ? (1.0f - clockTo_) * 0.12f * fastSin((float)(beat_ % 65536u) * 0.21f * kChunk / fs_) : 0.0f;
            clockRate_ += (clockTo_ + wob - clockRate_) * 0.12f * glide_;
            const bool was = clockOn_;
            clockOn_ = clockTo_ < 1.0f || clockRate_ < 0.9995f;
            if (clockOn_ && !was) clockPos_ = 0.0;
        }
    }

    void badSolder()
    {
        if (--solderLeft_ < 0)
        {
            const bool open = solderWho_ == 0 && solderAmt_ > 0.0f;
            solderWho_ = open ? (int)(bend_.uni() * 65535.0f) & (solderAmt_ > 0.5f ? 0xffff : 0x5a5a) : 0;
            const float sec = open ? 0.02f + 0.18f * solderAmt_ * bend_.uni() : (0.05f + 0.9f * bend_.uni()) * (1.15f - solderAmt_);
            solderLeft_ = (int)(sec * fs_ / kChunk);
        }
        for (int i = 0; i < kLines; ++i)
        {
            const float to = (solderWho_ >> i) & 1 ? 1.0f - clamp01(2.0f * solderAmt_) : 1.0f;
            solder_[i] += (to - solder_[i]) * 0.35f;
            if (to == 1.0f && solder_[i] > 0.9999f) solder_[i] = 1.0f;
        }
    }

    // ---------------------------------------------------------------------------------------------------- vector helpers (n <= 16)
    static void copyFrom(const Ring& r, uint32_t w, const Head& h, int i0, float* y)
    {
        const float* b = r.at(w, h.b);
        if (h.idle()) { std::memcpy(y, b, kChunk * sizeof(float)); return; }
        const float* a = r.at(w, h.a);
        const V4 g0 = all(h.g0), gd = all(h.gd);
        V4 j = V4{ 0, 1, 2, 3 } + all((float)i0);
        for (int i = 0; i < kChunk; i += 4, j += all(4.0f)) { const V4 p = ld(a + i); st(y + i, p + (ld(b + i) - p) * (g0 + j * gd)); }
    }
    static void allpass(Ring& r, uint32_t w, const Head& h, int i0, float g, float* x, int n)
    {
        float z[kChunk], v[kChunk];
        copyFrom(r, w, h, i0, z);
        const V4 k = all(g);
        for (int i = 0; i < kChunk; i += 4) { const V4 zz = ld(z + i), vv = ld(x + i) + k * zz; st(v + i, vv); st(x + i, zz - k * vv); }
        r.write(w, v, n);
    }
    static void allpass(Ring& r, uint32_t w, int d, float g, float* x, int n)
    {
        const float* z = r.at(w, d);
        float v[kChunk];
        const V4 k = all(g);
        for (int i = 0; i < kChunk; i += 4) { const V4 zz = ld(z + i), vv = ld(x + i) + k * zz; st(v + i, vv); st(x + i, zz - k * vv); }
        r.write(w, v, n);
    }
    void readTap(const Tap& t, const Ring& r, int i0, float* y) const
    {
        if (t.wa == 0.0f && t.da == 0.0f && t.wb == 0.0f && t.db == 0.0f) return;
        const float* b = r.at(w_, t.h.b);
        const V4 idx = V4{ 0, 1, 2, 3 } + all((float)i0), four = all(4.0f);
        V4 j = idx;
        if (t.wa == 0.0f && t.da == 0.0f) { for (int i = 0; i < kChunk; i += 4, j += four) st(y + i, ld(y + i) + ld(b + i) * (all(t.wb) + j * all(t.db))); return; }
        const float* a = r.at(w_, t.h.a);
        for (int i = 0; i < kChunk; i += 4, j += four) st(y + i, ld(y + i) + ld(b + i) * (all(t.wb) + j * all(t.db)) + ld(a + i) * (all(t.wa) + j * all(t.da)));
    }

    // ---------------------------------------------------------------------------------------------------- the reverb itself
    // n samples, the first of them at place i0 of the chunk's ramps. Arrays are always 16 long; what lies behind n is never kept.
    void network(const float (&in)[2][kChunk], float (&wet)[2][kChunk], int n, int i0)
    {
        float x[2][kChunk] = {};
        for (int c = 0; c < 2; ++c)
        {
            float px = hpX_[c], py = hpY_[c];
            float qx = hp2X_[c], qy = hp2Y_[c];
            for (int i = 0; i < n; ++i)
            {
                const float u = in[c][i]; py = u - px + hpPole_ * py; px = u;
                qy = py - qx + hpPole_ * qy; qx = py; x[c][i] = qy;
            }
            hp2X_[c] = std::fabs(qx) < 1.0e-15f ? 0.0f : qx; hp2Y_[c] = std::fabs(qy) < 1.0e-15f ? 0.0f : qy;
            hpX_[c] = px; hpY_[c] = std::fabs(py) < 1.0e-15f ? 0.0f : py;
            if (convert_ > 0.0f) converter(x[c], c, n);
            for (int i = 0; i < 4; ++i) allpass(dif_[c][i], w_, difH_[c][i], i0, difNow_[i], x[c], n);
            long_[c].write(w_, x[c], n);
        }
        // contour: four buses a side
        alignas(16) float bus[8][kChunk] = {}, echo[2][kChunk] = {};
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kTaps; ++i) readTap(tap_[c][i], long_[c], i0, bus[4 * c + (i & 3)]);
        readTap(echo_[0], long_[0], i0, echo[0]); readTap(echo_[1], long_[1], i0, echo[1]);
        readTap(echo_[2], long_[1], i0, echo[0]); readTap(echo_[3], long_[0], i0, echo[1]);
        float early[2][kChunk];
        const V4 ramp = V4{ 0, 1, 2, 3 } + all((float)i0);
        V4 j = ramp;
        for (int i = 0; i < kChunk; i += 4, j += all(4.0f))
        {
            const V4 g = all(early0_) + j * all(earlyD0_);
            st(early[0] + i, g * (ld(bus[0] + i) + ld(bus[1] + i) + ld(bus[2] + i) + ld(bus[3] + i)));
            st(early[1] + i, g * (ld(bus[4] + i) + ld(bus[5] + i) + ld(bus[6] + i) + ld(bus[7] + i)));
        }
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) allpass(earlyAp_[c][i], w_, earlyD_[c][i], 0.55f, early[c], n);

        // the tank: read
        alignas(16) float v[kLines][kChunk];
        float sum[kChunk] = {};
        for (int l = 0; l < kLines; ++l)
        {
            float m[kChunk];
            copyFrom(line_[l], w_, lineH_[l], i0, v[l]);
            copyFrom(line_[l], w_, midH_[l], i0, m);
            const V4 g = all((0x9a65 >> l) & 1 ? -1.0f : 1.0f), h = all((0x3c96 >> l) & 1 ? -1.0f : 1.0f);
            for (int i = 0; i < kChunk; i += 4) st(sum + i, ld(sum + i) + g * ld(v[l] + i) + h * ld(m + i));
        }
        losses(v, n);
        if (solderAmt_ > 0.0f || solderLeft_ > 0) for (int l = 0; l < kLines; ++l) { const V4 g = all(solder_[l]); for (int i = 0; i < kChunk; i += 4) st(v[l] + i, ld(v[l] + i) * g); }
        // turn, delay one, turn again
        for (int p = 0; p < kPairs; ++p)
        {
            float* a = v[p]; float* b = v[p + kPairs];
            turn(turn_[2 * p], a, b, ramp);
            wander_[p].write(w_, b, n);
            if (wanderOn_ || !wanderH_[p].idle() || wanderH_[p].b > kChunk)
            {
                copyFrom(wander_[p], w_, wanderH_[p], i0, b);
                turn(turn_[2 * p + 1], a, b, ramp);
            }
            else copyFrom(wander_[p], w_, wanderH_[p], i0, b);
        }
        hadamard(v);
        // feed, all-pass, write
        static constexpr int kIn[kLines] = { 0, 4, 1, 5, 2, 6, 3, 7, 5, 1, 4, 0, 7, 3, 6, 2 };
        for (int l = 0; l < kLines; ++l)
        {
            const float* b = bus[kIn[l]];
            const float sg = (0x6d32 >> l) & 1 ? -0.70710678f : 0.70710678f;                  // each bus feeds two lines
            j = ramp;
            for (int i = 0; i < kChunk; i += 4, j += all(4.0f)) st(v[l] + i, ld(v[l] + i) + ld(b + i) * (all(sg * feed0_) + j * all(sg * feedD_)));
            allpass(loop_[l], w_, loopH_[l], i0, loopNow_, v[l], n);
            if (rot_ > 0.0f || hot_.next > 0.0f || hot_.y > 0.0f) damage(v[l], n, i0);
            for (int i = 0; i < n; ++i) if (!(std::fabs(v[l][i]) < 2.0f)) v[l][i] = gcd::softClip(gcd::finite(v[l][i]), 4.0f);          // never reached by music
            line_[l].write(w_, v[l], n);
        }
        // what the tank sounds like: one sum, then two different chains of all-passes, so neither side can lean
        for (int i = 0; i < n; ++i) tankEnv_ += (sum[i] * sum[i] - tankEnv_) * (8.0f / fs_);
        float late[2][kChunk];
        std::memcpy(late[0], sum, sizeof sum); std::memcpy(late[1], sum, sizeof sum);
        if (ringNow_ > 0.0f) for (int c = 0; c < 2; ++c) stuck(late[c], c, n, i0);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 3; ++i) allpass(lateAp_[c][i], w_, lateD_[c][i], lateNow_, late[c], n);
        const V4 t = all(trimNow_);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kChunk; i += 4) st(wet[c] + i, t * (ld(early[c] + i) + ld(late[c] + i) + ld(echo[c] + i)));
        if (cross_.y > 0.0f || cross_.next > 0.0f)                                            // Cross: the hall answers from the other side, one side upside down
            for (int i = 0; i < n; ++i) { const float a = wet[0][i], b = wet[1][i], x1 = cross_.at(i0 + i); wet[0][i] = a + x1 * (b - a); wet[1][i] = b + x1 * (-a - b); }
    }

    void losses(float (&v)[kLines][kChunk], int n)               // three bands, four lines at a time
    {
        const V4 pl = all(lowPole_), ph = all(highPole_);
        for (int g = 0; g < kLines; g += 4)
        {
            V4 lo = ld(low_ + g), mi = ld(mid_ + g), hi = ld(high_ + g), a = ld(s1_ + g), b = ld(s2_ + g);
            const V4 dl = lo - mi, dm = mi - hi;
            for (int i = 0; i < n; i += 4)
            {
                const V4 r0 = ld(v[g] + i), r1 = ld(v[g + 1] + i), r2 = ld(v[g + 2] + i), r3 = ld(v[g + 3] + i);
                const V4 t0 = __builtin_shufflevector(r0, r1, 0, 4, 1, 5), t1 = __builtin_shufflevector(r2, r3, 0, 4, 1, 5);
                const V4 t2 = __builtin_shufflevector(r0, r1, 2, 6, 3, 7), t3 = __builtin_shufflevector(r2, r3, 2, 6, 3, 7);
                V4 c[4] = { __builtin_shufflevector(t0, t1, 0, 1, 4, 5), __builtin_shufflevector(t0, t1, 2, 3, 6, 7),
                            __builtin_shufflevector(t2, t3, 0, 1, 4, 5), __builtin_shufflevector(t2, t3, 2, 3, 6, 7) };
                for (int k = 0; k < 4 && i + k < n; ++k)
                {
                    a += pl * (c[k] - a); b += ph * (c[k] - b);
                    c[k] = lossless_ ? c[k] : dl * a + dm * b + hi * c[k];
                }
                const V4 u0 = __builtin_shufflevector(c[0], c[1], 0, 4, 1, 5), u1 = __builtin_shufflevector(c[2], c[3], 0, 4, 1, 5);
                const V4 u2 = __builtin_shufflevector(c[0], c[1], 2, 6, 3, 7), u3 = __builtin_shufflevector(c[2], c[3], 2, 6, 3, 7);
                st(v[g] + i, __builtin_shufflevector(u0, u1, 0, 1, 4, 5)); st(v[g + 1] + i, __builtin_shufflevector(u0, u1, 2, 3, 6, 7));
                st(v[g + 2] + i, __builtin_shufflevector(u2, u3, 0, 1, 4, 5)); st(v[g + 3] + i, __builtin_shufflevector(u2, u3, 2, 3, 6, 7));
            }
            st(s1_ + g, a); st(s2_ + g, b);
        }
        for (int l = 0; l < kLines; ++l) { if (std::fabs(s1_[l]) < 1.0e-18f) s1_[l] = 0.0f; if (std::fabs(s2_[l]) < 1.0e-18f) s2_[l] = 0.0f; }
    }
    static void turn(const Turn& t, float* a, float* b, V4 j)
    {
        const V4 c0 = all(t.c0), s0 = all(t.s0), dc = all(t.dc), ds = all(t.ds);
        for (int i = 0; i < kChunk; i += 4, j += all(4.0f))
        {
            const V4 c = c0 + j * dc, s = s0 + j * ds, x = ld(a + i), y = ld(b + i);
            st(a + i, c * x + s * y); st(b + i, c * y - s * x);
        }
    }
    static void hadamard(float (&v)[kLines][kChunk])
    {
        const V4 q = all(0.25f);
        for (int i = 0; i < kChunk; i += 4)
        {
            V4 x[kLines];
            for (int l = 0; l < kLines; ++l) x[l] = ld(v[l] + i);
            for (int h = 1; h < kLines; h <<= 1)
                for (int k = 0; k < kLines; k += 2 * h)
                    for (int l = k; l < k + h; ++l) { const V4 a = x[l], b = x[l + h]; x[l] = a + b; x[l + h] = a - b; }
            for (int l = 0; l < kLines; ++l) st(v[l] + i, x[l] * q);
        }
    }

    void converter(float* x, int c, int n)       // an early converter: a gentle clip, a softer top, short words
    {
        const float d = 1.0f + 1.6f * convert_, q = fastExp2(16.0f - 6.0f * convert_), iq = 1.0f / q, p = 1.0f - 0.42f * convert_;
        for (int i = 0; i < n; ++i)
        {
            const float y = x[i] * d, s = y / std::sqrt(1.0f + 0.30f * y * y) * (1.0f / d);
            conv_[c] += p * (s - conv_[c]);
            x[i] = (float)(int)(conv_[c] * q) * iq;                                           // towards zero: silence stays silence
        }
    }
    void damage(float* x, int n, int i0) const           // Bit Rot: short words in the loop. Hot: the loop is driven
    {
        if (hot_.next > 0.0f || hot_.y > 0.0f) for (int i = 0; i < n; ++i) { const float y = 9.0f * x[i]; x[i] += hot_.at(i0 + i) * (y / std::sqrt(1.0f + y * y) * (1.0f / 9.0f) - x[i]); }
        if (rot_ > 0.0f) { const float iq = 1.0f / rot_; for (int i = 0; i < n; ++i) x[i] = (float)(int)(clampf(x[i], -4.0f, 4.0f) * rot_) * iq; }
    }
    void stuck(float* x, int c, int n, int i0)           // Ring: a tap that hangs in one place and sings
    {
        const float g = 0.80f + 0.17f * ringNow_, in = std::sqrt(1.0f - g * g) * 1.1f, m = ringNow_;
        float z[kChunk], y[kChunk];
        copyFrom(comb_[c], w_, combH_[c], i0, z);
        for (int i = 0; i < n; ++i) { y[i] = in * x[i] + g * z[i]; x[i] += m * (y[i] - x[i]); }
        comb_[c].write(w_, y, n);
    }
    // Clock: the whole reverb runs on a slower clock. Fewer samples a second go round: the room grows.
    void sagging(const float (&x)[2][kChunk], float (&wet)[2][kChunk], int n)
    {
        float a[2][kChunk] = {}, b[2][kChunk] = {}, f[kChunk];
        int which[kChunk], got = 0;
        const float r = clampf(clockRate_, 0.2f, 1.0f);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < 2; ++c) clockIn_[c] += 0.9f * r * (x[c][i] - clockIn_[c]);
            clockPos_ += (double)r;
            if (clockPos_ >= 1.0) { clockPos_ -= 1.0; a[0][got] = clockIn_[0]; a[1][got] = clockIn_[1]; ++got; }
            f[i] = std::min(1.0f, 1.6f * (float)clockPos_); which[i] = got;
        }
        if (got > 0) run(a, b, got);
        for (int c = 0; c < 2; ++c)
        {
            float past[kChunk + 2];
            past[0] = clockA_[c]; past[1] = clockB_[c];
            std::memcpy(past + 2, b[c], (size_t)got * sizeof(float));
            for (int i = 0; i < n; ++i) wet[c][i] = past[which[i]] + (past[which[i] + 1] - past[which[i]]) * f[i];
            clockA_[c] = past[got]; clockB_[c] = past[got + 1];
        }
    }
    void run(const float (&x)[2][kChunk], float (&wet)[2][kChunk], int n)
    {
        for (int at = 0; at < n;)
        {
            if (net_ == 0) netChunk();
            const int m = std::min(n - at, kChunk - net_);
            if (at == 0 && m == n) network(x, wet, n, net_);
            else
            {
                float a[2][kChunk] = {}, b[2][kChunk] = {};
                for (int c = 0; c < 2; ++c) std::memcpy(a[c], x[c] + at, (size_t)m * sizeof(float));
                network(a, b, m, net_);
                for (int c = 0; c < 2; ++c) std::memcpy(wet[c] + at, b[c], (size_t)m * sizeof(float));
            }
            w_ += (uint32_t)m; at += m; net_ = (net_ + m) % kChunk;
        }
    }

    // ---------------------------------------------------------------------------------------------------- after the reverb
    void finishing(const float (&x)[2][kChunk], float (&wet)[2][kChunk], int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float p = std::max(std::fabs(x[0][i]), std::fabs(x[1][i]));
            duckEnv_ += (p - duckEnv_) * (p > duckEnv_ ? 250.0f : 5.0f) / fs_;
        }
        for (int c = 0; c < 2; ++c)
        {
            float z = hf_[c], a = lc1_[c], b = lc2_[c];
            for (int i = 0; i < n; ++i)
            {
                const float lc = lowCut_.at(phase_ + i);
                z += hfPole_.at(phase_ + i) * (wet[c][i] - z);
                float y = z + shelf_.at(phase_ + i) * (wet[c][i] - z);
                a += lc * (y - a); y -= a;
                b += lc * (y - b); y -= b;
                wet[c][i] = y;
            }
            hf_[c] = std::fabs(z) < 1.0e-18f ? 0.0f : z; lc1_[c] = std::fabs(a) < 1.0e-18f ? 0.0f : a; lc2_[c] = std::fabs(b) < 1.0e-18f ? 0.0f : b;
        }
        if (side_.y != 1.0f || side_.next != 1.0f)
            for (int i = 0; i < n; ++i)
            {
                const float w = side_.at(phase_ + i), q = sideOf(w), m = 0.5f * (wet[0][i] + wet[1][i]) * q, s = 0.5f * (wet[0][i] - wet[1][i]) * w * q;
                wet[0][i] = m + s; wet[1][i] = m - s;
            }
    }
    static float sideOf(float w) { return 1.0f / std::sqrt(0.5f + 0.5f * w * w); }

    std::vector<float> mem_;
    Ring long_[2], line_[kLines], loop_[kLines], wander_[kPairs], dif_[2][4], earlyAp_[2][2], lateAp_[2][3], comb_[2];
    Head lineH_[kLines], loopH_[kLines], midH_[kLines], wanderH_[kPairs], difH_[2][4], combH_[2];
    int earlyD_[2][2] = {}, lateD_[2][3] = {};
    Tap tap_[2][kTaps], echo_[4];
    Turn turn_[2 * kPairs];
    alignas(16) float s1_[kLines] = {}, s2_[kLines] = {}, low_[kLines] = {}, mid_[kLines] = {}, high_[kLines] = {};
    float wantLow_[kLines] = {}, wantMid_[kLines] = {}, wantHigh_[kLines] = {}, len_[kLines] = {}, solder_[kLines] = {};
    Ramp dry_, wet_, out_, shelf_, side_, hfPole_, lowCut_, cross_, hot_;
    Settings last_ = {};
    Screen screen_;
    Rng rng_{ 1u }, bend_{ 2u };                 // the bends have dice of their own
    uint32_t w_ = 0, beat_ = 0;
    int phase_ = 0, net_ = 0, solderLeft_ = 0, solderWho_ = 0, ringLeft_ = 0;
    bool fresh_ = true, hold_ = false, lossless_ = false, dirty_ = false, amb_ = false, wanderOn_ = false, clockOn_ = false;
    float fs_ = 48000.0f, lastPre_ = -1.0f, glide_ = 0.02f;
    float lowPole_ = 1, highPole_ = 1, hpPole_ = 1, convert_ = 0;
    float difG_[4] = {}, difNow_[4] = {}, lateG_ = 0, lateNow_ = 0, loopG_ = 0, loopNow_ = 0, earlyG_ = 0, earlyNow_ = 0, early0_ = 0, earlyD0_ = 0, wantFeed_ = 0, feedG_ = 0, feed0_ = 0, feedD_ = 0, wetTrim_ = 1, trimNow_ = 1;
    float moveMs_ = 0, spinRate_ = 0, reach_ = 0, fadeRate_ = 0.01f, opt_ = 0, easeG_ = 1, tankEnv_ = 0, tankPeak_ = 0, mixDry_ = 1, mixWet_ = 0, duck_ = 0, duckEnv_ = 0, duckGain_ = 1;
    float ring_ = 0, ringNow_ = 0, rot_ = 0, solderAmt_ = 0, clockTo_ = 1, clockRate_ = 1;
    double clockPos_ = 0;
    float hpX_[2] = {}, hp2X_[2] = {}, hp2Y_[2] = {}, hpY_[2] = {}, conv_[2] = {}, hf_[2] = {}, lc1_[2] = {}, lc2_[2] = {}, clockIn_[2] = {}, clockA_[2] = {}, clockB_[2] = {};
};

}  // namespace hz
#endif
