// SPDX-License-Identifier: GPL-3.0-only
#include "studio/diagnostics/StutterFix.h"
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
    // The correction: a step that helps stays, one that does not goes back and the next one comes.
    const auto play = [](StutterStep cure) { Sim s; StutterFix f; StutterFixContext c{true, false, true, true}; s.run(60, {33.333}); s.m.system({97, 72, 25, 3, 20, 2700});
        bool cured = false; std::vector<std::pair<StutterFix::Act, StutterStep>> log;
        for (int i = 0; i < 200; ++i) { s.run(1, cured ? std::vector<double>{33.333} : std::vector<double>{33.3, 33.3, 45, 33.3, 40}); const auto d = f.update(s.m.report(s.t), c, 1);
            if (d.act == StutterFix::Act::Nothing) continue; log.push_back({d.act, d.step});
            if (d.act == StutterFix::Act::Apply && d.step == cure) cured = true;
            if (d.act == StutterFix::Act::Keep && d.step == StutterStep::GpuPriority) c.canPriority = false;
            if (d.act == StutterFix::Act::Keep && d.step == StutterStep::FasterFrames) c.canFaster = false; }
        return std::pair(log, f.exhausted()); };
    using A = StutterFix::Act; using St = StutterStep;
    { const auto [log, out] = play(St::GpuPriority); CHECK(log.size() == 2 && log[0] == std::pair(A::Apply, St::GpuPriority) && log[1] == std::pair(A::Keep, St::GpuPriority) && !out); }
    { const auto [log, out] = play(St::FasterFrames); CHECK(log.size() == 4 && log[1] == std::pair(A::Revert, St::GpuPriority) && log[3] == std::pair(A::Keep, St::FasterFrames)); }
    { const auto [log, out] = play(St::None); CHECK(log.size() == 6 && log[5] == std::pair(A::Revert, St::FewerFrames) && out); } // nothing helps: everything is back as it was
    std::printf(bad ? "%d echecs\n" : "ok\n", bad); return bad != 0;
}
