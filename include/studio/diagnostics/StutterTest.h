// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// The stutter test, started by a button. It measures the motion as it is, then one step after the
// other, builds on what helped, and ends with a recommendation. Everything is put back before the
// result is shown: only the user applies it. Pure logic; the bridge carries the steps out.
#include "studio/diagnostics/StutterMonitor.h"
#include <vector>

namespace studio::diagnostics {
enum class StutterStep : unsigned { None, GpuPriority, GpuEqual, FasterFrames, FewerFrames };

class StutterTest {
public:
    enum class Phase { Idle, Baseline, Trying, Done };
    enum class Act { Nothing, Apply, Keep, Undo, Finish };
    struct Measure { double badness = 0, perMinute = 0, gameFps = 0, shownFps = 0; };
    struct Tried { StutterStep step; bool helped; };
    struct Decision { Act act = Act::Nothing; StutterStep step = StutterStep::None; double before = 0, after = 0; };
    static constexpr double kSettle = 5, kMeasure = 15, kSmooth = .15;

    void reset() { *this = {}; }
    void begin(std::vector<StutterStep> steps) { reset(); steps_ = std::move(steps); phase_ = Phase::Baseline; }
    Phase phase() const { return phase_; }
    bool running() const { return phase_ == Phase::Baseline || phase_ == Phase::Trying; }
    StutterStep trying() const { return trying_; }
    const std::vector<Tried>& tried() const { return tried_; }
    const Measure& before() const { return before_; }
    const Measure& after() const { return best_; }
    bool wasSmooth() const { return phase_ == Phase::Done && before_.badness < kSmooth; }
    double secondsLeft() const { return running() ? std::max(0.0, double(1 + steps_.size() - next_ + (trying_ != StutterStep::None)) * (kSettle + kMeasure) - elapsed_ - (phase_ == Phase::Trying) * (kSettle + kMeasure)) : 0; }
    double progress() const { const double all = double(1 + steps_.size()) * (kSettle + kMeasure); return phase_ == Phase::Done ? 1 : running() ? std::clamp(1 - secondsLeft() / all, 0.0, 1.0) : 0; }
    // What helped. Of the two ways to share the card only the last one counts: it was better still.
    std::vector<StutterStep> recommended() const {
        std::vector<StutterStep> out;
        if (phase_ != Phase::Done) return out;
        for (const auto& t : tried_) if (t.helped) { if (t.step == StutterStep::GpuEqual) std::erase(out, StutterStep::GpuPriority); out.push_back(t.step); }
        return out;
    }

    // How broken the last seconds were, 0 = smooth. The same number before and after a step.
    static Measure measure(const StutterReport& r, unsigned seconds) {
        Measure m; double hitches = 0; unsigned n = 0;
        for (auto i = r.history.rbegin(); i != r.history.rend() && n < seconds; ++i) {
            if (!(i->gameFps > 0)) continue; // a menu, a still picture
            ++n; hitches += i->hitches; m.gameFps += i->gameFps; m.shownFps += i->shownFps;
            m.badness += std::min(3u, i->hitches) + (r.targetFps > 0 ? std::max(0.0, 1 - i->gameFps / r.targetFps) * 20 : 0);
        }
        if (n) { m.badness /= n; m.gameFps /= n; m.shownFps /= n; m.perMinute = hitches * 60 / n; }
        return m;
    }
    // Once a second; moving = the game gave pictures that can be judged.
    Decision update(const StutterReport& r, bool moving, double seconds) {
        if (!running()) return {};
        if (phase_ == Phase::Trying && trying_ == StutterStep::None) {
            if (next_ >= steps_.size()) { phase_ = Phase::Done; return {Act::Finish, StutterStep::None, before_.badness, best_.badness}; }
            trying_ = steps_[next_++]; elapsed_ = 0;
            return {Act::Apply, trying_, best_.badness, 0};
        }
        if (!moving) return {}; // the clock waits with the game
        elapsed_ += seconds;
        if (elapsed_ < kSettle + kMeasure) return {};
        const auto now = measure(r, unsigned(kMeasure));
        elapsed_ = 0;
        if (phase_ == Phase::Baseline) {
            before_ = best_ = now; phase_ = Phase::Trying;
            if (now.badness < kSmooth) next_ = steps_.size(); // nothing to correct
            return {};
        }
        const auto step = trying_; const double was = best_.badness;
        const bool helped = now.badness < was * .7 && was - now.badness >= .2; // a clear gain, not a lucky moment
        tried_.push_back({step, helped}); trying_ = StutterStep::None;
        if (helped) { best_ = now; if (now.badness < kSmooth) next_ = steps_.size(); }
        return {helped ? Act::Keep : Act::Undo, step, was, now.badness};
    }
private:
    Phase phase_ = Phase::Idle;
    StutterStep trying_ = StutterStep::None;
    std::vector<StutterStep> steps_;
    std::vector<Tried> tried_;
    size_t next_ = 0;
    double elapsed_ = 0;
    Measure before_, best_;
};
}
