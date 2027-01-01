// SPDX-License-Identifier: GPL-3.0-only
#include "studio/ui/GameLimiter.h"
#include <windows.h>
#include "studio/gfx/PresentationHooks.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
using namespace studio::ui::limiter;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("ECHEC ligne %d: %s\n", __LINE__, #x); } } while (0)
int wmain(int argc, wchar_t** argv) {
    const auto o = parse(L"set 30 BH6.exe"); CHECK(o && o->fps == 30 && o->program == L"BH6.exe" && format(*o) == L"set 30 BH6.exe");
    CHECK(parse(L"set 0 My Game.exe") && parse(L"set 0 My Game.exe")->program == L"My Game.exe");
    // The elevated side trusts nothing: no path, no other file, no odd number.
    for (const wchar_t* line : {L"", L"set", L"set 30", L"set  BH6.exe", L"set 5 BH6.exe", L"set 999 BH6.exe", L"set 99999 BH6.exe", L"set -1 BH6.exe", L"set 3a BH6.exe", L"set 30 ..\\BH6.exe",
                                L"set 30 C:\\x.exe", L"set 30 a/b.exe", L"set 30 Global", L"set 30 x.cfg", L"set 30 .exe", L"set 30 a\nb.exe", L"del 30 BH6.exe"}) CHECK(!parse(line));
    CHECK(validPipe(L"\\\\.\\pipe\\dlss5studio-limiter-00ffaa")); CHECK(!validPipe(L"\\\\.\\pipe\\dlss5studio-limiter-")); CHECK(!validPipe(L"\\\\.\\pipe\\other")); CHECK(!validPipe(L"\\\\.\\pipe\\dlss5studio-limiter-..\\x")); CHECK(!validPipe(L"C:\\dlss5studio"));
    CHECK(helperMain(L"\\\\.\\pipe\\other") == 2); CHECK(helperMain(L"\\\\.\\pipe\\dlss5studio-limiter-0123") == 3);
    CHECK(Client{}.set({L"BH6.exe", 0}) == Result::Done); // nothing was limited: no prompt
    CHECK(Client{}.set({L"bad", 30}) == Result::Failed);
    CHECK(protectedName(L"EasyAntiCheat_EOS.dll") && protectedName(L"BEClient_x64.dll") && protectedName(L"VALORANT-Win64-Shipping.exe") && protectedName(L"start_protected_game.exe"));
    CHECK(!protectedName(L"BH6.exe") && !protectedName(L"d3d9.dll") && !protectedName(L"steam_api.dll"));
    CHECK(Own{}.set(0, 30) == Result::Failed); CHECK(Own{}.set(4, 30) == Result::Elevated);
    { // RivaTuner's Global limit never holds this program back; a value the user set stays.
        using namespace studio::gfx;
        for (const bool osdOff : {false, true}) {
            const wchar_t* v = rivaTunerOverride(L"", osdOff); CHECK(v && wcsstr(v, L"FramerateLimit,0") && wcsstr(v, L"FrametimeLimit,0"));
            CHECK((wcsstr(v, L"EnableOSD,0") != nullptr) == osdOff);
            CHECK(rivaTunerOverride(v, !osdOff) != v && rivaTunerOverride(v, !osdOff)); // the interface changed at a restart
        }
        CHECK(!rivaTunerOverride(L"EnableOSD,1", false));
    }
    if (argc == 2) { // <folder>: a copy of RivaTuner's DLL with its own Profiles, never the installed one
        const std::wstring folder = argv[1], pipeName = L"\\\\.\\pipe\\dlss5studio-limiter-" + std::to_wstring(GetCurrentProcessId());
        const auto limitOf = [&](const wchar_t* file) { return int(GetPrivateProfileIntW(L"Framerate", L"Limit", -1, (folder + L"\\Profiles\\" + file).c_str())); };
        // Ends with the limit in force: first a game without a profile, then one that had its own.
        for (const int own : {-1, 30}) {
        const auto profile = folder + L"\\Profiles\\Essai.exe.cfg";
        if (own > 0) { CopyFileW((folder + L"\\Profiles\\Global").c_str(), profile.c_str(), FALSE); WritePrivateProfileStringW(L"Framerate", L"Limit", L"30", profile.c_str()); }
        const HANDLE pipe = CreateNamedPipeW(pipeName.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 1024, 1024, 0, nullptr);
        CHECK(pipe != INVALID_HANDLE_VALUE); int code = -1;
        std::thread helper([&] { code = helperMain(pipeName, folder); });
        ConnectNamedPipe(pipe, nullptr);
        const auto order = [&](const std::wstring& line, bool disturb = false) {
            DWORD n = 0; char answer = 0; WriteFile(pipe, line.data(), DWORD(line.size() * 2), &n, nullptr);
            if (disturb) { Sleep(150); WritePrivateProfileStringW(L"Framerate", L"Limit", L"30", (folder + L"\\Profiles\\Global").c_str()); }
            ReadFile(pipe, &answer, 1, &n, nullptr); return answer;
        };
        const int global = limitOf(L"Global"); CHECK(global == 0);
        CHECK(order(L"set 30 Essai.exe") == '1'); CHECK(limitOf(L"Essai.exe.cfg") == 30); CHECK(limitOf(L"Global") == global);
        CHECK(order(L"set 45 Essai.exe") == '1'); CHECK(limitOf(L"Essai.exe.cfg") == 45);
        CHECK(order(L"set 0 Essai.exe") == '1'); CHECK(limitOf(L"Essai.exe.cfg") == own); CHECK(limitOf(L"Global") == global);
        CHECK(order(L"set 40 Essai.exe", true) == '2'); CHECK(limitOf(L"Global") == global); CHECK(limitOf(L"Essai.exe.cfg") == 40);
        CloseHandle(pipe); helper.join(); // the program ended, whatever the way
        CHECK(code == 0); CHECK(limitOf(L"Essai.exe.cfg") == own); CHECK(limitOf(L"Global") == global);
        }
    }
    if (argc == 3) { // <pid> <fps>: a program that shows pictures as fast as it can
        Own own; const auto pid = wcstoul(argv[1], nullptr, 10); const unsigned fps = unsigned(_wtoi(argv[2]));
        const auto r = own.set(pid, fps); if (r != Result::Done) { std::printf("limite refusee %d\n", int(r)); return 1; }
        const auto rate = [&](int seconds, bool beat) {
            LARGE_INTEGER f, x, y; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&x); const long n = own.frames();
            for (int i = 0; i < seconds * 4; ++i) { if (beat) own.beat(); Sleep(250); }
            QueryPerformanceCounter(&y); return double(own.frames() - n) * f.QuadPart / (y.QuadPart - x.QuadPart);
        };
        rate(1, true); const double held = rate(4, true); own.set(pid, fps * 2); rate(1, true); const double twice = rate(3, true);
        rate(3, false); const double alone = rate(2, false);
        std::printf("limite %u: %.2f, %u: %.2f, sans l'appli: %.0f\n", fps, held, fps * 2, twice, alone);
        CHECK(held > fps * .98 && held < fps * 1.02); CHECK(twice > fps * 1.96 && twice < fps * 2.04); CHECK(alone > fps * 2.4);
    }
    std::printf(bad ? "%d echecs\n" : "ok\n", bad); return bad != 0;
}
