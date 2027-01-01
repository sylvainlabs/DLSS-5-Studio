#pragma once
#include <algorithm>
#include <cstdint>

namespace studio::engine {
// A 60 FPS game whose pictures the graphics card cannot all enhance in time was shown at 35 with
// a stutter on every other frame. Half of its pictures, evenly spaced and doubled by frame
// generation, take half the work and stay smooth. This decides when. Units: 100 ns.
class CaptureRelief {
public:
    void reset() { *this = {}; }
    // Other settings: while it is on it stays, or every slider moved would stutter for seconds
    // again, but it soon tries without. Without frame generation there is nothing to relieve.
    void changed(int64_t now, bool generating) {
        const bool stay = active_ && generating;
        reset();
        if (stay) { active_ = true; since_ = now; wait_ = 30000000; }
    }
    bool active() const { return active_; }
    // One picture taken, with the number lost before it. readyMs: how long enhancing takes (p95).
    bool observe(unsigned missed, int64_t now, double readyMs) {
        seen_ += missed + 1; missed_ += missed;
        if (seen_ < kWindow) return active_;
        const bool losing = missed_ * 100 >= seen_ * kLostPercent, badly = missed_ * 100 >= seen_ * kBadPercent;
        seen_ = missed_ = 0;
        if (!warm_) { warm_ = true; return active_; } // starting up always loses a few
        if (!active_) {
            bad_ = losing ? bad_ + (badly ? 2 : 1) : 0;
            if (bad_ >= 3) { active_ = true; bad_ = 0; since_ = now; }
        } else if (now - since_ >= wait_ && readyMs > 0 && readyMs < kRoomMs) {
            active_ = false; wait_ = std::clamp(wait_ * 2, int64_t(150000000), int64_t(6000000000)); // each new try waits longer
        }
        return active_;
    }
private:
    static constexpr unsigned kWindow = 60, kLostPercent = 15, kBadPercent = 35;
    static constexpr double kRoomMs = 10.0; // of the 16.7 ms a 60 FPS game leaves
    unsigned seen_ = 0, missed_ = 0, bad_ = 0;
    bool warm_ = false, active_ = false;
    int64_t since_ = 0, wait_ = 150000000;
};

// Every second picture of a window captured at the display's own rate. There is no 60 Hz grid
// to sample then: the steps are the game's, as measured. Pictures come on display refreshes, up
// to half a step early or late, and some were already lost: the grid absorbs the first and
// restarts on the second. Units: 100 ns.
class GameHalfRate {
public:
    void reset() { next_ = last_ = 0; }
    bool accept(int64_t pts, int64_t period) {
        if (period <= 0) { reset(); return true; }
        if (last_ && pts > last_ && pts - last_ < period * 8 && pts + period / 2 < next_) return false;
        const bool onGrid = last_ && pts > last_ && pts <= next_ + period / 2;
        next_ = (onGrid ? next_ : pts) + period * 2;
        last_ = pts;
        return true;
    }
private:
    int64_t next_ = 0, last_ = 0;
};
}
