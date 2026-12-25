// probe.h - small helpers shared by the Hallz tests. SPDX-License-Identifier: MIT
#pragma once
#include "hz_engine.h"
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>
using namespace hz;
using Vec = std::vector<float>;
using Source = std::function<void(double, float&, float&)>;
inline Settings fromPlaces(const float* v)
{
    Settings s;
    for (int i = 0; i < kNumUser; ++i) { const int c = controlOf(i); s.v[i] = c < 0 ? v[i] : valueAt(kCtl[c], stepAt(kCtl[c], v[i])); }
    return s;
}
inline Settings program(int k) { float v[kNumUser]; placesOf(kProgs[k], v); return fromPlaces(v); }
inline int programOf(const char* name) { for (int k = 0; k < kNumProgs; ++k) if (std::string(kProgs[k].name) == name) return k; return -1; }
// Everything flat and wet: just the reverb. rt / spread are what you get (Effects mode).
inline Settings plain(int algo, float rt, float shape = 0, float spread = 0, float size = 38)
{
    Settings s = program(0);
    s.v[kAlgo] = (float)algo; s.v[kLink] = 1; s.v[kTime] = rt; s.v[kShape] = shape; s.v[kSpread] = spread; s.v[kSize] = size; s.v[kMix] = 100;
    s.v[kHfCut] = kFullHz; s.v[kTimeHf] = kFullHz; s.v[kBass] = 1; s.v[kXover] = 500; s.v[kDecayOpt] = 0; s.v[kDiffusion] = 80;
    return s;
}
struct Run
{
    std::unique_ptr<Engine> e{ new Engine }; float fs; Clock clk; double t = 0; Vec L, R;
    explicit Run(float rate = 48000.0f) : fs(rate) { e->prepare(rate); }
    void go(const Settings& s, double sec, const Source& src, int block = 128)
    {
        Vec a((size_t)block), b((size_t)block);
        for (int left = (int)(sec * fs + 0.5); left > 0; left -= block)
        {
            const int n = std::min(left, block);
            for (int i = 0; i < n; ++i) { src(t, a[(size_t)i], b[(size_t)i]); t += 1.0 / fs; }
            e->process(s, clk, a.data(), b.data(), a.data(), b.data(), n);
            L.insert(L.end(), a.begin(), a.begin() + n); R.insert(R.end(), b.begin(), b.begin() + n);
        }
    }
    double energy(const Vec& x, double from, double to) const { double q = 0; const size_t a = (size_t)(from * fs), b = std::min((size_t)(to * fs), x.size()); for (size_t i = a; i < b; ++i) q += (double)x[i] * x[i]; return q; }
    double rms(const Vec& x, double from, double to) const { return std::sqrt(energy(x, from, to) / ((to - from) * fs)); }
};
inline double toDb(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }
inline double powDb(double x) { return 10.0 * std::log10(std::max(x, 1e-24)); }
inline Source silence() { return [](double, float& l, float& r) { l = r = 0.0f; }; }
inline Source sine(double hz, float amp) { return [=](double t, float& l, float& r) { l = r = amp * (float)std::sin(6.283185307179586 * hz * t); }; }
struct Noise { uint32_t s = 1; float next() { s = s * 1664525u + 1013904223u; return (float)(int32_t)s * 4.6566129e-10f; } };
inline Source noise(float amp, uint32_t seed = 1) { auto n = std::make_shared<Noise>(); n->s = seed; return [=](double, float& l, float& r) { l = amp * n->next(); r = amp * n->next(); }; }
inline Source click(float l0, float r0) { auto done = std::make_shared<bool>(false); return [=](double, float& l, float& r) { l = *done ? 0.0f : l0; r = *done ? 0.0f : r0; *done = true; }; }
// an impulse response after a short settling time, 100 % wet
inline Run ir(const Settings& s, double sec, float l = 1, float r = 1, float fs = 48000.0f, double settle = 0.0)
{ Run q(fs); if (settle > 0) { q.go(s, settle, silence()); q.L.clear(); q.R.clear(); } q.go(s, sec, click(l, r)); return q; }

struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
inline Vec octave(const Vec& x, double fc, double fs)            // two band-passes in a row, an octave wide
{
    Vec y(x.size()); Bq q[2];
    const double w = 6.283185307179586 * std::min(fc, 0.42 * fs) / fs, al = std::sin(w) / (2 * 1.8), a0 = 1 + al;
    for (Bq& b : q) { b.b0 = al / a0; b.b1 = 0; b.b2 = -al / a0; b.a1 = -2 * std::cos(w) / a0; b.a2 = (1 - al) / a0; }
    for (size_t i = 0; i < x.size(); ++i) y[i] = (float)q[1].run(q[0].run(x[i]));
    return y;
}
// RT60 from the Schroeder curve between two levels
inline double decay(const Vec& x, double fs, double from = -5, double to = -35)
{
    std::vector<double> c(x.size() + 1, 0.0);
    for (size_t i = x.size(); i-- > 0;) c[i] = c[i + 1] + (double)x[i] * x[i];
    const double top = c[0]; double sx = 0, sy = 0, sxx = 0, sxy = 0, n = 0;
    for (size_t i = 0; i < x.size(); i += 16) { const double d = 10 * std::log10(c[i] / top + 1e-30); if (d > from) continue; if (d < to) break; const double t = (double)i / fs; sx += t; sy += d; sxx += t * t; sxy += t * d; n += 1; }
    return n < 8 ? 0.0 : -60.0 / ((n * sxy - sx * sy) / (n * sxx - sx * sx));
}
inline Vec power(const Vec& a, const Vec& b, double fs, double ms)                 // smoothed loudness, one value a millisecond
{
    const int step = (int)(fs / 1000), half = (int)(ms * 0.0005 * fs); Vec o; std::vector<double> c(a.size() + 1, 0.0);
    for (size_t i = 0; i < a.size(); ++i) c[i + 1] = c[i] + (double)a[i] * a[i] + (double)b[i] * b[i];
    for (int i = 0; i < (int)a.size(); i += step) { const int l = std::max(0, i - half), h = std::min((int)a.size(), i + half + 1); o.push_back((float)((c[(size_t)h] - c[(size_t)l]) / (h - l))); }
    return o;
}
// Abel / Huang echo density: 0 = single clicks, 1 = as dense as noise
inline double density(const Vec& x, double fs, double at)
{
    const int h = (int)(0.010 * fs), c = (int)(at * fs); double s = 0, n = 0, out = 0, wsum = 0;
    for (int i = std::max(0, c - h); i < std::min((int)x.size(), c + h); ++i) { const double w = 0.5 + 0.5 * std::cos(3.14159265 * (i - c) / h); s += w * x[(size_t)i] * x[(size_t)i]; wsum += w; n += 1; }
    s = std::sqrt(s / wsum); for (int i = std::max(0, c - h); i < std::min((int)x.size(), c + h); ++i) if (std::fabs(x[(size_t)i]) > s) out += 0.5 + 0.5 * std::cos(3.14159265 * (i - c) / h);
    return n > 0 ? out / wsum / 0.3173 : 0;
}
