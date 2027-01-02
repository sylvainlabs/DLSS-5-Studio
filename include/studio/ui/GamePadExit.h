#pragma once
// Leaves game mode from an Xbox-type gamepad: View and Menu held together. Reading the pad does not
// depend on which program is in front or on its rights, unlike the keyboard.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xinput.h>
#include <array>

namespace studio::ui {
// Pure part: both buttons held for holdMs give one exit, until they are released.
class PadHold {
public:
    static constexpr ULONGLONG holdMs = 1200;
    bool update(bool held, ULONGLONG now) {
        if (!held) { since_ = 0; fired_ = false; return false; }
        if (!since_) since_ = now ? now : 1;
        if (fired_ || now - since_ < holdMs) return false;
        return fired_ = true;
    }
    void reset() { since_ = 0; fired_ = true; } // still held from before: must be released first
private:
    ULONGLONG since_ = 0;
    bool fired_ = false;
};

class GamePadExit {
public:
    GamePadExit() = default;
    GamePadExit(const GamePadExit&) = delete;
    GamePadExit& operator=(const GamePadExit&) = delete;
    ~GamePadExit() { if (library_) FreeLibrary(library_); }
    void reset() { hold_.reset(); }
    // GUI thread, a few times a second in game mode only. Empty slots are slow to ask: every 3 s.
    bool poll(ULONGLONG now) {
        if (!loaded_) {
            loaded_ = true;
            library_ = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (library_) state_ = reinterpret_cast<State>(GetProcAddress(library_, "XInputGetState"));
        }
        if (!state_) return false;
        const bool search = now >= nextSearch_;
        if (search) nextSearch_ = now + 3000;
        bool held = false;
        for (DWORD i = 0; i < present_.size(); ++i) {
            if (!present_[i] && !search) continue;
            XINPUT_STATE s{};
            present_[i] = state_(i, &s) == ERROR_SUCCESS;
            constexpr WORD both = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START;
            held |= present_[i] && (s.Gamepad.wButtons & both) == both;
        }
        return hold_.update(held, now);
    }
    bool connected() const { for (const bool p : present_) if (p) return true; return false; }
private:
    using State = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    HMODULE library_ = nullptr;
    State state_ = nullptr;
    bool loaded_ = false;
    ULONGLONG nextSearch_ = 0;
    std::array<bool, XUSER_MAX_COUNT> present_{};
    PadHold hold_;
};
}
