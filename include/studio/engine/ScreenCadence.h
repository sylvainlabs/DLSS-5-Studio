#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace studio::engine {
// The real rate of a captured program, from the times of its pictures. The source itself only
// knows its limit (or the display refresh). Units: 100 ns.
class ScreenCadence {
public:
    void reset() { count_ = head_ = 0; last_ = 0; }
    void push(int64_t pts) {
        if (last_ && pts <= last_) return;
        if (last_ && pts - last_ > 5000000) { reset(); last_ = pts; return; }
        if (last_) { gaps_[head_] = pts - last_; head_ = (head_ + 1) % gaps_.size(); count_ = std::min(count_ + 1, unsigned(gaps_.size())); }
        last_ = pts;
    }
    int64_t period() const { // median: a single hitch does not count
        if (count_ < 6) return 0;
        auto sorted = gaps_;
        std::nth_element(sorted.begin(), sorted.begin() + count_ / 2, sorted.begin() + count_);
        return sorted[count_ / 2];
    }
    double fps() const { // mean without hitches: the median is quantized to display refreshes
        const auto middle = period();
        if (middle <= 0) return 0;
        int64_t sum = 0; unsigned n = 0;
        for (unsigned i = 0; i < count_; ++i) if (gaps_[i] < middle * 9 / 5) { sum += gaps_[i]; ++n; }
        return n ? 1e7 * n / double(sum) : 0;
    }
    // The unit FramePacingRepair measures unevenness in. A capture card has its signal period; a
    // window has none, and its pictures land within a third of a period of an even grid when
    // the program holds its rate.
    int64_t transport() const { return period() * 2 / 5; }
private:
    std::array<int64_t, 48> gaps_{};
    unsigned count_ = 0, head_ = 0;
    int64_t last_ = 0;
};
}
