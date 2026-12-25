// dsp_test.cpp - what Hallz has to prove. SPDX-License-Identifier: MIT
#include "probe.h"
#include <chrono>
#include <complex>
#include <cstdlib>
static int fails = 0, passes = 0;
static void check(bool ok, const char* what, const char* fmt = "", double a = 0, double b = 0, double c = 0)
{
    char t[200]; std::snprintf(t, sizeof t, fmt, a, b, c);
    std::printf("%s  %-58s %s\n", ok ? "ok  " : "FAIL", what, t);
    std::fflush(stdout);
    ok ? ++passes : ++fails;
}
static const char* kNames[] = { "RHall", "Hall", "Room", "Plate", "Ambience" };
// biggest jump of the high-passed signal, compared with the ordinary size of such jumps just around it: a click sticks out
static double clickiness(const Vec& x, double fs, double from)
{
    std::vector<double> d(x.size(), 0.0); for (size_t i = 3; i < x.size(); ++i) d[i] = std::fabs((double)x[i] - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3]);
    const int w = 256; double worst = 0;
    for (size_t b = (size_t)(from * fs); b + 3 * w < x.size(); b += w)
    {
        double s = 0; for (int i = 0; i < 3 * w; ++i) s += d[b + (size_t)i] * d[b + (size_t)i];
        double m = 0; for (int i = w; i < 2 * w; ++i) m = std::max(m, d[b + (size_t)i]);
        s = std::sqrt((s - m * m) / (3 * w)); if (m > 1e-5) worst = std::max(worst, m / (s + 1e-7));
    }
    return worst;
}
static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t l = 2; l <= n; l <<= 1) { const std::complex<double> w = std::polar(1.0, -6.283185307179586 / (double)l); for (size_t i = 0; i < n; i += l) { std::complex<double> q = 1; for (size_t k = 0; k < l / 2; ++k) { const auto u = a[i + k], v = a[i + k + l / 2] * q; a[i + k] = u + v; a[i + k + l / 2] = u - v; q *= w; } } }
}
// how much the tail sings: 99.9 % line of the whitened spectrum in dB, and its kurtosis (noise: 8.4 dB and 2.0)
static void colour(const Vec& x, size_t from, double& peak, double& kurt)
{
    const int N = 131072; std::vector<std::complex<double>> f((size_t)N);
    for (int i = 0; i < N; ++i) f[(size_t)i] = x[from + (size_t)i] * (0.5 - 0.5 * std::cos(6.283185307 * i / N));
    fft(f); std::vector<double> m, c(1, 0.0), o; for (int i = 200; i < 20000; ++i) { m.push_back(std::norm(f[(size_t)i])); c.push_back(c.back() + m.back()); }
    kurt = 0; for (size_t i = 0; i < m.size(); ++i) { const size_t l = i > 300 ? i - 300 : 0, h = std::min(m.size(), i + 300); o.push_back(m[i] * (double)(h - l) / (c[h] - c[l])); kurt += o.back() * o.back(); }
    kurt /= (double)o.size(); std::sort(o.begin(), o.end()); peak = powDb(o[o.size() * 999 / 1000]);
}
static double correlation(const Run& r, double from, double to) { double a = 0; for (size_t i = (size_t)(from * r.fs); i < std::min(r.L.size(), (size_t)(to * r.fs)); ++i) a += (double)r.L[i] * r.R[i]; return a / std::sqrt(r.energy(r.L, from, to) * r.energy(r.R, from, to) + 1e-30); }
static double balance(const Run& r, double from, double to) { return powDb(r.energy(r.L, from, to) / (r.energy(r.R, from, to) + 1e-30)); }
static Source chord(std::vector<double> hz, float amp, double hold) { return [=](double t, float& l, float& r) { double s = 0; for (double f : hz) for (int h = 1; h < 6; ++h) s += std::sin(6.283185307 * f * h * t + h) / h; const double e = std::min({ 1.0, t * 200, std::max(0.0, (hold - t) * 40) }) * std::exp(-3 * t); l = r = amp * (float)(s * e / (double)hz.size()); }; }
static Source drums(float amp) { auto n = std::make_shared<Noise>(); return [=](double t, float& l, float& r) { const double p = std::fmod(t, 0.5), q = std::fmod(t, 0.25); const double k = std::sin(6.283185307 * (50 * p + 6 * (1 - std::exp(-p * 30)))) * std::exp(-p * 9); const double w = n->next(); const double sn = std::fmod(t, 1.0) >= 0.5 ? w * std::exp(-p * 18) : 0, h = w * std::exp(-q * 90) * 0.4; l = r = amp * (float)(k + 0.7 * sn + h); }; }
static float worst(const Vec& x) { float m = 0; for (float v : x) m = std::max(m, std::isfinite(v) ? std::fabs(v) : 1e9f); return m; }
static const Vec& levelsOf(const Run& r) { static Vec p; p = power(r.L, r.R, r.fs, 30); return p; }

int main(int argc, char** argv)
{
    const bool quick = argc > 1 && std::string(argv[1]) == "quick";
    // ---- can the yardsticks fail at all? ------------------------------------------------------------------------------------------
    {
        Noise n; Vec x(96000), y(96000); for (size_t i = 0; i < x.size(); ++i) { x[i] = n.next() * (float)std::exp(-6.9078 * (double)i / 48000.0); y[i] = 0.1f * n.next(); }
        const double d = decay(x, 48000); check(std::fabs(d - 1) < 0.02, "yardstick: decay of made-up noise of 1 s", "%.3f s", d);
        const double a = clickiness(y, 48000, 0.1); y[50000] += 0.8f; const double b = clickiness(y, 48000, 0.1);
        check(a < 6 && b > 2.5 * a, "yardstick: a click is found, none is not", "%.1f / %.1f", a, b);
        Run q; q.L = x; q.R = x; for (float& v : q.R) v *= 0.8f; check(std::fabs(balance(q, 0, 1)) > 1.5 && correlation(q, 0, 1) > 0.9, "yardstick: a leaning, narrow reverb is found", "%.1f dB", balance(q, 0, 1));
        Vec z(300000); double p1, k1, p2, k2; for (float& v : z) v = n.next(); colour(z, 1000, p1, k1); for (size_t i = 0; i < z.size(); ++i) z[i] += 0.1f * (float)std::sin(0.13 * (double)i) + 0.1f * (float)std::sin(0.21 * (double)i); colour(z, 1000, p2, k2);
        check(k1 < 2.2 && k2 > 5, "yardstick: a tail that sings is found", "kurtosis %.2f / %.1f", k1, k2);
    }
    // ---- memory, speed -----------------------------------------------------------------------------------------------------------
    check(Engine().memoryBytes() < 8u * 1048576u, "memory in one block", "%.2f MB", (double)Engine().memoryBytes() / 1048576.0);
    {
        double most = 0; int who = 0;
        for (int k = 0; k < kNumProgs; ++k) { double best = 9; for (int z = 0; z < 5; ++z) { Run r; auto s = noise(0.2f); const auto t0 = std::chrono::steady_clock::now(); r.go(program(k), 2, s); best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 2); } if (best > most) { most = best; who = k; } }
        check(most < 0.03, ("speed, slowest program: " + std::string(kProgs[who].name)).c_str(), "%.2f %% of a core", 100 * most);
    }
    // ---- reverb time -------------------------------------------------------------------------------------------------------------
    for (int a = 0; a < kNumAlgos; ++a)
    {
        double lo = 9, hi = 0, loE = 9, hiE = 0;
        for (float size : { 4.0f, 12.0f, 25.0f, 38.0f }) for (float rt : { 0.25f, 0.5f, 1.2f, 2.4f, 6.0f, 20.0f })
        {
            if (quick && rt > 3) continue;
            Run r = ir(plain(a, rt, 0, 0, size), std::min(rt * 0.95 + 0.2, 14.0));
            const double to = rt > 10 ? -25 : -35;
            double mid = 0;
            for (double f : { 125., 250., 500., 1000., 2000., 4000., 8000. })
            {
                const double q = 0.5 * (decay(octave(r.L, f, r.fs), r.fs, -5, to) + decay(octave(r.R, f, r.fs), r.fs, -5, to)) / rt;
                if (f >= 500 && f <= 2000) mid += q / 3; else { loE = std::min(loE, q); hiE = std::max(hiE, q); }
            }
            if (mid < 0.94 || mid > 1.06) std::printf("        %s size %.0f rt %.2f: %.2f\n", kNames[a], size, rt, mid);
            lo = std::min(lo, mid); hi = std::max(hi, mid);
        }
        check(lo > 0.90 && hi < 1.10, ("RT60 500 Hz .. 2 kHz against the slider: " + std::string(kNames[a])).c_str(), "%.2f .. %.2f", lo, hi);
        check(loE > 0.70 && hiE < 1.45, ("RT60 125 Hz .. 8 kHz, losses flat: " + std::string(kNames[a])).c_str(), "%.2f .. %.2f", loE, hiE);
    }
    {
        Settings s = plain(Hall, 2.0f); s.v[kBass] = 2; s.v[kXover] = 750; Run r = ir(s, 5);
        const double b = decay(octave(r.L, 125, r.fs), r.fs) / 2.0, m = decay(octave(r.L, 1000, r.fs), r.fs) / 2.0; check(b > 1.65 && b < 2.3 && std::fabs(m - 1) < 0.12, "Bass Mult x2: the bass lasts twice as long, the middle does not", "%.2f / %.2f", b, m);
        s = plain(Hall, 2.0f); s.v[kTimeHf] = 3600; Run q = ir(s, 2.6); const double h = decay(octave(q.L, 8000, q.fs), q.fs) / 2.0, m2 = decay(octave(q.L, 1000, q.fs), q.fs) / 2.0;
        s.v[kAlgo] = RHall; Run w = ir(s, 2.6); const double h2 = decay(octave(w.L, 8000, w.fs), w.fs) / 2.0;
        check(h < 0.45 && h2 < h && std::fabs(m2 - 1) < 0.12, "RT HF Cut 3.6k: 8 kHz dies early, sooner still in R HALL", "%.2f / %.2f, 1 kHz %.2f", h, h2, m2);
    }
    // ---- density, build-up ---------------------------------------------------------------------------------------------------------
    for (int a = 0; a < kNumAlgos; ++a)
    {
        double at20 = 9, at60 = 9, at200 = 9;
        for (float size : { 10.0f, 25.0f, 38.0f }) { Settings s = plain(a, 2, 0, 0, size); s.v[kDiffusion] = 99; Run r = ir(s, 0.6); at20 = std::min(at20, density(r.L, r.fs, 0.02)); at60 = std::min(at60, density(r.L, r.fs, 0.06)); at200 = std::min(at200, density(r.L, r.fs, 0.2)); }
        check(at20 > (a == Plate ? 0.8 : 0.6) && at60 > 0.8 && at200 > 0.85, ("echo density at 20 / 60 / 200 ms: " + std::string(kNames[a])).c_str(), "%.2f %.2f %.2f", at20, at60, at200);
    }
    { Settings s = plain(Hall, 2); s.v[kDiffusion] = 0; Run a = ir(s, 0.5); s.v[kDiffusion] = 99; Run b = ir(s, 0.5); check(density(a.L, a.fs, 0.03) < 0.75 * density(b.L, b.fs, 0.03), "Diffusion 0 is grainy, 99 is smooth (30 ms)", "%.2f / %.2f", density(a.L, a.fs, 0.03), density(b.L, b.fs, 0.03)); }
    // ---- the contract of Shape and Spread --------------------------------------------------------------------------------------------
    {
        auto lev = [](const Vec& p, int ms) { return powDb(p[(size_t)ms]); };
        auto peakAt = [](const Vec& p) { return (int)(std::max_element(p.begin(), p.end()) - p.begin()); };
        auto above = [](const Vec& p, double db) { const double top = *std::max_element(p.begin(), p.end()); int a = -1, b = 0; for (int i = 0; i < (int)p.size(); ++i) if (powDb(p[(size_t)i] / top) > db) { if (a < 0) a = i; b = i; } return b - a; };
        for (int a : { (int)RHall, (int)Hall })
        {
            const float size = 30, rt = 1.2f; const std::string n = std::string(" (") + kNames[a] + ")";
            Vec p0 = levelsOf(ir(plain(a, rt, 0, 160, size), 2)), p0b = levelsOf(ir(plain(a, rt, 0, 40, size), 2)), p32 = levelsOf(ir(plain(a, rt, 32, 160, size), 2)), p32b = levelsOf(ir(plain(a, rt, 32, 60, size), 2));
            double d = 0, d32 = 0; for (int t = 5; t < 400; t += 5) { d = std::max(d, std::fabs(lev(p0, t) - lev(p0b, t))); d32 = std::max(d32, std::fabs(lev(p32, t) - lev(p32b, t))); }
            check(peakAt(p0) < 60 && d < 0.01, ("Shape 0: up at once, Spread does nothing" + n).c_str(), "top at %.0f ms, %.2f dB", peakAt(p0), d);
            check(d32 < 5, ("Shape 32: Spread hardly matters" + n).c_str(), "%.1f dB at most", d32);
            const int w80 = above(levelsOf(ir(plain(a, rt, 64, 80, size), 2)), -3), w160 = above(levelsOf(ir(plain(a, rt, 64, 160, size), 2)), -3), w240 = above(levelsOf(ir(plain(a, rt, 64, 240, size), 2)), -3), w0 = above(p0, -3);
            check(w80 > w0 - 15 && w160 > w80 + 20 && w240 > w160 + 40, ("Shape 64: Spread 80 / 160 / 240 sets the sustain" + n).c_str(), "%.0f %.0f %.0f ms", w80, w160, w240);
            Vec p64 = levelsOf(ir(plain(a, rt, 64, 160, size), 2)), p128 = levelsOf(ir(plain(a, rt, 128, 160, size), 2)), p255 = levelsOf(ir(plain(a, rt, 255, 160, size), 2));
            check(peakAt(p64) > peakAt(p0) + 40, ("Shape 64 builds more slowly than 0" + n).c_str(), "top at %.0f ms", peakAt(p64));
            const double back = lev(p128, 420) - lev(p128, 180), plainFall = lev(p64, 420) - lev(p64, 180);
            check(back > plainFall + 3 && back < -2, ("Shape 128: a second, lower plateau from the back wall" + n).c_str(), "%.1f dB (without: %.1f)", back, plainFall);
            check(lev(p255, 390) > lev(p255, 120) + 5, ("Shape 255: the reflection is louder than the start" + n).c_str(), "%+.1f dB", lev(p255, 390) - lev(p255, 120));
            Vec l0 = levelsOf(ir(plain(a, 8, 0, 160, size), 5)), l1 = levelsOf(ir(plain(a, 8, 128, 160, size), 5));
            check(std::fabs((lev(l1, 1500) - lev(l1, 700)) - (lev(l0, 1500) - lev(l0, 700))) < 1.5, ("with a long Reverb Time the tail no longer tells the Shape" + n).c_str());
        }
        double lo = 9, hi = -9; for (int a = 0; a < kNumAlgos; ++a) for (float sh : { 0.f, 40.f, 90.f, 128.f, 200.f, 255.f }) for (float sz : { 10.f, 38.f }) { Run r = ir(plain(a, 1.2f, sh, 120, sz), 2.2); const double e = 0.5 * (powDb(r.energy(r.L, 0, 9)) + powDb(r.energy(r.R, 0, 9))); lo = std::min(lo, e); hi = std::max(hi, e); }
        check(hi - lo < 3.0, "Shape, Size and algorithm do not change the energy", "%.1f .. %.1f dB", lo, hi);
    }
    // ---- moving taps --------------------------------------------------------------------------------------------------------------
    {
        double most = 0, hz[] = { 220, 440, 1000, 3000 };
        for (double f : hz)
        {
            Settings s = plain(RHall, 2.1f, 120, 158); s.v[kSpin] = 43; s.v[kWander] = 10; Run r; r.go(s, quick ? 14 : 34, sine(f, 0.2f));
            std::complex<double> sum = 0; const int N = 9600;
            for (const Vec* x : { &r.L, &r.R }) { std::complex<double> prev = 0; for (int b = 0; (size_t)(96000 + (b + 1) * N) <= x->size(); ++b) { std::complex<double> z = 0; for (int i = 0; i < N; ++i) { const int k = 96000 + b * N + i; z += (double)(*x)[(size_t)k] * std::polar(1.0 - std::cos(6.283185307 * i / N), -6.283185307179586 * std::fmod(f * k / 48000.0, 1.0)); } if (b) sum += z * std::conj(prev); prev = z; } }
            const double c = 1200 * std::log2(1 + std::arg(sum) / 6.283185307 / 0.2 / f); if (std::fabs(c) > std::fabs(most)) most = c;
        }
        check(std::fabs(most) < 2, "a held sine stays on pitch at Spin 43, Wander 10 ms", "worst %+.2f cents", most);
        double p0, k0, p1, k1; Settings s = plain(RHall, 20); s.v[kWander] = 0; Run a = ir(s, 5); colour(a.L, 96000, p0, k0); s.v[kWander] = 10; Run b = ir(s, 5); colour(b.L, 96000, p1, k1);
        check(k1 < 2.8 && k1 < k0 - 1.0, "Wander takes the ring out of a 20 s tail (kurtosis, noise = 2)", "%.2f > %.2f", k0, k1);
        for (int q : { (int)Hall, (int)Room, (int)Plate, (int)Ambience }) { Settings z = plain(q, 20); double p, k; Run c = ir(z, 5); colour(c.L, 96000, p, k); check(k < 7, ("no single note sings in a 20 s tail: " + std::string(kNames[q])).c_str(), "kurtosis %.2f, 99.9 %% line %.1f dB", k, p); }
        s = plain(RHall, 3); s.v[kWander] = 25; s.v[kSpin] = 48; Run c = ir(s, 4); const double t = decay(c.L, c.fs) / 3; check(std::fabs(t - 1) < 0.08, "Spin and Wander at the top: Reverb Time stays true", "%.2f", t);
    }
    // ---- stereo --------------------------------------------------------------------------------------------------------------------
    {
        double b = 0, c = 0, m = 9;
        for (int a = 0; a < kNumAlgos; ++a)
        {
            const Settings s = plain(a, 2.0f, 60, 100, 30); std::vector<Source> list = { drums(0.4f), chord({ 110, 138.6, 164.8 }, 0.4f, 3), chord({ 261.6, 329.6, 392, 493.9 }, 0.4f, 3), noise(0.1f) };
            for (double f : { 98.0, 196.0, 311.1, 523.3, 880.0 }) list.push_back(chord({ f }, 0.4f, 3));
            double worstHere = 0, el = 0, er = 0, em = 0;
            for (const Source& q : list) { Run r; r.go(s, 4, q); const double x = balance(r, 0, 4); el += r.energy(r.L, 0, 4); er += r.energy(r.R, 0, 4); worstHere = std::max(worstHere, std::fabs(x)); double ms = 0; for (size_t i = 0; i < r.L.size(); ++i) { const double u = 0.5 * ((double)r.L[i] + r.R[i]); ms += u * u; } em += ms / (r.energy(r.L, 0, 4) + r.energy(r.R, 0, 4)) * 2 / (double)list.size(); }
            m = std::min(m, powDb(em));
            b = std::max(b, std::fabs(powDb(el / er))); c = std::max(c, worstHere);
        }
        check(b < 1.0, "left and right as loud, all sounds together, worst algorithm", "%.2f dB (single sound %.2f)", b, c);
        check(c < 3.0, "left and right, worst single sound", "%.2f dB", c);
        check(m > -4.0, "mono sum over all sounds, worst algorithm (unrelated sides = -3.0)", "%.1f dB", m);
        double k = 0; for (int a = 0; a < kNumAlgos; ++a) { Run r = ir(plain(a, 3, 0, 0, 30), 3); k = std::max(k, std::fabs(correlation(r, 0.3, 2.5))); } check(k < 0.2, "late tail: the sides have nothing in common", "correlation %.2f", k);
        k = 0; for (int a = 0; a < kNumAlgos; ++a) { Run r = ir(plain(a, 2, 0, 0, 30), 1); k = std::max(k, std::fabs(correlation(r, 0, 0.08))); } check(k < 0.5, "the first 80 ms are wide", "correlation %.2f", k);
        for (int a = 0; a < kNumAlgos; ++a) { Run r = ir(plain(a, 2, 0, 0, 25), 2, 1, 0); const double e = balance(r, 0, 0.06), l = balance(r, 0.4, 1.8); check(e > 2 && std::fabs(l) < 1, ("a click on the left starts left and ends everywhere: " + std::string(kNames[a])).c_str(), "%+.1f dB, later %+.1f", e, l); }
    }
    // ---- echoes, predelay, switches --------------------------------------------------------------------------------------------------
    {
        Settings s = plain(Plate, 0.5f, 0, 0, 10); s.v[kPredelay] = 700; s.v[kLevLL] = 0; s.v[kDelLL] = 100; s.v[kLevLR] = 0; s.v[kDelLR] = 300; Run r = ir(s, 1.4, 1, 0);
        check(r.energy(r.L, 0.09, 0.2) > 0.2 && r.energy(r.R, 0.09, 0.2) < 1e-6 && r.energy(r.R, 0.29, 0.4) > 0.2 && r.energy(r.L, 0, 0.09) < 1e-9 && r.energy(r.L, 0.7, 1.3) > 0.2 && r.energy(r.L, 0.5, 0.69) < 1e-3, "echoes at 100 and 300 ms, Predelay 700 ms does not move them");
        Clock c; c.bpm = 120; s = plain(Hall, 1); s.v[kSync] = 9; Run q; q.clk = c; q.go(s, 1, click(1, 1)); check(q.energy(q.L, 0, 0.249) < 1e-9 && q.energy(q.L, 0.25, 0.4) > 0.05, "Sync 1/8 at 120 bpm: Predelay is 250 ms");
        s = program(1); s.v[kEngage] = 0; Run e; e.go(s, 1, silence()); Noise n; bool same = true; Vec in(24000); for (float& v : in) v = 0.3f * n.next(); size_t at = 0; e.L.clear(); e.go(s, 0.5, [&](double, float& l, float& rr) { l = rr = in[at++]; }); for (size_t i = 0; i < 24000; ++i) same = same && e.L[i] == in[i]; check(same, "Engage off: the sound comes out bit for bit");
        s = program(1); s.v[kMix] = 0; Run d; d.go(s, 1, silence()); at = 0; same = true; d.L.clear(); d.go(s, 0.5, [&](double, float& l, float& rr) { l = rr = in[at++]; }); for (size_t i = 0; i < 24000; ++i) same = same && d.L[i] == in[i]; check(same, "Mix 0: the dry sound, bit for bit");
        s = plain(Ambience, 2, 0, 0, 25); s.v[kTail] = 0; Run z = ir(s, 1); s.v[kTail] = 70; Run y = ir(s, 1); check(z.energy(z.L, 0.25, 1) < 1e-3 * y.energy(y.L, 0.25, 1), "AMBIENCE, Tail Level 0: the sound just stops", "%.0f dB below", -powDb(z.energy(z.L, 0.25, 1) / y.energy(y.L, 0.25, 1)));
        s = plain(RHall, 2); s.v[kDuck] = 100; Run k; k.go(s, 2, sine(500, 0.5f)); Settings s0 = s; s0.v[kDuck] = 0; Run k0; k0.go(s0, 2, sine(500, 0.5f)); check(k.rms(k.L, 1, 2) < 0.1 * k0.rms(k0.L, 1, 2), "Duck holds the reverb down while you play");
    }
    // ---- hold, stability ---------------------------------------------------------------------------------------------------------------
    {
        double w = 0; for (int a = 0; a < kNumAlgos; ++a) { Settings s = plain(a, 2, 60, 100, 30); Run r; r.go(s, 1.5, drums(0.3f)); s.v[kHold] = 1; r.go(s, quick ? 12 : 62, silence()); w = std::max(w, std::fabs(toDb(r.rms(r.L, r.t - 3, r.t) / r.rms(r.L, 3, 6)))); } check(w < 1.0, "Hold: the loudness after a minute, worst algorithm", "%.2f dB", w);
        Settings s = plain(RHall, kInfinite, 60, 100, 38); Run r; r.go(s, 1, noise(0.5f)); check(r.rms(r.L, 0.5, 1) > 0.05 && worst(r.L) < 4, "Reverb Time Infinite: the loop is closed, the early sound still answers");
        float m = 0; double dc = 0; for (int a = 0; a < kNumAlgos; ++a) { s = plain(a, 66, 128, 255, 39); s.v[kBass] = 4; s.v[kSpin] = 48; s.v[kWander] = 25; s.v[kDiffusion] = 99; s.v[kLevLL] = s.v[kLevRR] = s.v[kLevRL] = s.v[kLevLR] = 0; s.v[kTail] = 127; Run q; q.go(s, quick ? 15 : 60, noise(0.7f, 5)); q.go(s, quick ? 5 : 60, silence()); m = std::max(m, std::max(worst(q.L), worst(q.R))); double z = 0; for (size_t i = q.L.size() - 96000; i < q.L.size(); ++i) z += q.L[i]; dc = std::max(dc, std::fabs(z / 96000)); }
        check(m < 24 && dc < 0.002, "a minute of loud noise and a minute of tail, all controls up", "largest %.1f, DC %.5f", m, dc);
        s = program(1); Run z; z.go(s, 1, noise(0.5f)); z.go(s, 40, silence()); const float last = worst(Vec(z.L.end() - 4800, z.L.end())); check(last < 1e-12f, "after the tail: silence, no limit cycle", "%.1e", last);
        Settings b = program(kNumProgs - 2); Run y; y.go(b, 1, noise(0.5f)); y.go(b, 60, silence()); const float lb = worst(Vec(y.L.end() - 4800, y.L.end())); check(lb < 1e-6f, "after the tail of Bent: Dying Clock: silence", "%.1e", lb);
        Run u; u.go(program(0), 2, silence()); check(worst(u.L) == 0.0f, "silence in, silence out");
    }
    // ---- knobs turned while it rings ----------------------------------------------------------------------------------------------------
    {
        const Settings base = program(programOf("Hall With A Stage")); std::string bad; double top = 0;
        for (int p = 1; p < kNumUser; ++p)
        {
            if (p == kBitRot || p == kBend || p == kSolder) continue;
            const int c = controlOf(p); Settings s = base; s.v[kMix] = p == kMix ? 0 : 100; if (p >= kRing) s.v[kBend] = 1;
            Run r; auto q = chord({ 110, 164.8, 220 }, 0.5f, 1.2); r.go(s, 0.6, q); const double calm = std::max(5.0, clickiness(r.L, 48000, 0.2)); (void)calm;
            Run ref; auto q2 = chord({ 110, 164.8, 220 }, 0.5f, 1.2); ref.go(s, 1.8, q2);
            for (int i = 0; i <= 120; ++i) { const float t = 0.5f - 0.5f * std::cos(6.2831853f * (float)i / 40.0f); s.v[p] = c >= 0 ? valueAt(kCtl[c], stepAt(kCtl[c], t)) : std::floor(t * (float)(p == kAlgo ? 4.99 : p == kWire ? 2.99 : 1.99)); r.go(s, 0.01, q); }
            const double e = clickiness(r.L, 48000, 0.65), e0 = clickiness(ref.L, 48000, 0.65);
            if (e > std::max(14.0, 2.0 * e0)) { char t[80]; std::snprintf(t, sizeof t, " %s %.0f (%.0f)", c >= 0 ? kCtl[c].id : ("switch " + std::to_string(p)).c_str(), e, e0); bad += t; }
            if (e > top) { top = e; if (e > 12) std::printf("        %s: %.1f, standing still %.1f\n", c >= 0 ? kCtl[c].id : "switch", e, e0); }
        }
        check(bad.empty(), "every control swept three times in 1.2 s: no clicks", "worst %.1f", top); if (!bad.empty()) std::printf("       %s\n", bad.c_str());
    }
    // ---- the same at every block size and every rate ------------------------------------------------------------------------------------
    {
        bool same = true;
        for (int k : { 0, 2, 13, 21, kNumProgs - 4, kNumProgs - 3, kNumProgs - 2, kNumProgs - 1 }) { Run ref; ref.go(program(k), 1.2, drums(0.4f), 512); for (int b : { 1, 7, 64, 333 }) { Run r; r.go(program(k), 1.2, drums(0.4f), b); same = same && r.L == ref.L && r.R == ref.R; } }
        check(same, "blocks of 1, 7, 64, 333 and 512: the same bits, 8 programs");
        double w = 0, wl = 0; for (int a = 0; a < kNumAlgos; ++a) { Settings s = plain(a, 1.5f, 40, 80, 25); double t[3], e[3]; int i = 0; for (float fs : { 44100.f, 48000.f, 96000.f }) { Run r = ir(s, 2, 1, 1, fs); t[i] = decay(octave(r.L, 1000, fs), fs); Run q(fs); q.go(s, 3, drums(0.4f)); e[i++] = toDb(q.rms(q.L, 0, 3)); } w = std::max(w, (std::max({ t[0], t[1], t[2] }) / std::min({ t[0], t[1], t[2] }) - 1) * 100); wl = std::max(wl, std::max({ e[0], e[1], e[2] }) - std::min({ e[0], e[1], e[2] })); }
        check(w < 8 && wl < 2.0, "44.1, 48 and 96 kHz: the same room", "RT60 within %.1f %%, level %.1f dB", w, wl);
        std::string bad; for (int k = 0; k < kNumProgs; ++k) for (float fs : { 44100.f, 48000.f, 96000.f }) { Run r(fs); r.go(program(k), 3, drums(0.5f)); const float m = std::max(worst(r.L), worst(r.R)); if (!(m > 0.05f && m < 3.0f)) bad += std::string(" ") + kProgs[k].name; } check(bad.empty(), "every program at three rates: sound, and bounded", ""); if (!bad.empty()) std::printf("       %s\n", bad.c_str());
        Noise n; n.s = 77; Run r; auto src = drums(0.6f); bool fine = true; Settings s = program(0);
        for (int i = 0; i < (quick ? 300 : 1500); ++i) { for (int j = 0; j < 4; ++j) { const int p = std::min(kNumUser - 1, (int)((n.next() * 0.5f + 0.5f) * kNumUser)), c = controlOf(p); const float t = clamp01(n.next() * 0.6f + 0.5f); s.v[p] = c >= 0 ? valueAt(kCtl[c], stepAt(kCtl[c], t)) : std::floor(t * (float)(p == kAlgo ? 4.99 : p == kWire ? 2.99 : 1.99)); } r.L.clear(); r.R.clear(); r.go(s, 0.03, src); fine = fine && worst(r.L) < 60 && worst(r.R) < 60; }
        check(fine, "random settings, changed all the time: bounded");
    }
    // ---- BENT -----------------------------------------------------------------------------------------------------------------------------
    {
        Settings s = program(2); Run a; a.go(s, 1.5, drums(0.4f)); for (int p : { kRing, kSpinOut, kBackward, kClock, kBitRot, kSolder }) s.v[p] = 80; s.v[kWire] = 2; Run b; b.go(s, 1.5, drums(0.4f)); check(a.L == b.L && a.R == b.R, "Bend off: the bends do not change a bit");
        std::string bad; float m = 0;
        for (int p = kRing; p <= kSolder; ++p) { s = program(2); s.v[kMix] = 100; s.v[kBend] = 1; Run r; r.go(s, 3, drums(0.4f)); s.v[p] = 100; Run q; q.go(s, 3, drums(0.4f)); double d = 0, e = 0; for (size_t i = 0; i < r.L.size(); ++i) { d += (r.L[i] - q.L[i]) * (r.L[i] - q.L[i]); e += r.L[i] * r.L[i]; } m = std::max(m, worst(q.L)); const double lv = toDb(q.rms(q.L, 0, 3) / r.rms(r.L, 0, 3)); std::printf("        %-8s full: %+.1f dB, difference %.0f %%\n", kCtl[controlOf(p)].name, lv, 100 * std::sqrt(d / e)); if (d < 0.05 * e || std::fabs(lv) > 7) bad += kCtl[controlOf(p)].name; }
        check(bad.empty() && m < 4, "every bend is heard, none gets away", "largest %.1f", m);
        s = program(2); s.v[kMix] = 100; s.v[kBend] = 1; s.v[kTime] = 66; for (int p = kRing; p <= kSolder; ++p) s.v[p] = 100; s.v[kWire] = 2; Run r; r.go(s, 40, noise(0.7f)); check(worst(r.L) < 20 && worst(r.R) < 20, "all bends full, Hot, longest tail, 40 s of noise: bounded", "%.1f", worst(r.L));
    }
    std::printf("%d ok, %d FAIL\n", passes, fails);
    return fails ? 1 : 0;
}
