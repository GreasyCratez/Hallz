// hz_params.h - Hallz: the parameter list, every slider's range and text, and the programs.
//
// SPDX-License-Identifier: MIT
//
// The order is permanent once the plugin is released: append, never insert.
//   0       Output     (the MPC nudges parameter 0 on every load: harmless)
//   1..27   the controls of the original's reverb programs
//   28..33  ours
//   34..41  BENT       seven circuit bends and their switch
//   42..    read-only display values (envelope picture, meters); nothing in the sound reads them
//
// Every slider is a plain 0..1 parameter with a fixed number of steps; valueAt() gives the real value of a step and textOf() what the
// red window shows. Reverb Time, Spread and Wander follow Size, as on the original: the window shows what you get.
#ifndef HZ_PARAMS_H
#define HZ_PARAMS_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace hz {

enum : int
{
    kOutput = 0, kAlgo, kTime, kShape, kSpread, kSize, kHfCut, kPredelay, kBass, kXover, kTimeHf, kDiffusion, kDecayOpt, kLink, kMix, kSpin, kWander,
    kShelf, kLevLL, kLevRR, kLevRL, kLevLR, kDelLL, kDelRR, kDelRL, kDelLR, kTail, kEngage,
    kHold, kLowCut, kDuck, kWidth, kSync, kConvert,
    kRing, kSpinOut, kBackward, kClock, kBitRot, kSolder, kWire, kBend,
    kNumUser,                                   // 42
    kEnv0 = kNumUser,                           // 48 bars: the reverb's loudness over its first second
    kMeterL = kEnv0 + 48, kMeterR,
    kNumParams
};
enum : int { RHall = 0, Hall, Room, Plate, Ambience, kNumAlgos };
constexpr int kBars = 48, kBarRows = 16, kLeds = 8;
constexpr float kInfinite = 1.0e6f;             // Reverb Time at the top of its travel
constexpr float kFullHz = 1.0e6f;               // a filter that is out of the way
constexpr float kOffDb = -200.0f;
constexpr float kMaxSize = 38.0f;               // Reverb Time and Spread mean what they say at this size

enum class Fmt { Db, OffDb, FullDb, Time, Count, Ms, SpreadMs, WanderMs, Metres, Freq, LowCut, Mult, Pct, Off, Sync };
struct Control { const char* id; const char* name; float def; int steps; Fmt fmt; float lo, hi; };
constexpr Control kCtl[] = {                    // def = the real value; the constructor turns it into a place on the slider
    { "output",    "Output",      0,     61,  Fmt::Db,       -24, 6 },
    { "rt",        "Reverb Time", 2.1f,  201, Fmt::Time,     0.1f, 66 },
    { "shape",     "Shape",       120,   256, Fmt::Count,    0, 255 },
    { "spread",    "Spread",      158,   256, Fmt::SpreadMs, 0, 255 },
    { "size",      "Size",        38,    39,  Fmt::Metres,   1, 39 },
    { "hfc",       "HF Cutoff",   5600,  101, Fmt::Freq,     120, 21180 },
    { "predelay",  "Predelay",    0,     301, Fmt::Ms,       0, 1500 },
    { "bass",      "Bass Mult",   1.2f,  61,  Fmt::Mult,     0.2f, 4 },
    { "xover",     "Crossover",   493,   101, Fmt::Freq,     120, 21180 },
    { "rthf",      "RT HF Cut",   3600,  101, Fmt::Freq,     493, 21180 },
    { "diffusion", "Diffusion",   65,    100, Fmt::Count,    0, 99 },
    { "dopt",      "Decay Opt",   7,     10,  Fmt::Count,    0, 9 },
    { "mix",       "Mix",         30,    101, Fmt::Pct,      0, 100 },
    { "spin",      "Spin",        43,    49,  Fmt::Count,    0, 48 },
    { "wander",    "Wander",      10,    101, Fmt::WanderMs, 0, 25 },
    { "shelf",     "Shelf",       kOffDb, 74, Fmt::OffDb,    -36, 0 },
    { "e_ll",      "Echo L>L",    kOffDb, 62, Fmt::FullDb,   -30, 0 },
    { "e_rr",      "Echo R>R",    kOffDb, 62, Fmt::FullDb,   -30, 0 },
    { "e_rl",      "Echo R>L",    kOffDb, 62, Fmt::FullDb,   -30, 0 },
    { "e_lr",      "Echo L>R",    kOffDb, 62, Fmt::FullDb,   -30, 0 },
    { "t_ll",      "Delay L>L",   14,    301, Fmt::Ms,       0, 1000 },
    { "t_rr",      "Delay R>R",   20,    301, Fmt::Ms,       0, 1000 },
    { "t_rl",      "Delay R>L",   40,    301, Fmt::Ms,       0, 1000 },
    { "t_lr",      "Delay L>R",   48,    301, Fmt::Ms,       0, 1000 },
    { "tail",      "Tail Level",  70,    128, Fmt::Count,    0, 127 },
    { "lowcut",    "Low Cut",     0,     61,  Fmt::LowCut,   20, 600 },
    { "duck",      "Duck",        0,     101, Fmt::Off,      0, 100 },
    { "width",     "Width",       100,   151, Fmt::Pct,      0, 150 },
    { "sync",      "Sync",        0,     14,  Fmt::Sync,     0, 13 },
    { "convert",   "Convert",     0,     101, Fmt::Off,      0, 100 },
    { "b_ring",    "Ring",        0,     101, Fmt::Off,      0, 100 },
    { "b_spin",    "Spin Out",    0,     101, Fmt::Off,      0, 100 },
    { "b_back",    "Backward",    0,     101, Fmt::Off,      0, 100 },
    { "b_clock",   "Clock",       0,     101, Fmt::Off,      0, 100 },
    { "b_rot",     "Bit Rot",     0,     101, Fmt::Off,      0, 100 },
    { "b_solder",  "Solder",      0,     101, Fmt::Off,      0, 100 },
};
constexpr int kNumCtl = (int)(sizeof kCtl / sizeof kCtl[0]);
inline int controlOf(int p)                     // row of kCtl, -1 for a list or a switch
{
    if (p == kOutput) return 0;
    if (p >= kTime && p <= kDecayOpt) return p - 1;
    if (p >= kMix && p <= kTail) return p - 2;
    if (p >= kLowCut && p <= kConvert) return p - 4;
    if (p >= kRing && p <= kSolder) return p - 4;
    return -1;
}

// Predelay in note values: beats
struct Note { const char* name; float beats; };
constexpr Note kNotes[14] = { { "Off", 0 }, { "1/64", 0.0625f }, { "1/32T", 0.0833333f }, { "1/32", 0.125f }, { "1/16T", 0.1666667f }, { "1/32D", 0.1875f }, { "1/16", 0.25f },
                              { "1/8T", 0.3333333f }, { "1/16D", 0.375f }, { "1/8", 0.5f }, { "1/4T", 0.6666667f }, { "1/8D", 0.75f }, { "1/4", 1.0f }, { "1/4D", 1.5f } };

inline float valueAt(const Control& c, int step)
{
    const int last = c.steps - 1;
    const float t = (float)step / (float)last;
    switch (c.fmt)
    {
        case Fmt::Time: return step >= last ? kInfinite : c.lo * std::pow(c.hi / c.lo, (float)step / (float)(last - 1));
        case Fmt::Freq: return step >= last ? kFullHz : c.lo * std::pow(c.hi / c.lo, (float)step / (float)(last - 1));
        case Fmt::LowCut: return step == 0 ? 0.0f : c.lo * std::pow(c.hi / c.lo, (float)(step - 1) / (float)(last - 1));
        case Fmt::OffDb: case Fmt::FullDb: return step == 0 ? kOffDb : c.lo + (c.hi - c.lo) * (float)(step - 1) / (float)(last - 1);
        case Fmt::Ms: return c.hi * (std::exp(4.6f * t) - 1.0f) / (std::exp(4.6f) - 1.0f);       // fine at the low end
        case Fmt::WanderMs: return c.hi * t * t;
        case Fmt::Mult: { const float v = c.lo * std::pow(c.hi / c.lo, t); return std::fabs(v - 1.0f) < 0.03f ? 1.0f : v; }
        default: return c.lo + (c.hi - c.lo) * t;
    }
}
inline int stepOf(const Control& c, float v)    // the nearest step to a real value
{
    int best = 0;
    float d = 1.0e30f;
    for (int i = 0; i < c.steps; ++i) { const float e = std::fabs(valueAt(c, i) - v); if (e < d) { d = e; best = i; } }
    return best;
}
inline float clamp01(float x) { return x > 0.0f ? (x < 1.0f ? x : 1.0f) : 0.0f; }
inline int stepAt(const Control& c, float place) { return (int)(clamp01(place) * (float)(c.steps - 1) + 0.5f); }

// ---- what Size does to the others (the manual: Reverb Time and Spread "vary linearly with the setting of SIZE") -------------------
inline float timeAt(float set, float size, bool linked) { return set >= kInfinite ? kInfinite : std::max(set * (linked ? size / kMaxSize : 1.0f), 0.05f); }
inline float spreadAt(float set, float size, bool linked) { return linked ? set * size / kMaxSize : set; }
inline float wanderAt(float set, float size) { return set * std::min(1.0f, size / 25.0f); }

inline std::string msText(float v)
{
    char b[24];
    if (v < 0.05f) return "0 ms";
    if (v < 9.95f) std::snprintf(b, sizeof b, "%.1f ms", (double)v);
    else if (v < 999.5f) std::snprintf(b, sizeof b, "%.0f ms", (double)v);
    else std::snprintf(b, sizeof b, "%.2f s", (double)v * 0.001);
    return b;
}
inline std::string textOf(const Control& c, float v, float size, bool linked)
{
    char b[24];
    switch (c.fmt)
    {
        case Fmt::Db: if (std::fabs(v) < 0.05f) return "0.0 dB"; std::snprintf(b, sizeof b, "%+.1f dB", (double)v); return b;
        case Fmt::OffDb: if (v < -100.0f) return "Off"; std::snprintf(b, sizeof b, "%.1f dB", (double)v + 0.0); return b;
        case Fmt::FullDb: if (v < -100.0f) return "Off"; if (v > -0.05f) return "Full"; std::snprintf(b, sizeof b, "%.1f dB", (double)v); return b;
        case Fmt::Time:
        {
            if (v >= kInfinite) return "Infinite";
            const float t = timeAt(v, size, linked);
            std::snprintf(b, sizeof b, t < 9.995f ? "%.2f s" : "%.1f s", (double)t);
            return b;
        }
        case Fmt::Count: std::snprintf(b, sizeof b, "%d", (int)std::lround(v)); return b;
        case Fmt::Ms: return msText(v);
        case Fmt::SpreadMs: std::snprintf(b, sizeof b, "%.0f ms", (double)spreadAt(v, size, linked)); return b;
        case Fmt::WanderMs: { const float w = wanderAt(v, size); if (w < 0.005f) return "Still"; std::snprintf(b, sizeof b, w < 0.995f ? "%.2f ms" : "%.1f ms", (double)w); return b; }
        case Fmt::Metres: std::snprintf(b, sizeof b, "%.0f m", (double)v); return b;
        case Fmt::Freq:
            if (v >= kFullHz) return "Full";
            if (v < 999.5f) std::snprintf(b, sizeof b, "%.0f Hz", (double)v);
            else std::snprintf(b, sizeof b, v < 9995.0f ? "%.2f kHz" : "%.1f kHz", (double)v * 0.001);
            return b;
        case Fmt::LowCut: if (v < 1.0f) return "Off"; std::snprintf(b, sizeof b, "%.0f Hz", (double)v); return b;
        case Fmt::Mult: std::snprintf(b, sizeof b, "x%.2f", (double)v); return b;
        case Fmt::Pct: std::snprintf(b, sizeof b, "%.0f %%", (double)v); return b;
        case Fmt::Off: if (v < 0.5f) return "Off"; std::snprintf(b, sizeof b, "%.0f %%", (double)v); return b;
        case Fmt::Sync: return kNotes[std::min(std::max((int)std::lround(v), 0), 13)].name;
    }
    return "";
}

// ---- programs: real values. RT and SPR are what you get at the program's size (as in the maker's tables), not the slider's own -----
struct Echo { float ll, rr, rl, lr, tll, trr, trl, tlr; };
constexpr Echo kNoEcho = { kOffDb, kOffDb, kOffDb, kOffDb, 14, 20, 40, 48 };
struct Prog
{
    const char* name;
    int algo;
    float rt, shape, spread, size, hfc, pre, bass, xover, rthf, dif, dopt, mix, spin, wander;
    Echo e;
    float shelf, tail, lowcut, duck, width, sync, convert, output;
    int link;                                    // 0 = Reverb (Size leads), 1 = Effects
    float ring, spinout, back, clock, rot, solder; int wire, bend;
};
#define HZ_STILL 0, 0, 0, 0, 0, 0, 0, 0
constexpr float F_ = kFullHz, X_ = kOffDb;
constexpr Prog kProgs[] = {
    //                                 RT    SHP  SPR  SIZ HFC    PDL  BAS   XOV    RTC    DIF DCO MIX SPN WAN   echoes                                    shelf tail lowc duck wid sync conv out link
    { "Init",              RHall,    2.1f,  120, 158, 38, 5600,   0,  1.2f, 493,   3600,  65, 7, 30, 43, 10,   kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Large Hall",        Hall,     2.19f, 126, 179, 37, 2862,  24,  1.2f, 752,   4186,  99, 7, 32, 40, 8,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Hall With A Stage", RHall,    2.61f, 120, 158, 38, 3402,   0,  1.2f, 493,   3591,  65, 0, 34, 43, 10,   { -8, -8, -7, -7, 14, 20, 40, 48 },        X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Medium Hall",       RHall,    2.06f, 120, 127, 30, 3402,   0,  1.2f, 493,   3591,  68, 0, 32, 43, 10,   kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Small Hall",        RHall,    1.12f,  92,  51, 25, 4611,   0,  1.0f, 493,   3591,  65, 0, 34, 43, 10,   kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Big Church",        RHall,    4.07f,  82, 228, 39, 2523,  36,  1.5f, 885,   2862,  70, 0, 36, 43, 10,   kNoEcho,                                   X_,   70, 0,   0,  110, 0, 0,  0, 0, HZ_STILL },
    { "Stone Chapel",      Hall,     2.42f,  65, 106, 31, 3402,   0,  1.0f, 752,   3591,  70, 7, 34, 40, 8,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Jazz Night",        RHall,    1.32f,  34, 103, 24, 12788,  0,  1.2f, 752,   5538,  98, 0, 26, 38, 6.8f, kNoEcho,                                   X_,   70, 80,  0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Music Club",        Room,     1.03f,  40,  55, 25, 7181,   0,  1.0f, 752,   3784,  78, 7, 30, 40, 6,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Lecture Room",      Room,     0.70f,  52,  82, 19, 6593,   0,  1.0f, 752,   3784,  65, 7, 32, 40, 6,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Living Room",       Room,     0.31f,  16,   0, 10, 7181,   0,  1.0f, 752,   3784,  60, 6, 36, 40, 4,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Wood Room",         Room,     1.33f,  73,  34, 23, 8513,   0,  0.8f, 1158,  5538,  82, 7, 30, 40, 6,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Echo Chamber",      RHall,    0.90f,   3,   0, 21, 7181,  10,  1.0f, 1158,  5538,  99, 0, 32, 43, 3,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Vocal Plate",       Plate,    2.00f,   0,   0, 20, 8513,   0,  0.6f, 752,   F_,    97, 0, 26, 40, 4,    { -8, -9, X_, X_, 14, 18, 40, 48 },        X_,   70, 140, 30, 100, 0, 0,  0, 0, HZ_STILL },
    { "Snare Plate",       Plate,    1.84f,   1,   0, 16, F_,    60,  0.6f, 120,   F_,    95, 0, 28, 40, 4,    { -9, -12, X_, X_, 110, 152, 40, 48 },     X_,   70, 180, 0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Fat Plate",         Plate,    1.98f,  97, 130, 34, 9278,   2,  1.0f, 1586,  21180, 75, 0, 30, 40, 4,    { -6, -9, X_, X_, 30, 30, 40, 48 },        X_,   70, 0,   0,  100, 0, 20, 0, 0, HZ_STILL },
    { "Brick Wall",        Hall,     0.24f,   0, 254, 26, 10591,  0,  1.5f, 1886,  F_,    88, 7, 45, 40, 6,    kNoEcho,                                   X_,   70, 0,   0,  120, 0, 20, 0, 1, HZ_STILL },
    { "Inside Out",        Hall,     0.80f, 243, 200, 20, 10591, 22,  1.2f, 752,   4611,  99, 7, 45, 40, 6,    { -14, -14, X_, X_, 20, 22, 40, 48 },      X_,   70, 60,  0,  110, 0, 0,  0, 1, HZ_STILL },
    { "Big Bottom Toms",   Hall,     0.89f,  66, 210, 31, 11084,  0,  4.0f, 243,   F_,    88, 7, 34, 40, 6,    kNoEcho,                                   X_,   70, 0,   0,  100, 0, 0,  0, 1, HZ_STILL },
    { "Parking Garage",    RHall,    5.33f, 149, 248, 39, 7181,  24,  1.0f, 752,   5538,  98, 0, 32, 34, 9,    { -8, -8, -12, -12, 22, 16, 40, 48 },      X_,   70, 90,  25, 110, 0, 0,  0, 0, HZ_STILL },
    { "Chorus Room",       RHall,    0.25f, 255,  12,  3, F_,    16,  1.5f, 2198,  F_,     5, 0, 44, 48, 6,    { -6, -6, X_, X_, 22, 12, 40, 48 },        X_,   70, 0,   0,  130, 0, 0,  0, 0, HZ_STILL },
    { "Drum Ambience",     Ambience, 0.35f,  40,  40, 20, 6315,   0,  1.0f, 493,   4620,  51, 0, 42, 33, 7,    kNoEcho,                                   X_,   29, 0,   0,  110, 0, 10, 0, 0, HZ_STILL },
    { "Voice In A Room",   Ambience, 0.69f,  40,  40, 10, 5000,   0,  1.0f, 493,   4620,  88, 0, 38, 16, 2,    kNoEcho,                                   X_,   48, 90,  0,  100, 0, 0,  0, 0, HZ_STILL },
    { "Endless Pad",       RHall,    34.0f, 101, 246, 39, 4611,   0,  1.2f, 243,   6315,  51, 0, 40, 44, 19,   kNoEcho,                                   -18,  70, 120, 35, 120, 0, 0,  0, 1, HZ_STILL },
    //                                                                                                                                                                                              Ring Spin Back Clck Rot Sold Wire Bend
    { "Bent: Stuck Tap",   RHall,    2.0f,  100, 140, 32, 7000,   0,  1.0f, 493,   6000,  60, 0, 30, 43, 10,   kNoEcho,                                   X_,   70, 60,  0,  110, 0, 20, 0, 0, 62, 20, 0,  0,  0,  0,  0, 1 },
    { "Bent: Backwards Hall", RHall, 1.6f,  120, 200, 36, 7000,   0,  1.0f, 493,   6000,  80, 0, 45, 43, 10,   kNoEcho,                                   X_,   70, 60,  0,  120, 0, 0,  0, 0, 0,  0,  85, 0,  0,  0,  1, 1 },
    { "Bent: Dying Clock", Hall,     3.2f,  110, 180, 37, 9000,   0,  1.2f, 493,   6000,  80, 7, 40, 40, 8,    kNoEcho,                                   X_,   70, 40,  0,  110, 0, 40, 0, 0, 0,  0,  0,  60, 55, 0,  0, 1 },
    { "Bent: Bad Solder",  Plate,    2.6f,    0,   0, 22, F_,     0,  0.8f, 493,   F_,    95, 0, 38, 40, 4,    kNoEcho,                                   X_,   70, 90,  0,  120, 0, 30, 0, 0, 0,  55, 0,  0,  0,  70, 2, 1 },
};
#undef HZ_STILL
constexpr int kNumProgs = (int)(sizeof kProgs / sizeof kProgs[0]);

// A program as slider places 0..1 (lists: the item number, switches: 0 / 1), in parameter order.
inline void placesOf(const Prog& p, float* v)
{
    const bool linked = p.link == 0;
    float r[kNumUser] = {};
    r[kOutput] = p.output; r[kAlgo] = (float)p.algo;
    r[kTime] = p.rt >= kInfinite ? kInfinite : p.rt * (linked ? kMaxSize / p.size : 1.0f);
    r[kShape] = p.shape; r[kSpread] = p.spread * (linked ? kMaxSize / p.size : 1.0f); r[kSize] = p.size;
    r[kHfCut] = p.hfc; r[kPredelay] = p.pre; r[kBass] = p.bass; r[kXover] = p.xover; r[kTimeHf] = p.rthf; r[kDiffusion] = p.dif; r[kDecayOpt] = p.dopt;
    r[kLink] = (float)p.link; r[kMix] = p.mix; r[kSpin] = p.spin; r[kWander] = p.wander / std::min(1.0f, p.size / 25.0f); r[kShelf] = p.shelf;
    r[kLevLL] = p.e.ll; r[kLevRR] = p.e.rr; r[kLevRL] = p.e.rl; r[kLevLR] = p.e.lr;
    r[kDelLL] = p.e.tll; r[kDelRR] = p.e.trr; r[kDelRL] = p.e.trl; r[kDelLR] = p.e.tlr;
    r[kTail] = p.tail; r[kEngage] = 1.0f; r[kHold] = 0.0f; r[kLowCut] = p.lowcut; r[kDuck] = p.duck; r[kWidth] = p.width; r[kSync] = p.sync; r[kConvert] = p.convert;
    r[kRing] = p.ring; r[kSpinOut] = p.spinout; r[kBackward] = p.back; r[kClock] = p.clock; r[kBitRot] = p.rot; r[kSolder] = p.solder; r[kWire] = (float)p.wire; r[kBend] = (float)p.bend;
    for (int i = 0; i < kNumUser; ++i)
    {
        const int c = controlOf(i);
        v[i] = c < 0 ? r[i] : (float)stepOf(kCtl[c], r[i]) / (float)(kCtl[c].steps - 1);
    }
}

}  // namespace hz
#endif
