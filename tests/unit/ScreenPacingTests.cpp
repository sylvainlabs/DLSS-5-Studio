// A window capture on a 165 Hz desktop: the limit and the evened-out times.
#include "studio/engine/FramePacingRepair.h"
#include "studio/engine/ScreenCadence.h"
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
    { // A hitch: the picture after it must not be pulled back onto the old grid.
        auto in = pictures(30, 6, 200); for (size_t i = 100; i < in.size(); ++i) in[i] += 1200000;
        engine::ScreenCadence cadence; engine::FramePacingRepair repair; int64_t shift = 0;
        for (size_t i = 0; i < in.size(); ++i) { cadence.push(in[i]); const auto r = repair.apply(in[i], in[i], cadence.transport(), false); shift = std::max(shift, int64_t(std::llabs(r.pts - in[i]))); }
        check(shift < 150000, "a hitch keeps every picture near its own time");
    }
    std::printf("screen-pacing failures=%d\n", failures);
    return failures != 0;
}
