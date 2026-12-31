// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace studio::engine {
// How hard live and file playback hold a 3X/4X multiplier before stepping down to 2X.
//
// Upstream behaviour (Protect): the group cost is P95(base) + P95(FG), and three groups
// over budget in a row lock the full tier out for 8, 16, then 32 s. Field log 2026-12-29
// (RTX 5090, 30 fps, 4X): one short spike to 39 ms was followed by minutes at 2X while the
// logged full-group cost was already back at 29-33 ms on a 33.3 ms budget, nothing queued.
//
// Balanced and Hold judge the typical (median) group, keep a wider P95 allowance for
// isolated spikes, need a longer run of misses, and retry the full tier sooner. A group
// whose median does not fit is still stepped down, so a real overload never queues up.
//
// Custom takes the threshold from the user: the share of the group budget the median group
// may use before the multiplier steps down. The other limits follow it between Balanced
// and Hold.
enum class FgKeepMode : int { Protect = 0, Balanced = 1, Hold = 2, Custom = 3 };
inline constexpr int fgKeepPercentMin = 60, fgKeepPercentMax = 110, fgKeepPercentDefault = 90;

struct FgKeepPolicy {
    double typicalLimit;       // median group cost / budget; 0 = upstream P95 rule
    double spikeLimit;         // P95 group cost / budget
    unsigned missesToStepDown; // consecutive over-budget groups before a cooldown
    int64_t cooldown100ns;     // first cooldown; doubles up to maxShift
    unsigned maxShift;
    double probeLimit;         // one probe group over this ratio counts as a miss
    unsigned probeMisses;

    int64_t cooldown(unsigned shift) const { return cooldown100ns << std::min(shift, maxShift); }
    bool upstream() const { return typicalLimit <= 0; }
    // Where the usual cost of one group (without its presentation) makes a 3X / 4X
    // multiplier step down: the mark on the load gauges. -1 when it cannot be known.
    double reduceAtMs(double budgetMs, double presentMs) const {
        const double at = budgetMs * (upstream() ? 1.005 : typicalLimit) - std::max(0.0, presentMs);
        return budgetMs > 0 && at > 0 ? at : -1.0;
    }
    static constexpr FgKeepPolicy forPercent(int percent) {
        const double limit = std::clamp(percent, fgKeepPercentMin, fgKeepPercentMax) / 100.0;
        // 0 at 97% and below, 1 at 100% and above (Hold). 90% is Balanced; a low
        // threshold keeps the same spike allowance, so the median decides.
        const double hold = std::clamp((limit - 0.97) / 0.03, 0.0, 1.0);
        return {limit, std::max(limit, 0.97) + 0.15 + 0.15 * hold, unsigned(8 + 12 * hold), int64_t(20000000 - 10000000 * hold),
                hold < 1.0 ? 2u : 1u, std::max(limit, 1.0) + 0.06 + 0.06 * hold, unsigned(6 + 4 * hold)};
    }
    static constexpr FgKeepPolicy forMode(FgKeepMode mode, int percent = fgKeepPercentDefault) {
        switch (mode) {
        case FgKeepMode::Custom: return forPercent(percent);
        case FgKeepMode::Balanced: return {0.90, 1.12, 8, 20000000, 2, 1.06, 6};
        case FgKeepMode::Hold: return {1.00, 1.30, 20, 10000000, 1, 1.12, 10};
        default: return {0.0, 1.005, 3, 80000000, 2, 1.01, 3};
        }
    }
};

// Global preference. The engine loop reads it for each pair, so a change needs neither a
// graph rebuild nor a preset format change.
inline std::atomic<int>& fgKeepModeStorage() { static std::atomic<int> mode{int(FgKeepMode::Balanced)}; return mode; }
inline FgKeepMode fgKeepMode() { return FgKeepMode(fgKeepModeStorage().load(std::memory_order_relaxed)); }
inline void setFgKeepMode(int mode) { fgKeepModeStorage().store(std::clamp(mode, 0, 3), std::memory_order_relaxed); }
inline std::atomic<int>& fgKeepPercentStorage() { static std::atomic<int> percent{fgKeepPercentDefault}; return percent; }
inline void setFgKeepPercent(int percent) {
    fgKeepPercentStorage().store(std::clamp(percent, fgKeepPercentMin, fgKeepPercentMax), std::memory_order_relaxed);
}
inline FgKeepPolicy fgKeepPolicy() { return FgKeepPolicy::forMode(fgKeepMode(), fgKeepPercentStorage().load(std::memory_order_relaxed)); }
}
