// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// 光线自适应, automatic: how much of what NR brightens in the shadows is taken back, 0 = nothing,
// 1 = all of it in the darkest parts. It works on top of the user's settings and never changes them.
// The interface writes it from the brightness of the scene, the graph reads it every frame.
#include <algorithm>
#include <atomic>
#include <cstdlib>
namespace studio::pipeline {
inline std::atomic<float>& darkGuard() {
    static std::atomic<float> value{[] { // tests render a file with it
        char text[16]{}; size_t size = 0;
        return getenv_s(&size, text, "STUDIO_TEST_DARK_GUARD") == 0 && size ? std::clamp(float(std::atof(text)), 0.f, 1.f) : 0.f; }()};
    return value;
}
}
