// SPDX-License-Identifier: GPL-3.0-only
// The built-in frame rate limiter, loaded into the game on the user's order (LimiterInject.cpp).
// It does one thing: it waits before the game shows a picture, so that pictures leave at an even
// rate. It never reads or changes the game's memory, input or picture.
#include "LimiterShared.h"
#include <d3d11.h>
#include <d3d9.h>
#include <dxgi1_2.h>
#include <intrin.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
using namespace dlss5limiter;
namespace {
HINSTANCE self; Shared* shared; HANDLE timer; std::atomic_flag waiting = ATOMIC_FLAG_INIT; std::atomic<void*> chain{nullptr}; std::atomic<int64_t> chainSeen{0};
int64_t frequency, next; thread_local bool inside;
int64_t ticks() { LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart; }

void pace(void* source) {
    InterlockedIncrement(&shared->frames);
    const LONG fps = shared->fps;
    if (fps < 15 || fps > 480 || GetTickCount() - DWORD(shared->beat) > 2000) { next = 0; return; }
    int64_t now = ticks();
    // A launcher bar or a video overlay with a swapchain of its own does not take the game's turns.
    void* owner = chain.load();
    if (owner != source) {
        if (owner && now - chainSeen.load() < frequency) return;
        chain = source; next = 0;
    }
    chainSeen = now;
    if (waiting.test_and_set()) return;
    const int64_t period = frequency / fps;
    if (next == 0 || now - next > period) next = now; // behind: no rush of pictures to catch up
    while (now < next) {
        const int64_t left = (next - now) * 10000000 / frequency; // 100 ns
        if (left > 15000 && timer) {
            LARGE_INTEGER due; due.QuadPart = -(left - 10000);
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
        } else if (left > 25000) Sleep(1);
        else _mm_pause();
        now = ticks();
    }
    next += period; waiting.clear();
}
struct Turn { bool first; explicit Turn(void* s, bool counts) : first(!inside) { inside = true; if (first && counts) pace(s); } ~Turn() { if (first) inside = false; } };

template <class F> bool slot(void* object, size_t index, F replacement, F& original) {
    void** entry = &(*reinterpret_cast<void***>(object))[index];
    if (*entry == reinterpret_cast<void*>(replacement)) return true;
    DWORD old; if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    original = reinterpret_cast<F>(*entry);
    InterlockedExchangePointer(entry, reinterpret_cast<void*>(replacement));
    VirtualProtect(entry, sizeof(void*), old, &old); return true;
}

using Present = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using Present9 = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using Present9Ex = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using Chain9 = HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
Present present; Present1 present1; Present9 present9, table9; Present9Ex present9Ex, table9Ex; Chain9 chain9;
HRESULT STDMETHODCALLTYPE onPresent(IDXGISwapChain* c, UINT sync, UINT flags) { Turn t(c, !(flags & DXGI_PRESENT_TEST)); return present(c, sync, flags); }
HRESULT STDMETHODCALLTYPE onPresent1(IDXGISwapChain1* c, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) { Turn t(c, !(flags & DXGI_PRESENT_TEST)); return present1(c, sync, flags, p); }
// RivaTuner writes its own jump back after every call and ours is gone. By then the game's device
// is known, and the table it carries leads here instead (table9, table9Ex).
HRESULT STDMETHODCALLTYPE onTable9(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) { Turn t(d, true); return table9(d, a, b, w, r); }
HRESULT STDMETHODCALLTYPE onTable9Ex(IDirect3DDevice9Ex* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) { Turn t(d, true); return table9Ex(d, a, b, w, r, f); }
HRESULT STDMETHODCALLTYPE onPresent9(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) { slot(d, 17, &onTable9, table9); Turn t(d, true); return present9(d, a, b, w, r); }
HRESULT STDMETHODCALLTYPE onPresent9Ex(IDirect3DDevice9Ex* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) { slot(d, 121, &onTable9Ex, table9Ex); Turn t(d, true); return present9Ex(d, a, b, w, r, f); }
HRESULT STDMETHODCALLTYPE onChain9(IDirect3DSwapChain9* c, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) { Turn t(c, true); return chain9(c, a, b, w, r, f); }

// Direct3D 9 devices carry a table of their own, so a table entry is not enough: the function
// itself is led here. Only three starts are known and touched, anything else is left alone.
bool write8(BYTE* f, const BYTE (&start)[8]) { // in one write, the game may be calling it
    if (reinterpret_cast<uintptr_t>(f) & 7) return false;
    DWORD old; if (!VirtualProtect(f, 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    LONG64 value; memcpy(&value, start, 8); InterlockedExchange64(reinterpret_cast<LONG64*>(f), value);
    FlushInstructionCache(GetCurrentProcess(), f, 8); VirtualProtect(f, 8, old, &old); return true;
}
#ifdef _WIN64
BYTE* nearby(BYTE* f) { // a jump reaches two gigabytes
    static BYTE* page; static size_t used;
    if (page && used + 64 <= 4096 && llabs(page - f) < 0x70000000) { used += 64; return page + used - 64; }
    const auto base = reinterpret_cast<uintptr_t>(f) & ~uintptr_t(0xFFFF);
    for (uintptr_t d = 0x10000; d < 0x70000000; d += 0x10000) for (const uintptr_t at : {base - d, base + d})
        if (void* m = VirtualAlloc(reinterpret_cast<void*>(at), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) { page = static_cast<BYTE*>(m); used = 64; return page; }
    return nullptr;
}
void farJump(BYTE* at, const void* to) { const BYTE code[6]{0xFF, 0x25}; memcpy(at, code, 6); memcpy(at + 6, &to, 8); }
#endif
template <class F> bool entryPoint(BYTE* f, F replacement, F& original) {
    const void* target = reinterpret_cast<void*>(replacement); BYTE start[8]; memcpy(start, f, 8);
    const auto jumpTo = [&](const void* to) { const LONG d = LONG(static_cast<const BYTE*>(to) - (f + 5)); start[0] = 0xE9; memcpy(start + 1, &d, 4); };
    if (f[0] == 0xE9) { // another program's (RivaTuner's overlay): ours first, then theirs
        LONG d; memcpy(&d, f + 1, 4); const auto theirs = reinterpret_cast<F>(f + 5 + d);
        if (theirs == replacement) return true;
#ifdef _WIN64
        const BYTE* there = f + 5 + d; const void* to; memcpy(&to, there + 6, 8);
        if (there[0] == 0xFF && there[1] == 0x25 && to == target) return true;
        BYTE* relay = nearby(f); if (!relay) return false; farJump(relay, target); target = relay;
#endif
        original = theirs; jumpTo(target); return write8(f, start);
    }
#ifdef _WIN64
    const BYTE save[4]{0x48, 0x89, 0x5C, 0x24}; // mov [rsp+n], rbx: five bytes, movable
    if (memcmp(f, save, 4) != 0) return false;
    BYTE* relay = nearby(f); if (!relay) return false;
    farJump(relay, target); memcpy(relay + 16, f, 5); farJump(relay + 21, f + 5);
    original = reinterpret_cast<F>(relay + 16); jumpTo(relay); return write8(f, start);
#else
    // The two-byte no-op Microsoft leaves for this, after five free bytes.
    if (f[0] != 0x8B || f[1] != 0xFF) return false;
    for (int i = 1; i <= 5; ++i) if (f[-i] != 0x90 && f[-i] != 0xCC) return false;
    DWORD old; if (!VirtualProtect(f - 5, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    f[-5] = 0xE9; *reinterpret_cast<LONG*>(f - 4) = LONG(static_cast<const BYTE*>(target) - f); VirtualProtect(f - 5, 5, old, &old);
    original = reinterpret_cast<F>(f + 2); start[0] = 0xEB; start[1] = 0xF9; return write8(f, start);
#endif
}
HWND window() {
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = self; c.lpszClassName = L"dlss5studio-limiter"; RegisterClassW(&c);
    return CreateWindowExW(0, c.lpszClassName, L"", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, self, nullptr);
}
bool hookDxgi(HWND w) {
    const HMODULE d3d11 = GetModuleHandleW(L"d3d11.dll") ? GetModuleHandleW(L"d3d11.dll") : LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto create = d3d11 ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN>(GetProcAddress(d3d11, "D3D11CreateDeviceAndSwapChain")) : nullptr;
    if (!create) return false;
    DXGI_SWAP_CHAIN_DESC d{}; d.BufferCount = 2; d.BufferDesc.Width = d.BufferDesc.Height = 8; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain* c = nullptr; ID3D11Device* device = nullptr;
    if (FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &c, &device, nullptr, nullptr))) return false;
    bool ok = slot(c, 8, &onPresent, present);
    IDXGISwapChain1* c1 = nullptr;
    if (SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&c1)))) { ok &= slot(c1, 22, &onPresent1, present1); c1->Release(); }
    c->Release(); device->Release(); return ok;
}
BYTE *code9, *code9Ex;
bool lead9() { entryPoint(code9Ex, &onPresent9Ex, present9Ex); return entryPoint(code9, &onPresent9, present9); }
bool hook9(HWND w) {
    const HMODULE d3d9 = GetModuleHandleW(L"d3d9.dll");
    const auto create = d3d9 ? reinterpret_cast<HRESULT(WINAPI*)(UINT, IDirect3D9Ex**)>(GetProcAddress(d3d9, "Direct3DCreate9Ex")) : nullptr;
    IDirect3D9Ex* d3d = nullptr; if (!create || FAILED(create(D3D_SDK_VERSION, &d3d))) return false;
    D3DPRESENT_PARAMETERS p{}; p.Windowed = TRUE; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.hDeviceWindow = w; p.BackBufferWidth = p.BackBufferHeight = 8;
    IDirect3DDevice9Ex* device = nullptr; bool ok = false;
    if (SUCCEEDED(d3d->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_NOWINDOWCHANGES, &p, nullptr, &device))) {
        BYTE** const table = *reinterpret_cast<BYTE***>(device); code9 = table[17]; code9Ex = table[121];
        ok = lead9();
        IDirect3DSwapChain9* c = nullptr;
        if (SUCCEEDED(device->GetSwapChain(0, &c))) { slot(c, 3, &onChain9, chain9); c->Release(); }
        device->Release();
    }
    d3d->Release(); return ok;
}
DWORD WINAPI run(void*) {
    wchar_t name[64]; mappingName(name, GetCurrentProcessId());
    const HANDLE map = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name);
    shared = map ? static_cast<Shared*>(MapViewOfFile(map, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Shared))) : nullptr;
    if (!shared || shared->magic != LONG(kMagic)) return 1;
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); frequency = f.QuadPart;
    timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* high resolution */, TIMER_ALL_ACCESS);
    const HWND w = window(); LONG hooked = 0;
    // Direct3D 9 only where the game has it; DXGI where it has that, or nothing yet.
    if (GetModuleHandleW(L"d3d9.dll") && hook9(w)) hooked |= 2;
    if ((GetModuleHandleW(L"dxgi.dll") || !hooked) && hookDxgi(w)) hooked |= 1;
    DestroyWindow(w); InterlockedExchange(&shared->hooked, hooked ? hooked : -1);
    // A game that makes a new device (another resolution) has a new table: lead it here again.
    for (LONG seen = -1; hooked & 2; Sleep(1500)) {
        const LONG now = shared->frames;
        if (now == seen && shared->fps > 0 && GetTickCount() - DWORD(shared->beat) < 2000)
            for (int i = 0; i < 60 && shared->frames == now; ++i) { lead9(); Sleep(5); } // RivaTuner may be writing its own back
        seen = now;
    }
    return 0;
}
}
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = module; DisableThreadLibraryCalls(module);
        HMODULE pinned; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module), &pinned); // the game calls into it until it ends
        if (const HANDLE t = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
