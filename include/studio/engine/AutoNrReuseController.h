#pragma once
#include <cmath>
#include <cstdint>
#include <optional>

namespace studio::engine {
// Chooses the NR inference reuse level in Auto (pipeline/NrReuse.h): 0 infers
// every frame, 1/2/3 reuse one frame in every 4/3/2.
//
// Unlike the NR size pool a level change costs nothing (no instance rebuild,
// no drained presentation). It reuses more when the time is over the budget, and
// less only when that is predicted to fit with clear room to spare, using the
// measured NR inference time: between the two nothing moves. After a change the
// next one waits for its effect, and a lowering that did not hold makes the next
// try wait four times as long, up to two minutes.
//
// Inputs come from the same one-second FrameFlowWindow:
//   meanMs - mean enhancement processing per source frame. Reuse lowers the
//            mean; the P95 stays an inferred frame's cost, so it cannot judge.
//   nrMs   - mean NR inference time of an inferred frame, all layers.
//   budget - 80% of the transport frame interval, as for the size pool.
// With frame generation the three are about the whole group instead: the usual cost of a
// source frame and its generated frames at the chosen multiplier, against the user's
// threshold. NR alone always looked affordable, and the multiplier gave way first.
class AutoNrReuseController {
public:
    static constexpr unsigned kMaxLevel = 3;
    static constexpr double reusedShare(unsigned level) {
        return level == 1 ? 0.25 : level == 2 ? 1.0 / 3.0 : level == 3 ? 0.5 : 0.0;
    }
    void reset(int64_t now100ns, unsigned level = 0) {
        level_ = level > kMaxLevel ? 0 : level;
        discardObservations(now100ns);
        loweredAt_.reset(); changedAt_.reset(); wait_ = kFirstWait;
    }
    // Something else just changed the load (the multiplier): see what it gives first.
    void hold(int64_t until100ns) {
        if (until100ns > next_) next_ = until100ns;
        overSince_.reset(); lowSince_.reset();
    }
    void discardObservations(int64_t now100ns) {
        next_ = now100ns + kSettle;
        overSince_.reset();
        lowSince_.reset();
    }
    std::optional<unsigned> observe(int64_t now100ns, std::optional<double> meanMs, uint64_t samples,
                                    std::optional<double> nrMs, double budgetMs, double lowerFit = kLowerFit, double earlyFit = 1.0) {
        if (now100ns < next_) return {};
        next_ = now100ns + kStep;
        if (!meanMs || !std::isfinite(*meanMs) || *meanMs <= 0 || samples < 8 ||
            !std::isfinite(budgetMs) || budgetMs <= 0) {
            // A stall restarts the one-second window. That is no sign of relief:
            // forgetting the overload here kept Auto from ever reacting to it.
            if (!lastOver_ || now100ns - *lastOver_ > kStale) overSince_.reset();
            lowSince_.reset();
            return {};
        }
        // The first level hardly shows: it comes before the budget is used up, when the load
        // stays there, and keeps the margin that swallows the game's own hitches.
        const bool over = *meanMs > (level_ ? budgetMs : budgetMs * earlyFit), early = *meanMs <= budgetMs;
        if (loweredAt_ && now100ns - *loweredAt_ > kLasted) { loweredAt_.reset(); wait_ = kFirstWait; }
        if (over) { lastOver_ = now100ns; if (!overSince_) overSince_ = now100ns; }
        else overSince_.reset();
        bool fitsLower = false;
        if (level_ > 0 && !over) {
            // The inferences one level down would add back. Without an NR
            // measurement assume the whole mean, which only delays a step down.
            const double perInference = nrMs && std::isfinite(*nrMs) && *nrMs > 0 ? *nrMs : *meanMs;
            const double added = (reusedShare(level_) - reusedShare(level_ - 1)) * perInference;
            fitsLower = *meanMs + added < budgetMs * lowerFit * (level_ == 1 ? earlyFit : 1.0);
        }
        if (fitsLower) { if (!lowSince_) lowSince_ = now100ns; }
        else lowSince_.reset();
        if (over && level_ < kMaxLevel && now100ns - *overSince_ >= (early ? kEarlyAfter : kRaiseAfter)) {
            if (loweredAt_) { wait_ = wait_ * 4 < kLongestWait ? wait_ * 4 : kLongestWait; loweredAt_.reset(); }
            return change(now100ns, level_ + 1);
        }
        if (fitsLower && now100ns - *lowSince_ >= kLowerAfter && (!changedAt_ || now100ns - *changedAt_ >= wait_)) {
            loweredAt_ = now100ns;
            return change(now100ns, level_ - 1);
        }
        return {};
    }
    unsigned level() const { return level_; }
    // Over the budget, and the levels still to come would be enough: the multiplier can
    // wait for them (at most the three steps). When they would not, it goes down at once.
    bool canRelieve(double meanMs, double nrMs, double budgetMs) const {
        return level_ < kMaxLevel && meanMs > budgetMs && nrMs > 0 &&
            meanMs - (reusedShare(kMaxLevel) - reusedShare(level_)) * nrMs <= budgetMs;
    }
    static constexpr double kGroupLowerFit = 0.92; // the user's threshold already keeps a margin
    // The first level comes at 80 % of the time, whatever the user's threshold (60 to 110 %).
    static constexpr double groupEarlyFit(double threshold) { return threshold > 0.8 ? 0.8 / threshold : 1.0; }

private:
    // The flow window spans one second and refreshes every 0.25 s: after a
    // change, wait until it holds only frames measured at the new level.
    static constexpr int64_t kSettle = 12500000, kAfterRaise = 15000000, kAfterLower = 25000000, kStep = 2500000;
    static constexpr int64_t kRaiseAfter = 5000000, kEarlyAfter = 30000000, kLowerAfter = 150000000, kStale = 20000000;
    static constexpr int64_t kFirstWait = 200000000, kLongestWait = 1200000000, kLasted = 300000000;
    static constexpr double kLowerFit = 0.80;
    std::optional<unsigned> change(int64_t now100ns, unsigned level) {
        const bool raised = level > level_;
        level_ = level;
        discardObservations(now100ns);
        next_ = now100ns + (raised ? kAfterRaise : kAfterLower);
        changedAt_ = now100ns; lastOver_.reset();
        return level_;
    }
    unsigned level_ = 0;
    int64_t next_ = 0;
    int64_t wait_ = kFirstWait;
    std::optional<int64_t> overSince_, lowSince_, lastOver_, loweredAt_, changedAt_;
};
}
