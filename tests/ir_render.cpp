// ir_render.cpp - writes what Hallz answers, as WAV files. SPDX-License-Identifier: MIT
//
//   ir_render <folder>                    the impulse response of every program, 100 % wet, bends as saved
//   ir_render <folder> --only "Name"      one of them
//   ir_render <folder> --set algo=1 --set rt=2.4 ...     your own settings (parameter ids and real values), as "Custom"
//   ir_render <folder> --demos            five short pieces through five programs, as saved
//   --rate 44100 | 48000 | 96000
#include "probe.h"
#include <array>
#include <cstring>
static void save(const std::string& path, const Vec& l, const Vec& r, int fs)
{
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) { std::printf("cannot write %s\n", path.c_str()); return; }
    auto u32 = [&](uint32_t x) { std::fwrite(&x, 4, 1, f); }; auto u16 = [&](uint16_t x) { std::fwrite(&x, 2, 1, f); };
    const uint32_t bytes = (uint32_t)l.size() * 8u;
    std::fwrite("RIFF", 4, 1, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 8, 1, f); u32(16); u16(3); u16(2); u32((uint32_t)fs); u32((uint32_t)fs * 8u); u16(8); u16(32); std::fwrite("data", 4, 1, f); u32(bytes);
    for (size_t i = 0; i < l.size(); ++i) { const float q[2] = { l[i], r[i] }; std::fwrite(q, 4, 2, f); }
    std::fclose(f); std::printf("%s\n", path.c_str());
}
static double wave(double hz, double t, int harmonics, double tilt) { double s = 0; for (int h = 1; h <= harmonics; ++h) s += std::sin(6.283185307 * hz * h * t) / std::pow(h, tilt); return s; }
int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("ir_render <folder> [--only name] [--set id=value] [--demos] [--rate hz]\n"); return 1; }
    const std::string dir = argv[1]; std::string only; bool demos = false, own = false; float fs = 48000; Settings mine = plain(Hall, 2.0f);
    for (int i = 2; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--demos") demos = true;
        else if (a == "--only" && i + 1 < argc) only = argv[++i];
        else if (a == "--rate" && i + 1 < argc) fs = (float)std::atof(argv[++i]);
        else if (a == "--set" && i + 1 < argc)
        {
            const std::string q = argv[++i]; const size_t e = q.find('='); if (e == std::string::npos) return 1;
            const std::string id = q.substr(0, e); const float v = (float)std::atof(q.c_str() + e + 1); own = true; bool hit = id == "algo";
            if (hit) mine.v[kAlgo] = v;
            for (int p = 0; p < kNumUser; ++p) if (controlOf(p) >= 0 && id == kCtl[controlOf(p)].id) { mine.v[p] = v; hit = true; }
            if (!hit) { std::printf("no parameter called %s\n", id.c_str()); return 1; }
        }
    }
    if (own) { Run r = ir(mine, std::min(12.0, mine.v[kTime] * 1.4 + 0.6), 1, 1, fs); save(dir + "/Custom.wav", r.L, r.R, (int)fs); return 0; }
    if (!demos)
    {
        for (int k = 0; k < kNumProgs; ++k)
        {
            if (!only.empty() && only != kProgs[k].name) continue;
            Settings s = program(k); s.v[kMix] = 100;
            std::string n = kProgs[k].name; for (char& c : n) if (c == ':') c = ' ';
            Run r = ir(s, std::min(12.0, kProgs[k].rt * 1.4 + 0.6), 1, 1, fs, 0.2); save(dir + "/" + n + ".wav", r.L, r.R, (int)fs);
        }
        return 0;
    }
    auto noise1 = std::make_shared<Noise>(); auto lp = std::make_shared<std::array<double, 8>>(); lp->fill(0);
    auto snare = [noise1](double t) { return t < 0 ? 0.0 : 0.75 * noise1->next() * std::exp(-t * 17) + 0.55 * std::sin(6.283185307 * (182 * t + 1.4 * (1 - std::exp(-t * 60)))) * std::exp(-t * 26); };
    struct Demo { const char* file; const char* prog; double play, all; Source src; };
    const std::vector<Demo> list = {
        { "1 drum loop - Drum Ambience", "Drum Ambience", 8, 9.5, [=](double t, float& l, float& r) {
            const double b = std::fmod(t, 2.0), q = b * 4; double s = 0;                                     // 120 bpm, one bar of two seconds
            for (double k : { 0.0, 1.5, 4.5, 5.0 }) if (q >= k) { const double u = (q - k) / 4; s += 0.8 * std::sin(6.283185307 * (48 * u + 5.5 * (1 - std::exp(-u * 34)))) * std::exp(-u * 8); }
            for (double k : { 2.0, 6.0 }) if (q >= k) s += 0.62 * snare((q - k) / 4);
            const double h = std::fmod(t, 0.25); s += 0.20 * noise1->next() * std::exp(-h * (std::fmod(t, 0.5) > 0.24 ? 38 : 80)); l = r = (float)(0.8 * s); } },
        { "2 plucked chords - Medium Hall", "Medium Hall", 8, 12, [](double t, float& l, float& r) {
            static const double C[4][5] = { { 110, 164.81, 220, 261.63, 329.63 }, { 87.31, 130.81, 174.61, 220, 261.63 }, { 130.81, 196, 261.63, 329.63, 392 }, { 98, 146.83, 196, 246.94, 293.66 } };
            const int c = (int)(t / 2) % 4; double a = 0, b = 0; for (int n = 0; n < 5; ++n) { const double u = std::fmod(t, 2.0) - n * 0.13; if (u < 0) continue; double x = 0; for (int h = 1; h < 9; ++h) x += std::sin(6.283185307 * C[c][n] * h * u) / h * std::exp(-u * (1.6 + 1.4 * h)); const double p = 0.3 + 0.1 * n; a += x * (1 - p); b += x * p; } l = (float)(0.36 * a); r = (float)(0.36 * b); } },
        { "3 voice - Vocal Plate", "Vocal Plate", 7, 10, [lp](double t, float& l, float& r) {
            static const double N[7] = { 220, 246.94, 261.63, 329.63, 293.66, 246.94, 220 }; const double u = std::fmod(t, 1.0); const int n = std::min(6, (int)t);
            const double hz = N[n] * (1 + 0.006 * std::sin(6.283185307 * 5.3 * t) * std::min(1.0, u * 3)), e = std::min(1.0, u * 25) * std::min(1.0, std::max(0.0, (0.72 - u) * 14));
            auto& z = *lp; z[6] = std::fmod(z[6] + hz / 48000.0, 1.0); const double x = (2 * z[6] - 1) * e; double y = 0;       // a saw through three formants, "ah" to "oh"
            const double m = 0.5 - 0.5 * std::cos(6.283185307 * t / 3.5), F[3] = { 730 - 230 * m, 1180 - 320 * m, 2600 }, G[3] = { 1.0, 0.7, 0.35 };
            for (int i = 0; i < 3; ++i) { const double w = 2 * std::sin(3.14159265 * F[i] / 48000), d = 0.11; z[(size_t)i * 2] += w * z[(size_t)i * 2 + 1]; z[(size_t)i * 2 + 1] += w * (x - z[(size_t)i * 2] - d * z[(size_t)i * 2 + 1]); y += G[i] * d * 2.4 * z[(size_t)i * 2 + 1]; } l = r = (float)(0.8 * y); } },
        { "4 pad - Endless Pad", "Endless Pad", 8, 22, [](double t, float& l, float& r) {
            double a = 0, b = 0; for (double f : { 130.81, 196.0, 233.08, 293.66, 349.23 }) { a += wave(f * 0.9985, t, 7, 1.5); b += wave(f * 1.0015, t, 7, 1.5); } const double e = std::min(1.0, t / 2.5) * std::min(1.0, std::max(0.0, (8 - t) / 1.5)); l = (float)(0.10 * e * a); r = (float)(0.10 * e * b); } },
        { "5 snare hit - Large Hall", "Large Hall", 1, 4.5, [=](double t, float& l, float& r) { l = r = (float)(0.7 * snare(t - 0.05)); } },
    };
    for (const Demo& d : list) { Run r(48000); const Settings s = program(programOf(d.prog)); r.go(s, 0.1, silence()); r.L.clear(); r.R.clear(); r.t = 0; r.go(s, d.play, d.src); r.go(s, d.all - d.play, silence()); save(dir + "/" + d.file + ".wav", r.L, r.R, 48000); }
}
