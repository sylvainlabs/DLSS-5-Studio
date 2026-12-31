// SPDX-License-Identifier: GPL-3.0-only
#include "studio/diagnostics/StutterTest.h"
#include <cstdio>
using namespace studio::diagnostics;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("ECHEC ligne %d: %s\n", __LINE__, #x); } } while (0)
constexpr int64_t S = 10000000;
struct Sim { StutterMonitor m; int64_t t = S * 100; double next = 0;
    // frames of the game with the given gaps (ms), four pictures shown for each
    void run(double seconds, std::vector<double> gaps, int64_t showLate = 0, int lateEvery = 0) {
        const int64_t end = t + int64_t(seconds * S); size_t i = 0;
        while (t < end) { const auto g = int64_t(gaps[i % gaps.size()] * 1e4);
            t += g; m.game(t, t); // its pictures follow once it is in
            for (int k = 0; k < 4; ++k) { const int64_t at = t + g * k / 4 + (lateEvery && i % lateEvery == 0 && k == 3 ? showLate : 0); m.shown(at, at); }
            ++i; } } };
int main() {
    { Sim s; s.run(60, {33.333}); const auto r = s.m.report(s.t);           // steady 30: nothing to report
      CHECK(r.ready && !r.active && r.perMinute == 0 && r.cause == StutterCause::None && std::abs(r.gameFps - 30) < .2 && std::abs(r.targetFps - 30) < .2 && r.unevenPercent < 1); }
    { Sim s; s.run(240, {33.333}); s.m.system({97, 72, 25, 3, 20, 2700});   // RE6 of 31/12: four good minutes, then 27
      s.run(30, {33.3, 33.3, 45, 33.3, 40}); const auto r = s.m.report(s.t);
      CHECK(r.active && r.cause == StutterCause::GpuShared && r.gameFps < 28 && std::abs(r.targetFps - 30) < .3 && r.sinceSeconds > 20 && r.sinceSeconds < 40); }
    { Sim s; s.run(60, {33.333}); s.m.system({45, 20, 25, 3, 20, 2700}); s.run(30, {37}); // the card has room: the game itself
      CHECK(s.m.report(s.t).cause == StutterCause::GameRate); }
    { Sim s; s.run(40, {33.333}); std::vector<double> g(30, 33.333); g[10] = 90; s.run(30, g); const auto r = s.m.report(s.t);
      CHECK(r.cause == StutterCause::GameHitch && r.perMinute > 20); }
    { Sim s; s.run(40, {33.333}); s.run(20, {33.333}, 200000, 20); CHECK(s.m.report(s.t).cause == StutterCause::Display); } // the game is even, the picture is not
    { Sim s; s.run(40, {33.333}); s.m.rebuild(s.t); s.run(.5, {33.333}, 300000, 6); CHECK(s.m.report(s.t + S).cause == StutterCause::Rebuild); }
    { Sim s; s.run(40, {33.333}); s.t += S * 3; s.run(20, {33.333}); CHECK(s.m.report(s.t).perMinute == 0); } // a pause is no stutter
    { Sim s; s.run(700, {33.333}); CHECK(s.m.report(s.t).history.size() == StutterMonitor::kHistory); }
    // The test: each step is measured, what helps is built on, and only a recommendation remains.
    using A = StutterTest::Act; using St = StutterStep;
    const std::vector<St> all{St::GpuPriority, St::GpuEqual, St::FasterFrames, St::FewerFrames};
    const auto play = [&](std::vector<St> cures, bool rough = true, int pauseAt = -1) { Sim s; StutterTest f; std::vector<St> on; std::vector<A> acts; int took = 0; s.run(60, {33.333}); s.m.system({97, 72, 25, 3, 20, 2700});
        if (rough) s.run(20, {33.3, 33.3, 45, 33.3, 40}); f.begin(all); CHECK(f.running() && f.recommended().empty() && f.secondsLeft() == 100);
        for (; took < 300 && f.running(); ++took) {
            const auto active = [&](St x) { return std::count(on.begin(), on.end(), x) > 0; };
            bool cured = !rough; for (auto x : cures) cured = cured || active(x);
            s.run(1, cured ? std::vector<double>{33.333} : std::vector<double>{33.3, 33.3, 45, 33.3, 40});
            const double left = f.secondsLeft(); const bool moving = !(pauseAt >= 0 && took >= pauseAt && took < pauseAt + 30);
            const auto d = f.update(s.m.report(s.t), moving, 1); if (!moving) CHECK(f.secondsLeft() == left && d.act == A::Nothing);
            CHECK(f.secondsLeft() <= left + 1e-9);
            if (d.act == A::Apply) on.push_back(d.step); else if (d.act == A::Undo) on.pop_back(); else if (d.act == A::Finish) on.clear();
            if (d.act != A::Nothing) acts.push_back(d.act); }
        CHECK(on.empty() && f.phase() == StutterTest::Phase::Done && f.progress() == 1 && acts.back() == A::Finish); // everything was put back
        return std::pair(f, took); };
    { const auto [f, t] = play({St::GpuPriority}); CHECK(f.recommended() == std::vector{St::GpuPriority} && f.tried().size() == 1 && t < 50 && f.before().perMinute > 60 && f.after().perMinute < 5); }
    { const auto [f, t] = play({St::FasterFrames}); CHECK(f.recommended() == std::vector{St::FasterFrames} && f.tried().size() == 3 && !f.tried()[0].helped); }
    { const auto [f, t] = play({}); CHECK(f.recommended().empty() && f.tried().size() == 4 && !f.wasSmooth() && t <= 110); }
    { const auto [f, t] = play({}, false); CHECK(f.recommended().empty() && f.tried().empty() && f.wasSmooth() && t < 25); } // a smooth game is left alone at once
    { const auto [f, t] = play({St::GpuPriority}, true, 8); CHECK(f.recommended().size() == 1 && t > 60); }                // a menu stops the clock
    std::printf(bad ? "%d echecs\n" : "ok\n", bad); return bad != 0;
}
