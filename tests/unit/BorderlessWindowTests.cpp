#include "studio/source/BorderlessWindow.h"

#include <cstdio>

using studio::source::BorderlessWindow;
using studio::source::CenteredWindow;

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { if (!ok) { std::printf("FAIL %s\n", what); ++failures; } };
    const auto pump = [] { MSG m; for (int i = 0; i < 20; ++i) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(2); } };
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        return m == WM_NCCALCSIZE && w && GetPropW(h, L"own-frame") ? 0 : DefWindowProcW(h, m, w, l);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"StudioBorderlessTest";
    RegisterClassW(&wc);
    const auto make = [&](DWORD style) { return CreateWindowExW(0, wc.lpszClassName, L"t", style, 100, 120, 640, 400, nullptr, nullptr, wc.hInstance, nullptr); };
    const auto clientOf = [](HWND w) { RECT r{}; GetClientRect(w, &r); return r; };
    const auto rectOf = [](HWND w) { RECT r{}; GetWindowRect(w, &r); return r; };

    const HWND window = make(WS_OVERLAPPEDWINDOW);
    pump();
    const RECT client = clientOf(window), rect = rectOf(window);
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE), exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    {
        BorderlessWindow frame;
        check(frame.apply(window), "frame removed");
        pump();
        check(!BorderlessWindow::framed(window), "no caption or border left");
        check(EqualRect(&client, &(const RECT&)clientOf(window)), "client size kept");
        const RECT bare = rectOf(window);
        check(bare.right - bare.left == client.right && bare.bottom - bare.top == client.bottom, "window is the client area");
        check(!frame.apply(window), "nothing left to remove");
        // The game puts its frame back: removed again, the first state is still what returns.
        SetWindowLongPtrW(window, GWL_STYLE, style);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        check(frame.apply(window), "frame removed a second time");
        pump();
    }
    pump();
    check(GetWindowLongPtrW(window, GWL_STYLE) == style && GetWindowLongPtrW(window, GWL_EXSTYLE) == exStyle, "styles restored");
    check(EqualRect(&rect, &(const RECT&)rectOf(window)), "position and size restored, also after a second removal");
    {   // 2026-12-31: a window that draws its own title bar grew at every capture.
        SetPropW(window, L"own-frame", HANDLE(1));
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        pump();
        const RECT own = rectOf(window);
        for (int i = 0; i < 3; ++i) { { BorderlessWindow frame; check(frame.apply(window), "own frame removed"); pump(); } pump(); }
        check(EqualRect(&own, &(const RECT&)rectOf(window)), "a window with its own title bar keeps its size");
        RemovePropW(window, L"own-frame");
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        pump();
    }
    {   // Ultrawide report 2026-12-30: a 3840x2160 game to the right of a 5120x2160 screen.
        const RECT screen{0, 0, 5120, 2160};
        const POINT bare = CenteredWindow::target({1280, 0, 5120, 2160}, {1280, 0, 5120, 2160}, screen);
        check(bare.x == 640 && bare.y == 0, "a frameless 4K window is centred on an ultrawide");
        const POINT framed = CenteredWindow::target({1000, 100, 2300, 850}, {1010, 140, 2290, 840}, screen);
        check(framed.x == 1910 && framed.y == 690, "the client area is what gets centred");
        const POINT large = CenteredWindow::target({10, 10, 6010, 3010}, {10, 10, 6010, 3010}, screen);
        check(large.x == 0 && large.y == 0, "a window larger than the screen starts at its corner");
        check(BorderlessWindow::uncutHeight(2139, 2189, 2160) == 2160 && BorderlessWindow::uncutHeight(1080, 1130, 2160) == 1080 &&
              BorderlessWindow::uncutHeight(2160, 2210, 2160) == 2160, "lines lost to the title bar come back");
        const RECT before = rectOf(window);
        {
            CenteredWindow centre;
            check(centre.apply(window), "window moved to the middle");
            pump();
            check(!centre.apply(window), "already centred");
        }
        pump();
        check(EqualRect(&before, &(const RECT&)rectOf(window)), "window back where it was");
    }
    DestroyWindow(window);

    const HWND popup = make(WS_POPUP);
    BorderlessWindow none;
    check(!none.apply(popup) && !none.window(), "a window without a frame is left alone");
    DestroyWindow(popup);
    check(!none.apply(popup), "a closed window is refused");
    if (!failures) std::puts("borderless window: OK");
    return failures != 0;
}
