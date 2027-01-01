// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <map>

namespace studio::diagnostics {
// Names the program that takes the graphics card away from the captured game and from us (a
// render, an AI image generator). Field log 2026-12-31: one of them left 2 pictures a second
// and the interface only asked to lower the quality. One sample a second: share is the busiest
// engine node of each process, in percent.
class GpuHog {
    uint32_t candidate_ = 0, named_ = 0;
    unsigned seen_ = 0, missed_ = 0;
public:
    static constexpr double kShare = 40.0, kKeep = 25.0;
    static constexpr unsigned kSamples = 4;
    // 0 = none. game = 0: the captured program is unknown and could be the one named, so none is.
    uint32_t update(const std::map<uint32_t, double>& share, uint32_t own, uint32_t game) {
        uint32_t top = 0; double most = 0;
        if (game) for (const auto& [pid, value] : share)
            if (pid > 4 && pid != own && pid != game && value > most) { top = pid; most = value; }
        if (named_) {
            const auto at = share.find(named_);
            const bool still = game && named_ != game && at != share.end() && at->second >= kKeep;
            missed_ = still ? 0 : missed_ + 1;
            if (missed_ >= kSamples || !game || named_ == game) { named_ = 0; missed_ = 0; }
        }
        if (most < kShare) { candidate_ = 0; seen_ = 0; return named_; }
        if (top != candidate_) { candidate_ = top; seen_ = 0; }
        if (++seen_ >= kSamples) { if (named_ != top) missed_ = 0; named_ = top; }
        return named_;
    }
};
}
