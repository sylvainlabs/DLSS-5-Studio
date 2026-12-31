#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace studio::source {
// Which captured pictures pass a frame-rate limit. Units: 100 ns.
//
// A game held at 30 FPS by its own limiter really runs at 30.3 or 30.5. A strict 30 limit
// then throws one picture away every two or three seconds, and each one is a visible hitch
// (twice the frame time). So a program that already runs at about the limit passes whole;
// the limit only thins out one that runs clearly faster. "About" is up to a fifth more:
// a 35 FPS game thinned to 30 loses one picture in seven, a hitch five times a second.
class CaptureLimit {
public:
    void reset() { *this = {}; }
    // pts: compositor time of a new picture, interval: 1 / limit.
    bool take(int64_t pts, int64_t interval) {
        if (count_ && pts <= at(count_ - 1)) return false;
        if (count_ && pts - at(count_ - 1) > 5000000) count_ = head_ = 0; // a pause is not a rate
        times_[head_] = pts; head_ = (head_ + 1) % times_.size(); count_ = std::min(count_ + 1, unsigned(times_.size()));
        const bool own = count_ >= 12 && pts - at(0) >= int64_t(count_ - 1) * interval * 5 / 6;
        // Accumulated deadlines: a compositor time may come a quarter interval early.
        if (!own && pts < next_ - interval / 4) return false;
        next_ = std::max(next_ + interval, pts + interval / 2);
        if (own) next_ = std::min(next_, pts + interval);
        return true;
    }
private:
    int64_t at(unsigned i) const { return times_[(head_ + times_.size() - count_ + i) % times_.size()]; }
    std::array<int64_t, 32> times_{};
    unsigned count_ = 0, head_ = 0;
    int64_t next_ = 0;
};
}
