// screen_test.cpp - Hallz: the real plugin object with a fake host that counts announcements. The glass shows the start of the reverb, the
// meters move with the music and rest in silence, the value texts follow Size, a project comes back as it was. SPDX-License-Identifier: MIT
#include "../src/Hallz.cpp"

static std::atomic<int> told{ 0 }, redraws{ 0 };
static VstIntPtr hostCall(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterAutomate) told.fetch_add(1);
    if (op == audioMasterUpdateDisplay) { redraws.fetch_add(1); return 1; }
    return op == audioMasterVersion ? 2400 : 0;
}

int main()
{
    int bad = 0;
    auto check = [&](bool ok, const std::string& what, double got) { if (!ok) ++bad; std::printf("%s  %-66s %8.3f\n", ok ? "ok  " : "FAIL", what.c_str(), got); };
    AEffect* e = VSTPluginMain(hostCall);
    auto call = [&](VstInt32 op, VstInt32 i = 0, VstIntPtr v = 0, void* p = nullptr, float o = 0) { return e->dispatcher(e, op, i, v, p, o); };
    call(effOpen); call(effSetSampleRate, 0, 0, nullptr, 48000.0f); call(effSetBlockSize, 0, 128); call(effMainsChanged, 0, 1);
    auto pick = [&](const char* n) { for (int k = 0; k < kNumProgs; ++k) if (std::string(kProgs[k].name) == n) call(effSetProgram, 0, k); };
    auto get = [&](int p) { return e->getParameter(e, p); };
    auto words = [&](int p) { char t[64] = {}; call(effGetParamDisplay, p, 0, t); return std::string(t); };
    std::vector<float> l(128), r(128); float* io[2] = { l.data(), r.data() };
    int n = 0; float lo = 9, hi = 0;
    auto run = [&](double sec, float amp)
    {
        const auto t0 = std::chrono::steady_clock::now(); const int from = n;
        while (n - from < (int)(sec * 48000))
        {
            for (int i = 0; i < 128; ++i, ++n) l[(size_t)i] = r[(size_t)i] = amp * std::exp(-(float)(n % 24000) / 5000.0f) * std::sin((float)n * 0.02f);
            e->processReplacing(e, io, io, 128);
            lo = std::min(lo, get(kMeterL)); hi = std::max(hi, get(kMeterL));
            std::this_thread::sleep_until(t0 + std::chrono::duration<double>((n - from) / 48000.0));
        }
    };
    auto bar = [&](int ms) { return get(kEnv0 + ms * kBars / 1000); };
    pick("Large Hall"); run(0.6, 0.8f); told = 0; lo = 9; hi = 0; run(3.0, 0.8f); const int loud = told;
    check(hi > 0.7f && hi - lo > 0.3f, "the meters move with the drums", hi - lo);
    check(loud > 10 && loud < 3 * 120, "announcements a second, playing", loud / 3.0);
    run(2.0, 0); told = 0; run(1.0, 0);
    check(told == 0, "announcements a second, silence", told);
    // the picture keeps to the contract of Shape and Spread
    const auto turn = [&](int p, float to) { e->setParameter(e, p, to); };
    turn(kPredelay, 0); turn(kTime, 0.42f); turn(kShape, 0); run(0.3, 0); check(bar(10) > 0.95f && bar(400) < bar(100), "Shape 0: loudest at once, then down", bar(400));
    turn(kShape, 255.0f / 255); run(0.3, 0); int top = 0; for (int i = 0; i < kBars; ++i) if (get(kEnv0 + i) > get(kEnv0 + top)) top = i;
    check(top > 12, "Shape 255: the loudest bar comes late (ms)", top * 1000.0 / kBars);
    turn(kShape, 0); turn(kPredelay, stepOf(kCtl[controlOf(kPredelay)], 300) / 300.0f); run(0.3, 0); check(bar(200) == 0 && bar(330) > 0.9f, "Predelay 300 ms: dark until then", bar(200));
    turn(kLevLL, 1); turn(kDelLL, stepOf(kCtl[controlOf(kDelLL)], 100) / 300.0f); run(0.3, 0); check(bar(100) > 0.9f || bar(80) > 0.9f, "an echo stands before it", bar(100));
    // the texts follow Size
    pick("Large Hall"); run(0.4, 0); const std::string a = words(kTime), s0 = words(kSpread); redraws = 0; turn(kSize, 9.0f / 38); run(0.4, 0); const std::string b = words(kTime);
    check(a != b && s0 != words(kSpread), "Reverb Time at 37 m and at 10 m: " + a + " / " + b, 0); check(redraws == 1, "   the texts are redrawn once", redraws);
    turn(kLink, 1); check(words(kTime) != b, "Link on Effects: Size leaves it alone: " + words(kTime), 0);
    turn(kTime, 1); check(words(kTime) == "Infinite", "the top of Reverb Time", 0);
    // every text fits its window and the host's 32 characters
    size_t longest = 0; std::string which; for (int p = 0; p < kNumUser; ++p) for (int i = 0; i <= 300; ++i) { turn(p, (float)i / 300); const std::string w = words(p); if (w.size() > longest) { longest = w.size(); which = w; } }
    check(longest <= 11, "the longest value text: " + which, (double)longest);
    // state
    std::vector<float> want; for (int p = 0; p < kNumUser; ++p) turn(p, (float)((p * 37) % 101) / 100.0f);
    for (int p = 0; p < kNumUser; ++p) want.push_back(get(p));
    void* chunk = nullptr; const VstIntPtr size = call(effGetChunk, 0, 0, &chunk); std::vector<char> keep((char*)chunk, (char*)chunk + size);
    pick("Snare Plate"); call(effSetChunk, 0, size, keep.data()); run(0.2, 0); double off = 0; for (int p = 0; p < kNumUser; ++p) off = std::max(off, (double)std::fabs(want[(size_t)p] - get(p)));
    check(off < 1e-6, "a project comes back", off);
    // every program lands on its own numbers
    double worst = 0; std::string who; for (int k = 0; k < kNumProgs; ++k) { call(effSetProgram, 0, k); const Control& c = kCtl[controlOf(kTime)]; const float link = kProgs[k].link == 0 ? kMaxSize / kProgs[k].size : 1.0f, v = valueAt(c, stepAt(c, get(kTime))) / link; const double q = std::fabs(v / kProgs[k].rt - 1); if (q > worst) { worst = q; who = kProgs[k].name; } }
    check(worst < 0.02, "programs: Reverb Time within a step of the wanted one (" + who + ")", worst);
    call(effMainsChanged, 0, 0); call(effClose);
    std::printf("screen: %d failed\n", bad);
    return bad ? 1 : 0;
}
