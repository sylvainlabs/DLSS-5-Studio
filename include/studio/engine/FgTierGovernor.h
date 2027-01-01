// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <utility>
#include "studio/engine/DisplayFgBudget.h"
#include "studio/engine/FgKeepPolicy.h"

namespace studio::engine {
// Chooses the multiplier a live source can really hold, from the chosen one down to 2X,
// never from a single frame: 4X goes to 3X when 3X is estimated to fit, to 2X only when not.
//
// Two thresholds, so that nothing moves between them: down when the picture no longer fits,
// up only with clear room to spare. After each change the next one waits until its effect shows.
//
// Down: the median group is above the user's threshold over the last three seconds, or far above
// it over the last one; or one group in ten is above the spike allowance and fewer generated
// frames would bring it back. A game that loads something for half a second makes every group of
// that moment late: no multiplier helps, and it is over before the change shows. Up: over the last five seconds even the P95 of the
// next multiplier up would stay well under the threshold (kUpMargin), one step at a time, at the pace the game
// keeps when it runs well: a game that slows down for a moment gives no lasting room. A return that does not last makes the
// wait before the next one four times as long, up to two minutes, so a load that comes and goes settles instead of flipping.
//
// Each sample keeps the base cost apart from the generated frames, so the cost of every
// multiplier is estimated without having to try it. The first generated frame carries the
// preparation of the pair: VFG High at 4K takes 5.7 ms for one and 8.1 ms for three. Until
// two counts were measured, the first is taken as twice the next ones.
class FgTierGovernor {
    struct Sample { int64_t at; double base, fg; unsigned frames; };
    static constexpr int64_t kSecond = 10000000;
    static constexpr int64_t kDownWindow = kSecond, kSteadyWindow = 3 * kSecond, kUpWindow = 5 * kSecond, kDownDwell = 5 * kSecond / 2, kFailDwell = kSecond, kPaceWindow = 15 * kSecond;
    static constexpr int64_t kFirstWait = 10 * kSecond, kLongestWait = 120 * kSecond, kLasted = 30 * kSecond, kBlame = 5 * kSecond, kSettle = 2 * kSecond;
    static constexpr double kUpMargin = 0.90, kStrong = 1.15;
    static constexpr size_t kMinSamples = 12, kMaxSamples = 512, kMaxBeats = 2048;
    std::deque<Sample> samples_;
    std::deque<std::pair<int64_t, double>> beats_; // the source interval of the last pairs, over kPaceWindow
    unsigned ceiling_ = 0, tier_ = 0;
    int64_t startedAt_ = 0, changedAt_ = 0, raisedAt_ = 0, heldUntil_ = 0, wait_ = kFirstWait;
    bool averaged_ = false;                  // NR reuse is at work
    double reasonUsual_ = 0, reasonHigh_ = 0;
    double beat_ = 0;                        // the interval the last decision was judged on
    double fg_ = 0; unsigned frames_ = 0;    // the last measured group
    std::array<double, 8> steady_{};         // [generated frames] usual cost, 0 = never measured

    double shape(unsigned frames) const {
        if (frames < steady_.size() && steady_[frames] > 0) return steady_[frames];
        unsigned low = 0, high = 0;
        for (unsigned i = 1; i < steady_.size(); ++i) if (steady_[i] > 0) { if (!low) low = i; high = i; }
        if (!low) return double(frames + 1);
        if (low == high) return steady_[low] * double(frames + 1) / double(low + 1);
        const double each = std::max(0.0, (steady_[high] - steady_[low]) / double(high - low));
        return std::max(0.1, steady_[low] + each * (double(frames) - double(low)));
    }
    double cost(const Sample& s, unsigned tier) const { return s.base + s.fg * shape(tier - 1) / shape(s.frames); }
    // The cost that `percent` of the groups in the window stay within; -1 without enough of them.
    double quantile(unsigned tier, int64_t now, int64_t window, size_t percent) const {
        std::array<double, kMaxSamples> v; size_t n = 0;
        for (const auto& s : samples_) if (s.at >= now - window) v[n++] = cost(s, tier);
        if (n < kMinSamples) return -1;
        const auto i = (n * percent + 99) / 100 - 1;
        std::nth_element(v.begin(), v.begin() + i, v.begin() + n);
        return v[i];
    }
    // The usual interval: one late game frame (33 -> 51 ms) gives no more time to the next ones.
    double usualBeat(int64_t now, double ms) {
        while (!beats_.empty() && (beats_.size() >= kMaxBeats || beats_.front().first < now - kPaceWindow)) beats_.pop_front();
        beats_.push_back({now, ms});
        return beatQuantile(now - 3 * kSecond, 2);
    }
    // One beat in `part` since `from` is this short or shorter.
    double beatQuantile(int64_t from, size_t part) const {
        std::array<double, kMaxBeats> v; size_t n = 0;
        for (const auto& b : beats_) if (b.first >= from) v[n++] = b.second;
        const size_t i = (n - 1) / part;
        std::nth_element(v.begin(), v.begin() + i, v.begin() + n);
        return v[i];
    }
    double mean(unsigned tier, int64_t now, int64_t window) const {
        double sum = 0; size_t n = 0;
        for (const auto& s : samples_) if (s.at >= now - window) { sum += cost(s, tier); ++n; }
        return n < kMinSamples ? -1 : sum / double(n);
    }
    // With NR reuse a heavy picture alternates with a light one: only their mean says what
    // the card does. The spike allowance still watches the heavy ones.
    double typical(unsigned tier, int64_t now, int64_t window) const {
        return averaged_ ? mean(tier, now, window) : quantile(tier, now, window, 50);
    }
    static unsigned step(FrameGenerationBackend backend, unsigned from, unsigned ceiling, int by) {
        for (int m = int(from) + by; m >= 2 && m <= int(ceiling); m += by)
            if (displayFgMultiplierSelectable(backend, unsigned(m))) return unsigned(m);
        return from;
    }
    void change(unsigned tier, int64_t now) { tier_ = tier; changedAt_ = now; }
public:
    void reset() { *this = {}; }
    // Something else just lightened or loaded the card (NR reuse): see what it gives first.
    void hold(int64_t until) { heldUntil_ = std::max(heldUntil_, until); }
    void setAveraged(bool on) { averaged_ = on; }
    // The usual cost of one group at `tier` over the last second; -1 without enough of them.
    // NR reuse Auto reads the same figure as the step down, so it always sees the overload first.
    double usualCost(int64_t now, unsigned tier) const { return tier >= 2 && frames_ ? typical(tier, now, kDownWindow) : -1; }
    // One finished group: everything but frame generation, and the time of the `generated`
    // frames it made (0 = none: the last known cost of one frame is kept).
    void observe(int64_t now, double baseMs, double fgMs, unsigned generated) {
        if (!std::isfinite(baseMs) || baseMs < 0 || !std::isfinite(fgMs) || fgMs < 0) return;
        if (generated && fgMs > 0) {
            fg_ = fgMs; frames_ = generated;
            // Low envelope: a loaded moment must not make one count look dearer than another.
            if (generated < steady_.size()) { auto& s = steady_[generated]; s = s > 0 && fgMs > s ? s + 0.02 * (fgMs - s) : fgMs; }
        }
        if (!frames_) return;
        while (!samples_.empty() && (samples_.size() >= kMaxSamples || samples_.front().at < now - kUpWindow)) samples_.pop_front();
        samples_.push_back({now, baseMs, fg_, frames_});
    }
    // The multiplier for the next pair. `ceiling` is the chosen one; a new ceiling starts there.
    unsigned update(int64_t now, unsigned ceiling, double budgetMs, FrameGenerationBackend backend, const FgKeepPolicy& keep) {
        if (ceiling != ceiling_) { ceiling_ = ceiling; tier_ = ceiling; startedAt_ = now; changedAt_ = raisedAt_ = 0; wait_ = kFirstWait; }
        if (ceiling < 3 || !(budgetMs > 0) || keep.upstream()) return tier_ = ceiling;
        beat_ = budgetMs = usualBeat(now, budgetMs);
        const double limit = budgetMs * keep.typicalLimit, spike = budgetMs * keep.spikeLimit;
        if (raisedAt_ && now - raisedAt_ >= kLasted) { raisedAt_ = 0; wait_ = kFirstWait; }
        // The first groups of a session or a preset are dearer than the ones after them.
        if (now < heldUntil_) return tier_;
        // A return that does not hold is undone sooner than a step down is judged.
        if (tier_ > 2 && now - changedAt_ >= (raisedAt_ ? kFailDwell : kDownDwell) && now - startedAt_ >= kSettle) {
            const double soon = typical(tier_, now, kDownWindow), steady = typical(tier_, now, kSteadyWindow);
            const bool strong = soon > limit * kStrong, usual = strong || (soon > limit && steady > limit);
            const int64_t window = strong ? kDownWindow : kSteadyWindow;
            const bool spikes = !usual && quantile(tier_, now, window, 90) > spike && quantile(2, now, window, 90) <= spike;
            if (usual || spikes) {
                // Only a return that fails at once was a mistake; later, something else came up.
                if (raisedAt_) { wait_ = now - raisedAt_ < kBlame ? std::min(wait_ * 4, kLongestWait) : kFirstWait; raisedAt_ = 0; }
                reasonUsual_ = strong ? soon : steady; reasonHigh_ = quantile(tier_, now, window, 90);
                unsigned fit = step(backend, tier_, ceiling, -1);
                while (fit > 2 && (typical(fit, now, window) > limit || (spikes && quantile(fit, now, window, 90) > spike))) {
                    const unsigned lower = step(backend, fit, ceiling, -1);
                    if (lower == fit) break;
                    fit = lower;
                }
                change(fit, now);
                return tier_;
            }
        }
        if (tier_ < ceiling && now - changedAt_ >= wait_) {
            const unsigned up = step(backend, tier_, ceiling, 1);
            const double high = quantile(up, now, kUpWindow, 95);
            const double room = std::min(budgetMs, beatQuantile(now - kPaceWindow, 5)) * keep.typicalLimit;
            const bool fits = averaged_ ? mean(up, now, kUpWindow) <= room * kUpMargin && high <= room / keep.typicalLimit * keep.spikeLimit : high <= room * kUpMargin;
            if (high >= 0 && fits) { change(up, now); raisedAt_ = now; }
        }
        return tier_;
    }
    unsigned tier() const { return tier_; }
    double beatMs() const { return beat_; }
    // What the last step down was judged on, for the log.
    double reasonUsualMs() const { return reasonUsual_; }
    double reasonHighMs() const { return reasonHigh_; }
    // Estimated FG cost of one multiplier relative to another.
    double ratio(unsigned from, unsigned to) const { return from >= 2 && to >= 2 ? shape(to - 1) / shape(from - 1) : 1.0; }
};
}
