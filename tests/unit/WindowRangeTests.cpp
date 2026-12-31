// What counts as a window drawing HDR (studio/source/WindowRange.h).
#include "studio/source/WindowRange.h"
#include <cstdio>
#include <vector>
using studio::source::showsHdr;
int failures = 0;
void check(bool ok, const char* what) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
std::vector<float> picture(float value, size_t pixels = 100000) {
    std::vector<float> p(pixels * 4, value);
    for (size_t i = 3; i < p.size(); i += 4) p[i] = 1.f;
    return p;
}
int main() {
    const double white = 3.0; // the slider at 240 nits
    check(!showsHdr(picture(0.f).data(), 100000, white), "black is no sign of HDR");
    check(!showsHdr(picture(3.f).data(), 100000, white), "an SDR window at full white stays SDR");
    auto p = picture(1.f);
    for (int i = 0; i < 10; ++i) p[size_t(i) * 4] = 9.f;
    check(!showsHdr(p.data(), 100000, white), "a few stray pixels are not enough");
    for (int i = 0; i < 60; ++i) p[size_t(i) * 4] = 9.f;
    check(showsHdr(p.data(), 100000, white), "highlights above SDR white are HDR");
    p = picture(0.2f);
    for (int i = 0; i < 60; ++i) p[size_t(i) * 4 + 2] = -0.05f;
    check(showsHdr(p.data(), 100000, white), "colours outside sRGB are HDR");
    check(!showsHdr(picture(1.f).data(), 100000, 0.0), "an unknown SDR white is at least 80 nits");
    check(!showsHdr(nullptr, 0, white), "no picture, no HDR");
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
