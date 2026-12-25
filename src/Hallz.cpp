// Hallz.cpp - Hallz: the big studio hall of the 1980s with the remote on the desk. Insert, send or master effect for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// The sound is in src/hz_engine.h (signal flow in its header), the start of the reverb in src/hz_contour.h, the parameter list, the value
// texts and the programs in src/hz_params.h. This file feeds the engine and lights the red glass: 48 bars that show how the reverb
// begins (worked out from Shape, Spread, Size, Predelay and Reverb Time, not measured) and an input meter a side.
//
// Threads: a screen thread writes and announces those read-only parameters (the Limitz / Pumpz pattern). The bars move only when a control
// that shapes them moved; the meters at most 15 times a second: about 60 announcements a second with music, none in silence. process() never
// calls the host (the exceptions: the short report after a preset pick, gc_preset_report.h, and one request to redraw the value texts after
// Size, Link or a load, because Reverb Time, Spread and Wander show what they are at this Size). prepare() / reset() may arrive on another thread while
// process() runs, so they only raise a flag.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "hz_engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace hz;

class Hallz : public mpc::Plugin
{
public:
    Hallz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        slider(kOutput);
        list("algo", "Algorithm", { "Random Hall", "Hall", "Room", "Plate", "Ambience" }, 0);
        for (int p = kTime; p <= kDecayOpt; ++p) slider(p);
        list("link", "Link", { "Reverb", "Effects" }, 0);          // Reverb: Size leads Reverb Time and Spread. Effects: each its own
        for (int p = kMix; p <= kTail; ++p) slider(p);
        addParam(boolParam("engage", "Engage", true));
        addParam(boolParam("hold", "Hold", false));                // nothing in, nothing lost: the moment stays
        for (int p = kLowCut; p <= kConvert; ++p) slider(p);
        for (int p = kRing; p <= kSolder; ++p) slider(p);          // BENT
        list("b_wire", "Wire", { "Norm", "Cross", "Hot" }, 0);
        addParam(boolParam("bend", "Bend", false));
        auto show = [this](const char* i, const char* n) { Param p = floatParam(i, n, 0, 1, 0, "", 4); p.automatable = false; addParam(p); };
        char id[16], name[20];
        for (int i = 0; i < kBars; ++i) { std::snprintf(id, sizeof id, "d_e%02d", i); std::snprintf(name, sizeof name, "Picture %d", i + 1); show(id, name); }
        show("d_ml", "In Level L"); show("d_mr", "In Level R");
        if (numParams() != kNumParams) mpc::log("Hallz: parameter count mismatch");
        for (const Prog& p : kProgs)
        {
            std::vector<float> v((size_t)kNumParams, 0.0f);
            placesOf(p, v.data());
            addProgram(p.name, v);
        }
        for (int i = 0; i < kNumUser; ++i)                         // the grids, so process() needs no pow()
        {
            const int c = controlOf(i);
            if (c < 0) continue;
            grid_[i].resize((size_t)kCtl[c].steps);
            for (int k = 0; k < kCtl[c].steps; ++k) grid_[i][(size_t)k] = valueAt(kCtl[c], k);
        }
        std::fill(std::begin(shown_), std::end(shown_), -1.0f);
    }

    ~Hallz() override { stopScreen(); }

    // Called by the entry point below: the thread never sees a half-built or half-deleted plugin.
    void startScreen()
    {
#if !defined(__wasm__)
        if (!screen_.joinable()) screen_ = std::thread([this] { screenLoop(); });
#endif
    }
    void stopScreen()
    {
        { std::lock_guard<std::mutex> lk(mutex_); stop_.store(true); }
        wake_.notify_all();
        if (screen_.joinable()) screen_.join();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override { pendingFs_.store(sampleRate > 1000.0 ? sampleRate : 44100.0, std::memory_order_release); }
    void reset() override
    {
        resetPending_.store(true, std::memory_order_release);
        resync_.store(true, std::memory_order_release);            // a load: show everything again
    }

    void process(mpc::ProcessContext& ctx) override
    {
        mpc::ScopedDenormalsOff noDenormals;
        const double fs = pendingFs_.exchange(0.0, std::memory_order_acq_rel);
        if (fs > 0.0) { engine_.prepare((float)fs); resetPending_.store(false, std::memory_order_relaxed); }
        if (resetPending_.exchange(false, std::memory_order_acq_rel)) engine_.reset();
        if (ctx.numInputs < 1 || ctx.numOutputs < 1) return;
        Settings s;
        read(s.v);
        redrawTexts(s.v);
        Clock clk;
        clk.valid = ctx.transport.ppqValid; clk.playing = ctx.transport.playing;
        clk.bpm = ctx.transport.tempoValid ? ctx.transport.bpm : 120.0;
        clk.ppq = ctx.transport.ppqPos;
        bpm_.store((float)clk.bpm, std::memory_order_relaxed);
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
        for (int pos = 0; pos < ctx.numFrames; pos += kScratch)
        {
            const int n = std::min(kScratch, ctx.numFrames - pos);
            engine_.process(s, clk, inL + pos, inR + pos, ctx.outputs[0] + pos, ctx.numOutputs > 1 ? ctx.outputs[1] + pos : scratch_, n);
        }
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        if (index >= kNumUser) { out.clear(); return true; }
        const int c = controlOf(index);
        if (c < 0) return false;
        const float size = valueAt(kCtl[controlOf(kSize)], stepAt(kCtl[controlOf(kSize)], getNormalised(kSize)));
        out = textOf(kCtl[c], valueAt(kCtl[c], stepAt(kCtl[c], v)), size, get(kLink) < 0.5f);
        return true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Hallz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('H', 'l', 'l', 'z');   // == "uid" in plugin.json
        i.version = 1000;                                 // 0.1.0 = X*10000 + Y*1000 + Z*10
        i.isInstrument = false;
        i.numInputs = 2;
        i.numOutputs = 2;
        i.sendsMidi = false;
        i.wantsMidi = false;
        i.tailSamples = 0;     // the reverb rings on
        return i;
    }

    void slider(int p)
    {
        const Control& k = kCtl[controlOf(p)];
        addParam(mpc::floatParam(k.id, k.name, 0.0f, 1.0f, (float)stepOf(k, k.def) / (float)(k.steps - 1), "", 4));
    }
    void list(const char* id, const char* name, std::vector<std::string> items, int def) { addParam(mpc::choiceParam(id, name, std::move(items), def)); }
    void read(float* v) const
    {
        for (int i = 0; i < kNumUser; ++i)
        {
            const int last = (int)grid_[i].size() - 1;
            v[i] = last < 1 ? get(i) : grid_[i][(size_t)std::min(std::max((int)(getNormalised(i) * (float)last + 0.5f), 0), last)];
        }
    }

    // ---- screen thread ----
    static constexpr int kShownCount = kNumParams - kNumUser;

    void screenLoop()
    {
        std::unique_lock<std::mutex> lk(mutex_);
        while (!stop_.load())
        {
            wake_.wait_for(lk, std::chrono::milliseconds(30), [this] { return stop_.load(); });
            if (!stop_.load()) screenTick();
        }
    }

    void show(int p, float norm)       // announced only when it changed (or something else wrote it)
    {
        const int i = p - kNumUser;
        if (getNormalised(p) == norm && shown_[i] == norm) return;
        setNormalised(p, norm);
        shown_[i] = norm;
        notifyHostParameterChanged(p);
    }

    void screenTick()
    {
        const bool again = resync_.exchange(false, std::memory_order_acq_rel);
        if (again) std::fill(std::begin(shown_), std::end(shown_), -1.0f);
        if (++beat_ % 2 != 0 && !again) return;                    // every 60 ms
        float v[kNumUser];
        read(v);
        const float beats = kNotes[std::min(std::max((int)(v[kSync] + 0.5f), 0), 13)].beats;
        const float pre = beats > 0.0f ? std::min(60000.0f * beats / std::max(bpm_.load(std::memory_order_relaxed), 20.0f), 1500.0f) : v[kPredelay];
        float now[kNumUser + 1];
        std::copy(v, v + kNumUser, now); now[kNumUser] = pre;
        if (again || !std::equal(now, now + kNumUser + 1, drawn_))
        {
            std::copy(now, now + kNumUser + 1, drawn_);
            float bars[kBars];
            pictureOf(v, pre, bars);
            for (int i = 0; i < kBars; ++i) wantBar_[i] = std::floor(bars[i] * (float)kBarRows + 0.5f) / (float)kBarRows;
        }
        for (int i = 0; i < kBars; ++i) show(kEnv0 + i, wantBar_[i]);
        Screen& sc = engine_.screen();
        const auto t = std::chrono::steady_clock::now();
        const float gone = std::min(std::chrono::duration<float>(t - last_).count(), 1.0f), fall = std::pow(10.0f, -2.0f * gone);      // 40 dB a second
        last_ = t;
        for (int c = 0; c < 2; ++c)
        {
            const float p = (c ? sc.inR : sc.inL).exchange(0.0f, std::memory_order_relaxed);
            level_[c] = std::max(p, level_[c] * fall);
            int n = 0;                                             // 0 on the scale is 12 dB below full scale; the last lamp is full scale itself
            for (float step : { 0.0158f, 0.0316f, 0.0631f, 0.1259f, 0.2512f, 0.5012f, 0.8913f, 0.9999f }) if (level_[c] >= step) ++n;
            show(kMeterL + c, (float)n / (float)kLeds);
        }
    }

    // The texts of Reverb Time, Spread and Wander follow Size and Link: ask for one redraw when such a turn rests. Many controls changing
    // together are a program or a project, and those are redrawn by the host and by gc_preset_report.h already.
    void redrawTexts(const float* v)
    {
        int changed = 0;
        for (int i = 0; i < kNumUser; ++i) { changed += v[i] != seen_[i]; }
        const bool scale = v[kSize] != seen_[kSize] || v[kLink] != seen_[kLink];
        std::copy(v, v + kNumUser, seen_);
        if (changed > 4) quiet_ = 0;
        else if (scale) quiet_ = 6;
        else if (quiet_ > 0 && --quiet_ == 0) requestDisplayUpdate();
    }

    static constexpr int kScratch = 1024;
    Engine engine_;
    std::vector<float> grid_[kNumUser];
    std::atomic<double> pendingFs_{ 44100.0 };
    std::atomic<bool> resetPending_{ false };
    std::atomic<float> bpm_{ 120.0f };
    float scratch_[kScratch] = {};
    float seen_[kNumUser] = {};            // audio thread: the settings of the block before
    int quiet_ = 0;

    // screen thread only
    float shown_[kShownCount], wantBar_[kBars] = {}, drawn_[kNumUser + 1] = {}, level_[2] = {};
    uint32_t beat_ = 0;
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();

    std::thread screen_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::atomic<bool> stop_{ false }, resync_{ true };
};

// Entry: GC_PLUGIN_ENTRY's (gc_preset_report.h), plus the screen thread: started once the plugin object is completely
// built, stopped on effClose before it is deleted.
namespace {
VstIntPtr hallzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    if (opcode == effClose && e != nullptr && e->object != nullptr)
        static_cast<Hallz*>(static_cast<mpc::Plugin*>(e->object))->stopScreen();
    return gc::PresetReporting<Hallz>::dispatcher(e, opcode, index, value, ptr, opt);
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<Hallz>::create(host);
    if (e == nullptr) return nullptr;
    e->dispatcher = &hallzDispatcher;
    if (e->object != nullptr) static_cast<Hallz*>(static_cast<mpc::Plugin*>(e->object))->startScreen();
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
