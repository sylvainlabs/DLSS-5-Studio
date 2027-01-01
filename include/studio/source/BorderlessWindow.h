#pragma once

// Removes another program's title bar and frame while its window is captured, and puts
// them back afterwards. The client area keeps its size, so the game does not re-create
// its swap chain; it is only moved when part of it would hang off its monitor.

#include <algorithm>
#include <cstdlib>
#include <windows.h>

namespace studio::source {

class BorderlessWindow {
public:
    BorderlessWindow() = default;
    BorderlessWindow(const BorderlessWindow&) = delete;
    BorderlessWindow& operator=(const BorderlessWindow&) = delete;
    ~BorderlessWindow() { restore(); }

    static constexpr LONG_PTR frameStyle = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    static constexpr LONG_PTR frameExStyle = WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE;

    static bool framed(HWND window) {
        return (GetWindowLongPtrW(window, GWL_STYLE) & (WS_BORDER | WS_DLGFRAME | WS_THICKFRAME)) != 0;
    }

    // False when there is nothing to remove or the program refuses (elevated, not
    // responding, minimized, maximized); the client-area crop covers those cases.
    bool apply(HWND window) {
        if (!IsWindow(window) || IsIconic(window) || IsZoomed(window) || IsHungAppWindow(window) || !framed(window)) return false;
        RECT rect{}, client{};
        POINT origin{};
        if (!GetWindowRect(window, &rect) || !GetClientRect(window, &client) || !ClientToScreen(window, &origin) ||
            client.right < 16 || client.bottom < 16) return false;
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE), exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
        // The same window again (the game put its frame back): keep what was saved first.
        if (window_ != window) {
            restore();
            window_ = window;
            style_ = style & (frameStyle);
            exStyle_ = exStyle & (frameExStyle);
            x_ = rect.left;
            y_ = rect.top;
            outer_ = {rect.right - rect.left, rect.bottom - rect.top};
            bare_ = {};
        }
        MONITORINFO monitor{sizeof(monitor)};
        const bool known = GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) != 0;
        if (known) client.bottom = uncutHeight(client.bottom, rect.bottom - rect.top, monitor.rcMonitor.bottom - monitor.rcMonitor.top);
        SetWindowLongPtrW(window, GWL_STYLE, style & ~frameStyle);
        SetWindowLongPtrW(window, GWL_EXSTYLE, exStyle & ~frameExStyle);
        if (framed(window)) { window_ = nullptr; return false; }
        SIZE size = outerSize(window, client);
        // The game put its frame back inside the same rectangle: the frame took those lines from
        // the picture, which would lose them again at every removal.
        if (bare_.cx && rect.right - rect.left == bare_.cx && rect.bottom - rect.top == bare_.cy) size = bare_;
        int x = origin.x, y = origin.y;
        if (known) {
            const RECT& m = monitor.rcMonitor;
            x = std::max(int(m.left), std::min(x, int(m.right - size.cx)));
            y = std::max(int(m.top), std::min(y, int(m.bottom - size.cy)));
        }
        if (!bare_.cx) bare_ = size;
        SetWindowPos(window, nullptr, x, y, size.cx, size.cy, flags);
        return true;
    }

    void restore() noexcept {
        const HWND window = window_;
        window_ = nullptr;
        if (!window || !IsWindow(window) || IsHungAppWindow(window)) return;
        RECT client{};
        const bool sized = !IsIconic(window) && !IsZoomed(window) && GetClientRect(window, &client);
        SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) | style_);
        SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | exStyle_);
        // The size it had, not one worked out from the frame: windows that draw their own title bar
        // or ignore the display scaling grew or shrank a little at every capture. Only a size
        // changed since then (a new resolution in the game) is carried over.
        const SIZE size{outer_.cx + client.right - bare_.cx, outer_.cy + client.bottom - bare_.cy};
        SetWindowPos(window, nullptr, x_, y_, size.cx, size.cy, flags | (sized ? 0u : SWP_NOMOVE | SWP_NOSIZE));
    }

    HWND window() const { return window_; }

    // Windows keeps a framed window no taller than the screen plus its frame, so a game as
    // tall as the screen loses a few client lines to its title bar (RE6 at 3840x2160 on a
    // 2160 line display: 2139). Without the frame it gets them back.
    static LONG uncutHeight(LONG client, LONG outer, LONG monitor) {
        return client < monitor && outer >= monitor ? monitor : client;
    }

private:
    // Asynchronous: a busy game must not hold up the capture thread.
    static constexpr UINT flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_ASYNCWINDOWPOS;

    static SIZE outerSize(HWND window, const RECT& client) {
        RECT r = client;
        AdjustWindowRectExForDpi(&r, DWORD(GetWindowLongPtrW(window, GWL_STYLE)), GetMenu(window) != nullptr,
                                 DWORD(GetWindowLongPtrW(window, GWL_EXSTYLE)), GetDpiForWindow(window));
        return {r.right - r.left, r.bottom - r.top};
    }

    HWND window_ = nullptr;
    LONG_PTR style_ = 0, exStyle_ = 0;
    int x_ = 0, y_ = 0;
    SIZE outer_{}, bare_{}; // with its frame, and right after the frame was removed
};

// Puts another program's window in the middle of its monitor and back where it was.
class CenteredWindow {
public:
    CenteredWindow() = default;
    CenteredWindow(const CenteredWindow&) = delete;
    CenteredWindow& operator=(const CenteredWindow&) = delete;
    ~CenteredWindow() { restore(); }

    // Where the window goes so that its client area is centred; an area larger than the
    // monitor stays at the top left edge.
    static POINT target(const RECT& window, const RECT& client, const RECT& monitor) {
        const LONG x = monitor.left + std::max(0L, (monitor.right - monitor.left - (client.right - client.left)) / 2);
        const LONG y = monitor.top + std::max(0L, (monitor.bottom - monitor.top - (client.bottom - client.top)) / 2);
        return {window.left + x - client.left, window.top + y - client.top};
    }

    // True when the window had to be moved.
    bool apply(HWND window) {
        if (!IsWindow(window) || IsIconic(window) || IsZoomed(window) || IsHungAppWindow(window)) return false;
        RECT rect{}, client{};
        POINT origin{};
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetWindowRect(window, &rect) || !GetClientRect(window, &client) || !ClientToScreen(window, &origin) ||
            client.right < 16 || client.bottom < 16 ||
            !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
        OffsetRect(&client, origin.x, origin.y);
        const POINT to = target(rect, client, monitor.rcMonitor);
        if (std::abs(to.x - rect.left) <= 1 && std::abs(to.y - rect.top) <= 1) return false;
        if (window_ != window) { restore(); window_ = window; from_ = {rect.left, rect.top}; }
        SetWindowPos(window, nullptr, to.x, to.y, 0, 0, flags);
        return true;
    }

    void restore() noexcept {
        const HWND window = window_;
        window_ = nullptr;
        if (window && IsWindow(window) && !IsIconic(window) && !IsZoomed(window) && !IsHungAppWindow(window))
            SetWindowPos(window, nullptr, from_.x, from_.y, 0, 0, flags);
    }

private:
    static constexpr UINT flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
    HWND window_ = nullptr;
    POINT from_{};
};

} // namespace studio::source
