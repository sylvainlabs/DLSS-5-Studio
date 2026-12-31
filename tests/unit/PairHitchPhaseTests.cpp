// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DosukaSOL and the PushFPS contributors. Part of PushFPS, a modified version of Veyra.
// The hitch cases of PushFPS tests/unit/PushPairPhaseTests.cpp (commit 2d3aa569).
#include "studio/engine/LivePairLatency.h"
#include <cstdio>
#include <cstdlib>

using studio::engine::LivePairLatency;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    const int64_t ms = 10000, second = 10000000;
    const int64_t interval = 333333, legacy = interval + 40000, allowance = interval / 2;
    // A pair whose real frames stand further apart than the content interval (a game that held a picture
    // one refresh longer) needs more phase for itself alone: spacingExcess is that part.
    {
        const int64_t a = 0, b = 500000;                       // 50 ms apart, the interval is 33.3 ms
        const int64_t mid = (a + b) / 2;                       // the generated frame at 2X: 25 ms before B
        CHECK(LivePairLatency::spacingExcess(a, b, mid, interval) == 250000 - 250000 * interval / 500000);
        CHECK(std::abs(LivePairLatency::spacingExcess(a, b, mid, interval) - 83333) <= 1);   // 8.3 ms
        CHECK(LivePairLatency::spacingExcess(a, a + interval, a + interval / 2, interval) == 0);   // normal pair
        CHECK(LivePairLatency::spacingExcess(a, a + interval + interval / 10, a + interval / 2, interval) == 0);
        CHECK(LivePairLatency::spacingExcess(a, b, b, interval) == 0);
        CHECK(LivePairLatency::spacingExcess(a, b, a, interval) == 0);
        CHECK(LivePairLatency::spacingExcess(a, b, mid, 0) == 0);
        CHECK(LivePairLatency::spacingExcess(a, a + 5 * interval / 2, a + interval, interval) == 0);   // a stall, not a hitch
        CHECK(LivePairLatency::spacingExcess(a, a + 2 * interval, a + interval, interval) > 0);        // a whole frame missed
        // 3X: the frame nearer A needs the larger share.
        const int64_t g1 = a + (b - a) / 3, g2 = a + 2 * (b - a) / 3;
        CHECK(LivePairLatency::spacingExcess(a, b, g1, interval) > LivePairLatency::spacingExcess(a, b, g2, interval));
        // Minus that part, the hitch pair reads what a normal pair reads.
        const int64_t ready = 9 * ms;   // the pair's own processing
        const int64_t normalNeed = ready + interval / 2;
        const int64_t hitchNeed = ready + (b - mid) - LivePairLatency::spacingExcess(a, b, mid, interval);
        CHECK(std::abs(hitchNeed - normalNeed) <= 1);
    }
    // A capture pair's own interval is its spacing: the steady interval keeps 33 ms through a hitch pair
    // (50) and the short pair after an early one (17), and takes a new rate only after it holds.
    {
        studio::engine::LiveSteadyInterval s;
        CHECK(s.observe(0) == 0);
        CHECK(s.observe(interval) == interval);
        for (int i = 0; i < 20; ++i) CHECK(s.observe(interval + (i % 3) * 200) == interval);   // jitter
        CHECK(s.observe(500000) == interval);   // hitch pair
        CHECK(s.observe(166667) == interval);   // short pair
        CHECK(s.observe(interval) == interval);
        CHECK(s.observe(500000) == interval);
        CHECK(s.observe(500000) == interval);   // two in a row are still not a new rate
        int64_t last = 0;
        for (unsigned i = 0; i < studio::engine::LiveSteadyInterval::kAdopt; ++i) last = s.observe(166667);
        CHECK(last == 166667);                  // the game went to 60 fps
        s.reset();
        CHECK(s.steady() == 0);
    }
    // The case it is for: 30 readings a second, two of them hitch pairs. Read whole, they lift the phase for
    // the rest of that second; read without their own spacing, the phase stays where it was.
    {
        const int64_t normal = 20 * ms, hitchExtra = 83333;
        auto run = [&](bool leaveOut) {
            LivePairLatency q;
            int64_t t = second, raisedPairs = 0;
            for (int i = 0; i < 300; ++i) {
                t += interval;
                const bool hitch = i == 150 || i == 160;
                q.observe(t, normal + (hitch && !leaveOut ? hitchExtra : 0));
                const auto chosen = q.select(t, legacy, interval, 2, allowance);
                if (i > 150 && chosen > normal + LivePairLatency::kMargin100ns + 10000) ++raisedPairs;
            }
            return raisedPairs;
        };
        CHECK(run(false) >= 20);   // the old reading: about a second of pairs held higher
        CHECK(run(true) == 0);
    }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("pair phase tests passed\n");
    return 0;
}
