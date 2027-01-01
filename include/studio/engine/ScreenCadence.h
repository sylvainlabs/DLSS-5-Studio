#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace studio::engine {
// The real rate of a captured program, from the times of its pictures. The source itself only
// knows its limit (or the display refresh). Units: 100 ns.
class ScreenCadence {
public:
    void reset() { restart(); held_ = 0; }
    // missed: pictures that came in between but were not taken. A busy GPU would otherwise make a
    // 60 FPS game look like 40, which switched the 60->30 relief off just when it was needed.
    void push(int64_t pts, unsigned missed = 0) {
        if (last_ && pts <= last_) return;
        if (last_ && pts - last_ > 5000000) { restart(); last_ = pts; return; }
        if (last_) { gaps_[head_] = (pts - last_) / (int64_t(missed) + 1); head_ = (head_ + 1) % gaps_.size(); count_ = std::min(count_ + 1, unsigned(gaps_.size())); }
        last_ = pts;
        if (count_ >= kSteady) held_ = fps();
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
        int64_t sum = 0, all = 0; unsigned n = 0;
        for (unsigned i = 0; i < count_; ++i) {
            all += gaps_[i];
            if (gaps_[i] < middle * 9 / 5) { sum += gaps_[i]; ++n; }
        }
        if (!n) return 0;
        // Long gaps that keep coming are the rhythm, not hitches: a 165 Hz desktop delivers a
        // 60 FPS game after 12, 12 and 24 ms, which read as 82.
        if ((count_ - n) * 8 >= count_) return 1e7 * count_ / double(all);
        return 1e7 * n / double(sum);
    }
    // The same, and the rate known before while the first pictures after a break come in: the
    // display's own rate stood in for it, and a 30 FPS game was judged as if it ran at 165.
    double knownFps() const { return count_ < kSteady && held_ > 0 ? held_ : fps(); }
    // The unit FramePacingRepair measures unevenness in. A capture card has its signal period; a
    // window has none, and its pictures land within a third of a period of an even grid when
    // the program holds its rate.
    int64_t transport() const { const double rate = fps(); return rate > 0 ? int64_t(4e6 / rate) : 0; }
private:
    static constexpr unsigned kSteady = 24;
    void restart() { count_ = head_ = 0; last_ = 0; }
    double held_ = 0;
    std::array<int64_t, 48> gaps_{};
    unsigned count_ = 0, head_ = 0;
    int64_t last_ = 0;
};
}
