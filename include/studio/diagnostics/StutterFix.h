// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// The automatic correction. It does not trust the diagnosis blindly: it takes one step, watches
// the motion for a while and keeps the step only when it helped. Otherwise it is put back and the
// next one is tried. Pure logic; the bridge carries the steps out.
#include "studio/diagnostics/StutterMonitor.h"
#include <vector>

namespace studio::diagnostics {
enum class StutterStep : unsigned { None, GpuPriority, GpuEqual, FasterFrames, FewerFrames };
struct StutterFixContext { bool canPriority = false, canEqual = false, canFaster = false, canFewer = false; };

class StutterFix {
public:
    enum class Act { Nothing, Apply, Keep, Revert };
    struct Decision { Act act = Act::Nothing; StutterStep step = StutterStep::None; double before = 0, after = 0; };
    static constexpr double kConfirm = 12, kSettle = 4, kMeasure = 16;
    void reset() { *this = {}; }
    StutterStep trying() const { return trying_; }
    const std::vector<StutterStep>& kept() const { return kept_; }
    bool exhausted() const { return exhausted_; }

    // badness(): how broken the last seconds were, 0 = smooth. Same number before and after a step.
    static double badness(const StutterReport& r, unsigned seconds) {
        double sum = 0; unsigned n = 0;
        for (auto i = r.history.rbegin(); i != r.history.rend() && n < seconds; ++i, ++n) {
            double b = std::min(3u, i->hitches);
            if (r.targetFps > 0 && i->gameFps > 0) b += std::max(0.0, 1 - i->gameFps / r.targetFps) * 20;
            sum += b;
        }
        return n ? sum / n : 0;
    }
    Decision update(const StutterReport& r, const StutterFixContext& c, double seconds) {
        if (trying_ != StutterStep::None) {
            elapsed_ += seconds;
            if (elapsed_ < kSettle + kMeasure) return {};
            Decision d{Act::Revert, trying_, before_, badness(r, unsigned(kMeasure))};
            // A clear gain, not a lucky moment.
            if (d.after < before_ * .6) { d.act = Act::Keep; kept_.push_back(trying_); } else failed_.push_back(trying_);
            trying_ = StutterStep::None; elapsed_ = 0; wait_ = kConfirm; return d;
        }
        if (wait_ > 0) { wait_ -= seconds; return {}; }
        if (!r.ready || !r.active || r.sinceSeconds < kConfirm) return {};
        const auto step = next(r.cause, c);
        if (step == StutterStep::None) { exhausted_ = true; return {}; }
        exhausted_ = false; trying_ = step; elapsed_ = 0; before_ = badness(r, unsigned(kConfirm));
        return {Act::Apply, step, before_, 0};
    }
private:
    bool tried(StutterStep s) const { return std::count(failed_.begin(), failed_.end(), s) > 0; }
    StutterStep next(StutterCause cause, const StutterFixContext& c) const {
        const bool load = cause == StutterCause::GpuShared || cause == StutterCause::GameRate || cause == StutterCause::GameHitch;
        // Letting the game go first costs no picture quality, so it always comes first.
        if (load && c.canPriority && !tried(StutterStep::GpuPriority)) return StutterStep::GpuPriority;
        if (load && c.canEqual && !tried(StutterStep::GpuEqual)) return StutterStep::GpuEqual;
        if (cause == StutterCause::GpuShared || cause == StutterCause::GpuOurs || cause == StutterCause::GameRate) {
            if (c.canFaster && !tried(StutterStep::FasterFrames)) return StutterStep::FasterFrames;
            if (c.canFewer && !tried(StutterStep::FewerFrames)) return StutterStep::FewerFrames;
        }
        return StutterStep::None;
    }
    StutterStep trying_ = StutterStep::None;
    std::vector<StutterStep> kept_, failed_;
    double elapsed_ = 0, wait_ = 0, before_ = 0;
    bool exhausted_ = false;
};
}
