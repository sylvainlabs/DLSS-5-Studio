// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Shared between DLSS 5 Studio and the limiter inside the game: the wanted frame rate and a beat.
// Without a beat for two seconds (the program closed or crashed) the game runs free again.
#include <windows.h>
#include <cstdint>
#include <cstdio>
namespace dlss5limiter {
constexpr uint32_t kMagic = 0x354c5344;
struct Shared {
    volatile LONG magic, version, fps;   // fps 0 = no limit
    volatile LONG beat;                  // GetTickCount of the program
    volatile LONG hooked;                // bit 0 DXGI, bit 1 Direct3D 9
    volatile LONG frames;                // pictures the game has shown since
};
inline void mappingName(wchar_t (&out)[64], DWORD pid) { swprintf_s(out, L"Local\\dlss5studio-limit-%lu", pid); }
}
