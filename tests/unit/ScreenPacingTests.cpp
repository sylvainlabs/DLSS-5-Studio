// A window capture on a 165 Hz desktop: the limit and the evened-out times.
#include "studio/engine/FramePacingRepair.h"
#include "studio/engine/ScreenCadence.h"
#include "studio/engine/CaptureRelief.h"
#include "studio/source/CaptureLimit.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace studio;

static int failures = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; }
// Pictures of a program at `fps`, `wobble` ms late at random, shown at the next refresh.
static std::vector<int64_t> pictures(double fps, double wobble, int count, double hz = 165.055) {
    std::mt19937 random(7); std::uniform_real_distribution<double> late(0, wobble * 1e4);
    std::vector<int64_t> out; const double refresh = 1e7 / hz;
    for (int i = 0; i < count; ++i) { const auto t = int64_t(std::ceil((1e7 + i * 1e7 / fps + late(random)) / refresh) * refresh); if (out.empty() || t > out.back()) out.push_back(t); }
    return out;
}
static double spreadMs(const std::vector<int64_t>& t, size_t from) {
    double sum = 0, square = 0; size_t n = 0;
    for (size_t i = from + 1; i < t.size(); ++i, ++n) { const double d = double(t[i] - t[i - 1]) / 1e4; sum += d; square += d * d; }
    return std::sqrt(std::max(0.0, square / n - sum / n * sum / n));
}
static size_t kept(double fps, double limit, double wobble, int count) {
    source::CaptureLimit gate; size_t n = 0;
    for (auto t : pictures(fps, wobble, count)) n += gate.take(t, int64_t(1e7 / limit));
    return n;
}

int main() {
    check(kept(30.5, 30, 8, 900) >= 898, "a 30.5 FPS game at a 30 limit loses nothing");
    check(kept(60.3, 60, 4, 900) >= 895, "a 60.3 FPS game at a 60 limit loses nothing");
    check(kept(35, 30, 4, 900) >= 895, "a 35 FPS game at a 30 limit keeps its own rhythm");
    { const auto n = kept(45, 30, 0, 900); check(n >= 585 && n <= 640, "a 45 FPS game is still thinned to 30"); }
    { const auto n = kept(60, 30, 3, 900); check(n >= 440 && n <= 465, "a 60 FPS program is halved by a 30 limit"); }
    { const auto n = kept(165, 60, 0, 1650); check(n >= 590 && n <= 620, "a 165 FPS program is thinned to 60"); }
    for (const double fps : {30.0, 41.0, 60.0}) {
        engine::ScreenCadence cadence; engine::FramePacingRepair repair; std::vector<int64_t> in = pictures(fps, 250 / fps, 400), out; bool inside = true;
        for (auto t : in) {
            cadence.push(t);
            const auto r = repair.apply(t, t, cadence.transport(), false);
            inside = inside && std::llabs(r.pts - t) <= int64_t(0.45e7 / fps);
            out.push_back(r.pts);
        }
        std::printf("%.0f FPS: spread %.2f -> %.2f ms, measured %.2f\n", fps, spreadMs(in, 60), spreadMs(out, 60), cadence.fps());
        check(spreadMs(out, 60) < spreadMs(in, 60) * 0.35, "uneven pictures of a steady game get even times");
        check(inside, "no picture moves by more than half a frame");
        check(std::abs(cadence.fps() - fps) < fps * 0.02, "the real rate is measured");
        bool rising = true; for (size_t i = 1; i < out.size(); ++i) rising = rising && out[i] > out[i - 1];
        check(rising, "times stay in order");
    }
    for (const double fps : {60.0, 48.0, 72.0}) { // Delivered every second refresh of a 165 Hz display.
        const int64_t step = int64_t(2e7 / 165); std::vector<int64_t> in, out;
        for (int i = 1; i < 400; ++i) in.push_back((int64_t(i * 1e7 / fps) + step - 1) / step * step);
        engine::ScreenCadence cadence; engine::FramePacingRepair repair;
        for (auto t : in) { cadence.push(t); out.push_back(repair.apply(t, t, cadence.transport(), false).pts); }
        std::printf("%.0f FPS at 165 Hz: spread %.2f -> %.2f ms, measured %.2f\n", fps, spreadMs(in, 100), spreadMs(out, 100), cadence.fps());
        check(std::abs(cadence.fps() - fps) < fps * 0.06, "the rate is right on a fast display");
        check(spreadMs(out, 100) < spreadMs(in, 100) * 0.5, "and the pictures are evened out");
    }
    for (double rate : {60.0, 76.0, 100.0}) { // half of the game's pictures, on a 165 Hz display
        engine::GameHalfRate half; const int64_t period = int64_t(1e7 / rate); int kept = 0; int64_t last = 0, longest = 0, shortest = INT64_MAX;
        for (int i = 1; i <= 600; ++i) {
            const int64_t pts = int64_t(std::ceil(i * 165.0 / rate) * 1e7 / 165.0);
            if (!half.accept(pts, period)) continue;
            if (last) { longest = std::max(longest, pts - last); shortest = std::min(shortest, pts - last); }
            last = pts; ++kept;
        }
        std::printf("half of %.0f FPS: kept %d of 600, %.1f to %.1f ms\n", rate, kept, shortest / 1e4, longest / 1e4);
        check(kept >= 295 && kept <= 305, "every second picture of the game is kept");
        check(longest <= period * 2 + 65000 && shortest >= period * 2 - 65000, "and they are evenly spaced");
    }
    {   // pictures lost on the way: the next one is taken at once
        engine::GameHalfRate half; half.accept(1000000, 166667);
        check(!half.accept(1166667, 166667) && half.accept(1500000, 166667) && !half.accept(1666667, 166667), "a lost picture restarts the steps");
        check(half.accept(9000000, 166667), "and so does a break");
    }
    { // The relief for a 60 FPS game: on when pictures keep getting lost, off again only with room to spare.
        engine::CaptureRelief relief; int64_t now = 0; auto run = [&](int pictures, unsigned every, double ready) {
            for (int i = 1; i <= pictures; ++i) { now += 166667; relief.observe(every && i % every == 0 ? 1 : 0, now, ready); } };
        run(600, 0, 6); check(!relief.active(), "no relief when every picture is taken");
        run(60, 2, 18); run(200, 0, 6); check(!relief.active(), "a short load does not start it");
        run(200, 2, 18); check(relief.active(), "lost pictures start it");
        run(3000, 0, 18); check(relief.active(), "it stays while enhancing takes too long");
        run(200, 0, 6); check(!relief.active(), "it ends when there is room");
        run(200, 2, 18); check(relief.active(), "it starts again"); run(1000, 0, 6); check(relief.active(), "and waits longer the second time");
        relief.changed(now, true); check(relief.active(), "a moved slider keeps it"); run(300, 0, 18); check(relief.active(), "still too slow: it stays");
        run(300, 0, 6); check(!relief.active(), "with lighter settings it ends within seconds");
        run(200, 2, 18); check(relief.active(), "on again"); relief.changed(now, false); check(!relief.active(), "nothing to relieve without generation");
    }
    { // A GPU too busy to take every picture does not slow the game down.
        {   // the game stops for a second (a resize, a loading screen)
            engine::ScreenCadence broken; int64_t t = 10000000; bool right = true;
            for (int i = 0; i < 60; ++i, t += 333333) broken.push(t);
            t += 10000000;
            for (int i = 0; i < 60; ++i, t += i < 2 ? 60606 : 333333) { broken.push(t); right &= std::abs(broken.knownFps() - 30) < 3; }
            check(right, "the rate known before a break holds until the new one is measured");
            broken.reset(); check(broken.knownFps() == 0, "another source starts without it");
        }
        const auto in = pictures(60, 0, 300); engine::ScreenCadence cadence; unsigned missed = 0;
        for (size_t i = 0; i < in.size(); ++i) { if (i % 3 == 1) { ++missed; continue; } cadence.push(in[i], missed); missed = 0; }
        check(std::abs(cadence.fps() - 60) < 1.5, "missed pictures are counted in the real rate");
    }
    { // A hitch: the picture after it must not be pulled back onto the old grid.
        auto in = pictures(30, 6, 200); for (size_t i = 100; i < in.size(); ++i) in[i] += 1200000;
        engine::ScreenCadence cadence; engine::FramePacingRepair repair; int64_t shift = 0;
        for (size_t i = 0; i < in.size(); ++i) { cadence.push(in[i]); const auto r = repair.apply(in[i], in[i], cadence.transport(), false); shift = std::max(shift, int64_t(std::llabs(r.pts - in[i]))); }
        check(shift < 150000, "a hitch keeps every picture near its own time");
    }
    std::printf("screen-pacing failures=%d\n", failures);
    return failures != 0;
}
