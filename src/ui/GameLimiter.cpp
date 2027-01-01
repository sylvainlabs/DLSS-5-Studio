// SPDX-License-Identifier: GPL-3.0-only
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "studio/ui/GameLimiter.h"
#include "../../tools/game_limiter/LimiterShared.h"
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <sddl.h>
#include <bcrypt.h>
#include <algorithm>
#include <cwctype>
#include <format>
#include <map>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace studio::ui::limiter {
namespace {
constexpr wchar_t kPrefix[] = L"\\\\.\\pipe\\dlss5studio-limiter-";
constexpr DWORD kMessage = 1024;

bool endsWithExe(const std::wstring& name) {
    return name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0;
}
// The functions RivaTuner publishes for this purpose (its SDK, RTSSProfileInterface.h).
struct Profiles {
    void (*load)(LPCSTR) = nullptr; void (*save)(LPCSTR) = nullptr; void (*erase)(LPCSTR) = nullptr; void (*update)() = nullptr;
    BOOL (*get)(LPCSTR, LPBYTE, DWORD) = nullptr; BOOL (*set)(LPCSTR, LPBYTE, DWORD) = nullptr;
    std::wstring directory;
    bool open(const std::wstring& from) {
        directory = from; if (directory.empty()) return false;
        const HMODULE module = LoadLibraryExW((directory + L"\\RTSSHooks64.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) return false;
        const auto find = [&](auto& out, const char* name) { out = reinterpret_cast<std::remove_reference_t<decltype(out)>>(GetProcAddress(module, name)); return out != nullptr; };
        return find(load, "LoadProfile") && find(save, "SaveProfile") && find(erase, "DeleteProfile") && find(update, "UpdateProfiles")
            && find(get, "GetProfileProperty") && find(set, "SetProfileProperty");
    }
    std::wstring file(const std::wstring& program) const { return directory + L"\\Profiles\\" + program + L".cfg"; }
    bool read(const char* name, DWORD& v) const { return get(name, reinterpret_cast<LPBYTE>(&v), sizeof(v)) != FALSE; }
    bool write(const char* name, DWORD v) const { return set(name, reinterpret_cast<LPBYTE>(&v), sizeof(v)) != FALSE; }
};
struct Before { bool existed = false; DWORD limit = 0, denominator = 1; };
std::string narrow(const std::wstring& w) {
    std::string out(size_t(WideCharToMultiByte(CP_ACP, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_ACP, 0, w.data(), int(w.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}
std::wstring stem() { wchar_t path[MAX_PATH]{}; GetModuleFileNameW(nullptr, path, MAX_PATH); return path; }
// The pipe answers only to this user: nobody else can order a limit or read one.
struct UserOnly {
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
    UserOnly() {
        HANDLE token = nullptr; if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return;
        BYTE buffer[256]; DWORD size = 0; LPWSTR sid = nullptr;
        if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &sid)) {
            // An administrator account answering the prompt for a standard user counts too.
            ConvertStringSecurityDescriptorToSecurityDescriptorW(std::format(L"D:P(A;;GA;;;{})(A;;GA;;;BA)", sid).c_str(), SDDL_REVISION_1, &attributes.lpSecurityDescriptor, nullptr);
            LocalFree(sid);
        }
        CloseHandle(token);
    }
    ~UserOnly() { if (attributes.lpSecurityDescriptor) LocalFree(attributes.lpSecurityDescriptor); }
};
// Overlapped, so a helper that hangs or never comes cannot hold the caller for ever.
template <class Start> bool within(HANDLE pipe, HANDLE process, DWORD ms, DWORD& bytes, Start start) {
    OVERLAPPED o{}; o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool done = false;
    if (start(&o)) done = GetOverlappedResult(pipe, &o, &bytes, FALSE);
    else if (const DWORD e = GetLastError(); e == ERROR_PIPE_CONNECTED) done = true;
    else if (e == ERROR_IO_PENDING) {
        const HANDLE wait[]{o.hEvent, process};
        if (WaitForMultipleObjects(process ? 2 : 1, wait, FALSE, ms) == WAIT_OBJECT_0) done = GetOverlappedResult(pipe, &o, &bytes, FALSE);
        else { CancelIoEx(pipe, &o); GetOverlappedResult(pipe, &o, &bytes, TRUE); }
    }
    CloseHandle(o.hEvent); return done;
}
}

std::optional<Order> parse(const std::wstring& line) {
    if (line.rfind(L"set ", 0) != 0) return {};
    const auto space = line.find(L' ', 4); if (space == std::wstring::npos || space == 4 || space > 7) return {};
    Order order;
    for (size_t i = 4; i < space; ++i) { if (line[i] < L'0' || line[i] > L'9') return {}; order.fps = order.fps * 10 + unsigned(line[i] - L'0'); }
    order.program = line.substr(space + 1);
    if (order.fps != 0 && (order.fps < 15 || order.fps > 480)) return {};
    if (order.program.size() > 128 || !endsWithExe(order.program)) return {};
    for (wchar_t c : order.program) if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) return {};
    return order;
}
std::wstring format(const Order& o) { return std::format(L"set {} {}", o.fps, o.program); }
bool validPipe(const std::wstring& name) {
    const std::wstring prefix = kPrefix;
    return name.size() > prefix.size() && name.size() < 120 && name.rfind(prefix, 0) == 0
        && std::all_of(name.begin() + ptrdiff_t(prefix.size()), name.end(), [](wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || c == L'-'; });
}

std::wstring rivaTunerDirectory() {
    wchar_t path[MAX_PATH]{}; DWORD size = sizeof(path);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Unwinder\\RTSS", L"InstallDir", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, path, &size) != ERROR_SUCCESS) return {};
    std::wstring directory = path; while (!directory.empty() && directory.back() == L'\\') directory.pop_back();
    return GetFileAttributesW((directory + L"\\RTSSHooks64.dll").c_str()) == INVALID_FILE_ATTRIBUTES ? std::wstring{} : directory;
}
bool rivaTunerRunning() {
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (list == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{sizeof(e)}; bool found = false;
    for (BOOL more = Process32FirstW(list, &e); more && !found; more = Process32NextW(list, &e)) found = _wcsicmp(e.szExeFile, L"RTSS.exe") == 0;
    CloseHandle(list); return found;
}

unsigned rivaTunerGlobalLimit(const std::wstring& directory) {
    return directory.empty() ? 0 : GetPrivateProfileIntW(L"Framerate", L"Limit", 0, (directory + L"\\Profiles\\Global").c_str());
}

int helperMain(const std::wstring& name) { return helperMain(name, rivaTunerDirectory()); }
int helperMain(const std::wstring& name, const std::wstring& directory) {
    if (!validPipe(name)) return 2;
    const HANDLE pipe = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return 3;
    DWORD mode = PIPE_READMODE_MESSAGE; SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
    Profiles rtss; const bool ready = rtss.open(directory);
    std::map<std::wstring, Before> before;
    // The limit is the game's only. Should RivaTuner's Global profile, which holds every program
    // back, take a new one at the same moment, it gets its own value again.
    bool globalMended = false;
    const auto globalLimit = [&] { DWORD v = 0; rtss.load(""); rtss.read("FramerateLimit", v); return v; };
    const auto guardGlobal = [&](DWORD was) {
        Sleep(300);
        if (globalLimit() == was) return;
        if (rtss.write("FramerateLimit", was)) { rtss.save(""); rtss.update(); globalMended = true; }
    };
    const auto apply = [&](const std::wstring& program, DWORD limit, DWORD denominator) {
        const auto profile = narrow(program); if (profile.empty()) return false; // RivaTuner takes no name for Global
        rtss.load(profile.c_str());
        if (!rtss.write("FramerateLimit", limit) || !rtss.write("FramerateLimitDenominator", denominator)) return false;
        rtss.save(profile.c_str()); rtss.update();
        // What is in force is what the file says, not what was asked.
        DWORD now = ~0u; rtss.load(profile.c_str());
        return GetFileAttributesW(rtss.file(program).c_str()) != INVALID_FILE_ATTRIBUTES && rtss.read("FramerateLimit", now) && now == limit;
    };
    // A copy of the name: erasing the entry ends the one in the map, and an empty name is Global.
    const auto restore = [&](const std::wstring program) {
        const auto it = before.find(program); if (it == before.end()) return true;
        const auto old = it->second; before.erase(it);
        if (old.existed) return apply(program, old.limit, old.denominator);
        const auto profile = narrow(program); if (profile.empty()) return false;
        rtss.erase(profile.c_str()); rtss.update(); return true;
    };
    for (;;) {
        wchar_t text[kMessage / sizeof(wchar_t)]{}; DWORD bytes = 0;
        if (!ReadFile(pipe, text, sizeof(text) - sizeof(wchar_t), &bytes, nullptr)) break; // the program ended
        bool ok = false;
        if (const auto order = parse(std::wstring(text, bytes / sizeof(wchar_t))); order && ready) {
            const DWORD global = globalLimit(); globalMended = false;
            if (order->fps == 0) ok = restore(order->program);
            else {
                if (!before.contains(order->program)) {
                    Before b; b.existed = GetFileAttributesW(rtss.file(order->program).c_str()) != INVALID_FILE_ATTRIBUTES;
                    rtss.load(narrow(order->program).c_str());
                    rtss.read("FramerateLimit", b.limit); rtss.read("FramerateLimitDenominator", b.denominator);
                    before[order->program] = b;
                }
                ok = apply(order->program, order->fps, 1);
                if (!ok) restore(order->program);
            }
            guardGlobal(global);
        }
        const char answer = !ok ? '0' : globalMended ? '2' : '1'; DWORD written = 0;
        if (!WriteFile(pipe, &answer, 1, &written, nullptr)) break;
    }
    if (!before.empty()) {
        const DWORD global = globalLimit();
        while (!before.empty()) restore(before.begin()->first);
        guardGlobal(global);
    }
    CloseHandle(pipe); return 0;
}

Result Client::start() {
    BYTE random[16]{}; BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::wstring name = kPrefix; for (BYTE b : random) name += std::format(L"{:02x}", b);
    UserOnly security;
    const HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS, 1, kMessage, kMessage, 0, &security.attributes);
    if (pipe == INVALID_HANDLE_VALUE) return Result::Failed;
    const std::wstring program = stem(), arguments = L"--game-limiter " + name;
    SHELLEXECUTEINFOW run{sizeof(run)}; run.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    run.lpVerb = L"runas"; run.lpFile = program.c_str(); run.lpParameters = arguments.c_str(); run.nShow = SW_HIDE;
    if (!ShellExecuteExW(&run) || !run.hProcess) {
        const bool declined = GetLastError() == ERROR_CANCELLED;
        CloseHandle(pipe); return declined ? Result::Declined : Result::Failed;
    }
    DWORD bytes = 0, client = 0;
    if (!within(pipe, run.hProcess, 15000, bytes, [&](OVERLAPPED* o) { return ConnectNamedPipe(pipe, o); })
        || !GetNamedPipeClientProcessId(pipe, &client) || client != GetProcessId(run.hProcess)) {
        CloseHandle(pipe); CloseHandle(run.hProcess); return Result::Failed;
    }
    pipe_ = pipe; helper_ = run.hProcess; return Result::Done;
}
Result Client::set(const Order& order) {
    const auto text = format(order); if (!parse(text)) return Result::Failed;
    if (helper_ && WaitForSingleObject(helper_, 0) == WAIT_OBJECT_0) stop();
    if (!pipe_) { if (order.fps == 0) return Result::Done; if (const auto r = start(); r != Result::Done) return r; }
    DWORD bytes = 0; char answer = 0;
    if (!within(pipe_, helper_, 5000, bytes, [&](OVERLAPPED* o) { return WriteFile(pipe_, text.data(), DWORD(text.size() * sizeof(wchar_t)), nullptr, o); })
        || !within(pipe_, helper_, 5000, bytes, [&](OVERLAPPED* o) { return ReadFile(pipe_, &answer, 1, nullptr, o); })) { stop(); return Result::Failed; }
    globalMended_ = answer == '2';
    return answer == '1' || answer == '2' ? Result::Done : Result::Failed;
}
void Client::stop() {
    if (pipe_) { CloseHandle(pipe_); pipe_ = nullptr; }
    if (helper_) { WaitForSingleObject(helper_, 2000); CloseHandle(helper_); helper_ = nullptr; }
}

bool protectedName(const std::wstring& file) {
    std::wstring f = file; for (auto& c : f) c = wchar_t(towlower(c));
    for (const wchar_t* start : {L"easyanticheat", L"eac_", L"start_protected_game", L"beclient", L"beservice", L"battleye", L"bedaisy", L"vgk", L"vanguard", L"gamemon", L"npgg", L"npkcrypt",
                                 L"xigncode", L"x3.xem", L"xhunter", L"faceit", L"eseaclient", L"equ8", L"randgrid", L"ricochet", L"mhyprot", L"ace-", L"anticheat", L"tpsafe", L"nprotect",
                                 // no file of their own to find: games watched by Vanguard, VAC or their publisher
                                 L"valorant", L"league of legends", L"cs2.exe", L"csgo.exe", L"dota2.exe", L"tf_win64", L"overwatch", L"cod.exe", L"gta5_enhanced_be", L"robloxplayer", L"wow.exe"})
        if (f.rfind(start, 0) == 0) return true;
    return false;
}
std::wstring antiCheat(unsigned long pid) {
    std::wstring path;
    if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t text[1024]{}; DWORD size = 1024; if (QueryFullProcessImageNameW(p, 0, text, &size)) path = text;
        CloseHandle(p);
    }
    const auto slash = path.rfind(L'\\'); if (slash == std::wstring::npos) return {};
    if (protectedName(path.substr(slash + 1))) return path.substr(slash + 1);
    // Loaded into the game.
    if (const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid); list != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W m{sizeof(m)}; std::wstring found;
        for (BOOL more = Module32FirstW(list, &m); more && found.empty(); more = Module32NextW(list, &m)) if (protectedName(m.szModule)) found = m.szModule;
        CloseHandle(list); if (!found.empty()) return found;
    }
    // Shipped with it: its folder and up to two above (…\Binaries\Win64\game.exe).
    std::wstring folder = path.substr(0, slash);
    for (int up = 0; up < 3; ++up) {
        WIN32_FIND_DATAW d; const HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &d); std::wstring found;
        if (find != INVALID_HANDLE_VALUE) { do if (protectedName(d.cFileName)) { found = d.cFileName; break; } while (FindNextFileW(find, &d)); FindClose(find); }
        if (!found.empty()) return found;
        const auto cut = folder.rfind(L'\\'); if (cut == std::wstring::npos || cut < 3) break;
        const auto parent = folder.substr(0, cut), name = parent.substr(parent.rfind(L'\\') + 1);
        if (_wcsicmp(name.c_str(), L"common") == 0 || _wcsicmp(name.c_str(), L"Program Files") == 0 || _wcsicmp(name.c_str(), L"Program Files (x86)") == 0) break; // other games
        folder = parent;
    }
    return {};
}

Result Own::set(unsigned long pid, unsigned fps) {
    using namespace dlss5limiter;
    if (fps == 0) { if (view_) InterlockedExchange(&static_cast<Shared*>(view_)->fps, 0); return Result::Done; }
    if (fps < 15 || fps > 480 || pid == 0 || pid == GetCurrentProcessId()) return Result::Failed;
    if (pid_ != pid) stop();
    if (!view_) {
        if (!antiCheat(pid).empty()) return Result::AntiCheat;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!process) return Result::Elevated;
        BOOL wow = FALSE; IsWow64Process(process, &wow); CloseHandle(process);
        std::wstring folder = stem(); folder.resize(folder.rfind(L'\\'));
        const std::wstring program = std::format(L"{}\\game-limiter\\game-limiter{}.exe", folder, wow ? 32 : 64);
        wchar_t name[64]; mappingName(name, pid);
        map_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
        const bool known = map_ && GetLastError() == ERROR_ALREADY_EXISTS; // the game still holds it from an earlier run of this program
        view_ = map_ ? MapViewOfFile(map_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Shared)) : nullptr;
        if (!view_) { stop(); return Result::Failed; }
        auto* s = static_cast<Shared*>(view_); pid_ = pid;
        s->version = 1; s->beat = LONG(GetTickCount()); InterlockedExchange(&s->magic, LONG(kMagic));
        if (!known || s->hooked == 0) {
            std::wstring line = std::format(L"\"{}\" {}", program, pid); STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
            if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { stop(); return Result::Failed; }
            DWORD code = 1; if (WaitForSingleObject(pi.hProcess, 12000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            if (code != 0) { stop(); return code == 5 ? Result::Elevated : Result::Failed; }
            for (int i = 0; i < 100 && s->hooked == 0; ++i) Sleep(50);
        }
        if (s->hooked <= 0) { stop(); return Result::NoHook; }
    }
    auto* s = static_cast<Shared*>(view_); s->beat = LONG(GetTickCount()); InterlockedExchange(&s->fps, LONG(fps)); return Result::Done;
}
void Own::beat() { if (view_) static_cast<dlss5limiter::Shared*>(view_)->beat = LONG(GetTickCount()); }
long Own::frames() const { return view_ ? static_cast<dlss5limiter::Shared*>(view_)->frames : -1; }
void Own::stop() {
    if (view_) { InterlockedExchange(&static_cast<dlss5limiter::Shared*>(view_)->fps, 0); UnmapViewOfFile(view_); view_ = nullptr; }
    if (map_) { CloseHandle(map_); map_ = nullptr; }
    pid_ = 0;
}
}
