#pragma once

#include <algorithm>
#include <cmath>

namespace studio::ui {

// 日夜自动预设: from the brightness of the game picture (0-100 %, before any effect) to the
// share of the night preset. Smooth: the share follows the brightness with a time
// constant, so scenes in between get a look in between. One step: the other side has to
// last for `delay` seconds; a flash or a dark corridor does not switch.
struct DayNightPolicy {
    double threshold = 22; // % brightness halfway between night and day
    double delay = 4;      // seconds
    bool smooth = true;

    // 0 = full day at 1.5 x the threshold and above, 1 = full night at 0.6 x and below.
    double target(double brightness) const {
        const double night = threshold * 0.6, day = threshold * 1.5;
        const double t = std::clamp((brightness - night) / std::max(0.01, day - night), 0.0, 1.0);
        return 1 - t * t * (3 - 2 * t);
    }
    // brightness < 0: no measurement (loading screen, lost window): everything holds.
    double update(double brightness, double seconds) {
        if (brightness < 0 || !(seconds > 0)) return weight_;
        const double wanted = target(brightness);
        if (!started_) { started_ = true; pending_ = 0; return weight_ = smooth ? wanted : wanted >= 0.5 ? 1 : 0; }
        if (smooth) {
            weight_ += (wanted - weight_) * (1 - std::exp(-std::min(seconds, 1.0) * 2 / std::max(0.25, delay)));
            if (std::abs(wanted - weight_) < 0.01) weight_ = wanted;
        } else {
            const bool night = weight_ >= 0.5;
            const bool other = night ? wanted < 0.3 : wanted > 0.7;
            pending_ = other ? pending_ + seconds : 0;
            if (pending_ >= delay) { weight_ = night ? 0 : 1; pending_ = 0; }
        }
        return weight_;
    }
    void restart() { started_ = false; pending_ = 0; }
    double weight() const { return weight_; }
    // One step: seconds left before the other preset comes in, 0 when nothing is pending.
    double remaining() const { return !smooth && pending_ > 0 ? std::max(0.0, delay - pending_) : 0; }
    // Smooth: the look is still on its way to what the picture asks for.
    bool moving(double brightness) const { return smooth && started_ && brightness >= 0 && std::abs(target(brightness) - weight_) > 0.05; }

private:
    double weight_ = 0, pending_ = 0;
    bool started_ = false;
};
}
