#pragma once
// Does a window draw HDR itself? On an HDR display Windows hands every window over in scRGB.
// An ordinary one never goes above the SDR white of the display nor outside the sRGB colours;
// a picture that does is HDR. A dark HDR scene can stay within both: that is "unknown", not SDR.
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace studio::source {
enum class ScreenRange { Unknown, Sdr, Hdr };
// rgba: samples in scRGB (1.0 = 80 nits); sdrWhite: the display's SDR white in the same unit.
inline bool showsHdr(const float* rgba, std::size_t pixels, double sdrWhite) {
    const float top = float(std::max(1.0, sdrWhite) * 1.04 + 0.02);
    std::size_t beyond = 0;
    for (std::size_t i = 0; i < pixels; ++i) {
        const float* p = rgba + i * 4;
        const float high = std::max({p[0], p[1], p[2]}), low = std::min({p[0], p[1], p[2]});
        if ((high > top && high < 200.f) || (low < -0.01f && low > -200.f)) ++beyond;
    }
    return beyond >= std::max<std::size_t>(24, pixels / 5000);
}
// A window: up to about half a second, off the GUI thread. A monitor: its Windows HDR state.
// Sdr is certain (the display is not in HDR), Unknown is a window without any sign of HDR.
ScreenRange detectScreenRange(bool monitor, std::uint64_t target);
}
