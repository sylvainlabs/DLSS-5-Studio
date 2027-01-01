// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// A frame rate limit for the captured game, by either of two ways.
// 1. RivaTuner Statistics Server, when it is running.
// RivaTuner's profiles are writable by administrators only, so a second, elevated process of this
// program writes them: Windows asks once, at the first use. It takes orders from the pipe it was
// started with, touches nothing but the frame rate limit, and puts every profile back as it was
// when this program ends, however it ends.
// 2. Our own: tools/game_limiter is loaded into the game and waits before each picture is shown.
// Nothing is installed, but an anti-cheat may take it for a cheat: the user is told so, and it is
// refused for games where one is found.
#include <mutex>
#include <optional>
#include <string>

namespace studio::ui::limiter {
struct Order { std::wstring program; unsigned fps = 0; }; // fps 0: the game's own limit again
// "set 30 game.exe". Only a bare file name of a program is accepted.
std::optional<Order> parse(const std::wstring& line);
std::wstring format(const Order& order);
bool validPipe(const std::wstring& name);

std::wstring rivaTunerDirectory(); // empty: not installed
bool rivaTunerRunning();
unsigned rivaTunerGlobalLimit(const std::wstring& directory); // the one for every program, 0: none
int helperMain(const std::wstring& pipe); // the elevated process
int helperMain(const std::wstring& pipe, const std::wstring& directory); // tests: a copy of RivaTuner

enum class Result { Done, Declined, Failed, Elevated, AntiCheat, NoHook };
class Client {
public:
    ~Client() { stop(); }
    Result set(const Order& order); // may wait for the Windows prompt: not for the interface thread
    void stop();                    // the helper restores the profiles and ends
    bool connected() const { return pipe_ != nullptr; }
    bool ready() const { return pipe_ != nullptr; } // the helper is there: Windows does not ask again
    bool globalMended() const { return globalMended_; } // the last order had moved the Global profile
private:
    Result start();
    bool globalMended_ = false;
    void* pipe_ = nullptr; void* helper_ = nullptr;
};

// The name of the anti-cheat that goes with this game, empty when none was found.
std::wstring antiCheat(unsigned long pid);
bool protectedName(const std::wstring& file); // one file, module or program name

class Own {
public:
    ~Own() { stop(); }
    Result set(unsigned long pid, unsigned fps);
    void beat();                    // at least every two seconds, or the game runs free again
    long frames() const;            // pictures the game has shown since, -1 unknown
    void stop();
private:
    void* map_ = nullptr; void* view_ = nullptr; unsigned long pid_ = 0;
};
// Both, for a worker thread; the beat comes from the interface.
struct Service { std::mutex mutex; Client riva; Own own; };
}
