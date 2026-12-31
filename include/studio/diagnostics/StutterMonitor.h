// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Live stutter analysis: every picture the game hands over, every picture shown and every
// interruption of our own work go in; what comes out is when the motion broke and whose doing it
// was. It runs for the whole session, so a stutter met in game mode can be read afterwards.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace studio::diagnostics {
enum class StutterCause : unsigned { None, GameRate, GameHitch, GpuShared, GpuOurs, Rebuild, Engine, Display, Count };

struct StutterSystem {               // once a second, -1 = unknown
    double gpu = -1, gpuSelf = -1, gpuGame = -1, gpuOther = -1, cpu = -1, clockMhz = -1;
    bool powerLimited = false, thermalLimited = false;
    std::string otherName;
};
struct StutterSecond {
    int64_t at = 0;                  // end of the second, 100 ns host clock
    double gameFps = 0, shownFps = 0, worstMs = 0;
    unsigned hitches = 0;
    StutterCause cause = StutterCause::None;
};
struct StutterReport {
    bool ready = false;
    double gameFps = 0, targetFps = 0, shownFps = 0;
    double perMinute = 0;            // over the last minute
    double unevenPercent = 0;        // how far game pictures are from an even beat
    StutterCause cause = StutterCause::None; // of most hitches in the last 30 s
    bool active = false;             // the motion is broken now
    double sinceSeconds = 0;         // for how long it has been
    std::array<unsigned, size_t(StutterCause::Count)> counts{}; // last minute
    StutterSystem system;
    double workMs = 0, budgetMs = 0;
    std::vector<StutterSecond> history; // oldest first
};

// All times are 100 ns on the host's monotonic clock. Thread safe.
class StutterMonitor {
public:
    static constexpr int64_t kSecond = 10000000;
    static constexpr size_t kHistory = 600;          // ten minutes
    std::atomic<uint32_t> gameProcess{0};            // the captured program, 0 = unknown (a console, a whole screen)
    void reset(int64_t now) { std::lock_guard lock(m_); clear(now); }

    // A picture of the game, with the time the desktop showed it.
    void game(int64_t shown, int64_t now) {
        std::lock_guard lock(m_); start(now);
        if (gameLast_ > 0 && shown <= gameLast_) return;
        const int64_t gap = gameLast_ > 0 ? shown - gameLast_ : 0;
        gameLast_ = shown;
        if (gap <= 0) return;
        if (gap > kPause) { usualGame_ = 0; gameSeen_ = 0; gaps_.clear(); return; } // a menu or a still picture
        ++gameFrames_; gameSpan_ += gap;
        const double ms = double(gap) / 1e4;
        settle(now);
        if (gameSeen_ >= kWarm && ms > usualGame_ * 1.6 && ms - usualGame_ > 6) {
            lastGameHitch_ = now; pending_.clear(); hitch(StutterCause::GameHitch, now, ms); // the gaps on screen are this one
        } else if (gameSeen_ >= kWarm && ms - usualGame_ > std::max(2.0, usualGame_ * .12)) {
            lastGameLate_ = now; // a little late: what it did to the screen is the game's
            for (const auto& p : pending_) hitch(StutterCause::GameRate, now, p.ms);
            pending_.clear();
        }
        learn(usualGame_, gameSeen_, ms);
        gaps_.push_back(ms); if (gaps_.size() > 90) gaps_.pop_front();
        roll(now);
    }
    // A picture went to the screen.
    void shown(int64_t at, int64_t now) {
        std::lock_guard lock(m_); start(now);
        const int64_t gap = shownLast_ > 0 ? at - shownLast_ : 0;
        shownLast_ = at;
        if (gap > 0 && gap <= kPause) {
            ++shownFrames_;
            const double ms = double(gap) / 1e4;
            if (gameSeen_ >= kWarm && shownSeen_ >= kWarm && ms > usualShown_ * 1.75 && ms - usualShown_ > 5) {
                if (lastGameHitch_ && now - lastGameHitch_ <= kSecond / 5) {}
                else if (lastGameLate_ && now - lastGameLate_ <= kSecond / 5) hitch(StutterCause::GameRate, now, ms);
                else pending_.push_back({now, blame(now), ms}); // the game's next picture may still explain it
            }
            learn(usualShown_, shownSeen_, ms);
        }
        roll(now);
    }
    void work(double readyMs, double intervalMs) { std::lock_guard lock(m_); workMs_ += (readyMs - workMs_) * .1; budgetMs_ = intervalMs; }
    void rebuild(int64_t now) { std::lock_guard lock(m_); lastRebuild_ = now; }
    void stall(int64_t now) { std::lock_guard lock(m_); lastStall_ = now; }
    void system(const StutterSystem& s) { std::lock_guard lock(m_); system_ = s; }

    StutterReport report(int64_t now) {
        std::lock_guard lock(m_);
        StutterReport r; if (!started_) return r;
        roll(now);
        r.system = system_; r.workMs = workMs_; r.budgetMs = budgetMs_; r.targetFps = target();
        r.history.assign(seconds_.begin(), seconds_.end());
        unsigned total = 0, n = 0; std::array<unsigned, size_t(StutterCause::Count)> recent{};
        double game = 0, shown = 0; unsigned g = 0;
        for (auto i = seconds_.rbegin(); i != seconds_.rend() && n < 60; ++i, ++n) {
            r.counts[size_t(i->cause)] += i->hitches; total += i->hitches;
            if (n < 30 && i->cause != StutterCause::None) recent[size_t(i->cause)] += std::max(1u, i->hitches);
            if (n < 5) { if (i->gameFps > 0) { game += i->gameFps; ++g; } shown += i->shownFps; }
        }
        r.gameFps = g ? game / g : 0; r.shownFps = n ? shown / std::min(n, 5u) : 0;
        r.perMinute = n ? total * 60.0 / n : 0;
        r.unevenPercent = uneven(); r.ready = n >= 5 && gameSeen_ > 0;
        const auto top = std::max_element(recent.begin() + 1, recent.end());
        if (*top) r.cause = StutterCause(top - recent.begin());
        // Broken now: at least four of the last ten seconds were.
        unsigned bad = 0, seen = 0;
        for (auto i = seconds_.rbegin(); i != seconds_.rend() && seen < 10; ++i, ++seen) bad += i->cause != StutterCause::None;
        r.active = bad >= 4;
        if (r.active) { unsigned calm = 0, length = 0, k = 0; for (auto i = seconds_.rbegin(); i != seconds_.rend(); ++i) { ++k; if (i->cause == StutterCause::None) { if (++calm >= 5) break; } else { calm = 0; length = k; } } r.sinceSeconds = length; }
        return r;
    }
private:
    static constexpr int64_t kPause = 5000000;
    static constexpr unsigned kWarm = 16;
    void start(int64_t now) { if (!started_) clear(now); }
    void clear(int64_t now) {
        started_ = true; secondStart_ = now; seconds_.clear(); gaps_.clear();
        gameLast_ = shownLast_ = lastGameHitch_ = lastGameLate_ = lastRebuild_ = lastStall_ = 0; pending_.clear(); usualGame_ = usualShown_ = workMs_ = budgetMs_ = best_ = 0;
        gameSeen_ = shownSeen_ = gameFrames_ = shownFrames_ = 0; gameSpan_ = 0; now_ = {}; votes_ = {};
    }
    void settle(int64_t now) {
        while (!pending_.empty() && now - pending_.front().at > kSecond / 8) { hitch(pending_.front().cause, now, pending_.front().ms); pending_.pop_front(); }
    }
    static void learn(double& usual, unsigned& seen, double ms) {
        const double kept = seen >= kWarm ? std::min(ms, usual * 2) : ms; // one long picture is not the new normal
        ++seen; usual += (kept - usual) / double(std::min(seen, 48u));
    }
    void hitch(StutterCause cause, int64_t, double ms) {
        if ((cause == StutterCause::GameHitch || cause == StutterCause::GameRate) && starved()) cause = StutterCause::GpuShared;
        ++now_.hitches; ++votes_[size_t(cause)]; now_.worstMs = std::max(now_.worstMs, ms);
    }
    // The graphics card is full and a good part of it is ours: the game waits for its turn.
    bool starved() const { return (system_.gpu >= 88 && system_.gpuSelf >= 35) || (budgetMs_ > 0 && workMs_ > budgetMs_ * .62 && (system_.gpu < 0 || system_.gpu >= 70)); }
    StutterCause blame(int64_t now) const {
        if (lastRebuild_ && now - lastRebuild_ < kSecond) return StutterCause::Rebuild;
        if (lastStall_ && now - lastStall_ < kSecond / 2) return StutterCause::Engine;
        if (budgetMs_ > 0 && workMs_ > budgetMs_ * .92) return StutterCause::GpuOurs;
        return StutterCause::Display;
    }
    double uneven() const {
        if (gaps_.size() < 20) return 0;
        double mean = 0, off = 0; for (double g : gaps_) mean += g; mean /= double(gaps_.size());
        for (double g : gaps_) off += std::abs(g - mean);
        return mean > 0 ? 100 * off / double(gaps_.size()) / mean : 0;
    }
    // The rate the game holds when nothing disturbs it: usually its limit.
    double target() const { return best_; }
    void roll(int64_t now) {
        settle(now);
        while (now - secondStart_ >= kSecond) {
            secondStart_ += kSecond; now_.at = secondStart_;
            now_.gameFps = gameSpan_ > 0 ? gameFrames_ * 1e7 / double(gameSpan_) : 0;
            now_.shownFps = shownFrames_;
            unsigned most = 0; for (size_t i = 1; i < votes_.size(); ++i) if (votes_[i] > most) { most = votes_[i]; now_.cause = StutterCause(i); }
            seconds_.push_back(now_); if (seconds_.size() > kHistory) seconds_.pop_front();
            // Its best steady five seconds.
            if (seconds_.size() >= 5) {
                double sum = 0, low = 1e9, high = 0; for (size_t i = seconds_.size() - 5; i < seconds_.size(); ++i) { const double f = seconds_[i].gameFps; sum += f; low = std::min(low, f); high = std::max(high, f); }
                const double mean = sum / 5; if (low > 0 && high - low < mean * .06) best_ = std::max(best_, mean);
                // Below its rate for five seconds: broken even without one long picture.
                if (best_ > 0 && low > 0 && mean < best_ * .95 && mean > best_ * .3 && seconds_.back().cause == StutterCause::None)
                    seconds_.back().cause = starved() ? StutterCause::GpuShared : StutterCause::GameRate;
            }
            now_ = {}; votes_ = {}; gameFrames_ = shownFrames_ = 0; gameSpan_ = 0;
            if (now - secondStart_ > int64_t(kHistory) * kSecond) secondStart_ = now;
        }
    }
    struct Pending { int64_t at; StutterCause cause; double ms; };
    std::deque<Pending> pending_;
    std::mutex m_;
    bool started_ = false;
    int64_t secondStart_ = 0, gameLast_ = 0, shownLast_ = 0, gameSpan_ = 0, lastGameHitch_ = 0, lastGameLate_ = 0, lastRebuild_ = 0, lastStall_ = 0;
    double usualGame_ = 0, usualShown_ = 0, workMs_ = 0, budgetMs_ = 0, best_ = 0;
    unsigned gameSeen_ = 0, shownSeen_ = 0, gameFrames_ = 0, shownFrames_ = 0;
    StutterSecond now_; std::array<unsigned, size_t(StutterCause::Count)> votes_{};
    std::deque<StutterSecond> seconds_; std::deque<double> gaps_; StutterSystem system_;
};
inline StutterMonitor& stutterMonitor() { static StutterMonitor monitor; return monitor; }
}
