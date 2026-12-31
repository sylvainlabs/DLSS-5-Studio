#pragma once
// The main window draws its own frame (Qt::FramelessWindowHint), and Windows only snaps a
// window that has a sizing frame and a maximise box. WindowSnap gives it both and then hands
// the whole rectangle back to the interface, so nothing of that frame is ever drawn.
#include <QAbstractNativeEventFilter>
#include <QQuickWindow>
#include <QTimer>
#include <algorithm>
#include <cwchar>
#include <format>
#include <windows.h>
#include "studio/Log.h"

class WindowSnap final : public QAbstractNativeEventFilter {
public:
    explicit WindowSnap(QQuickWindow* window) : window_(window), hwnd_(reinterpret_cast<HWND>(window->winId())) {
        arranged_ = reinterpret_cast<BOOL(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"));
    }

    // Qt rebuilds the style on a fullscreen switch or a flag change, so this runs again on
    // every visibility and activation change. Fullscreen keeps a bare window.
    void applyStyle() {
        const LONG_PTR style = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        const LONG_PTR frame = WS_THICKFRAME | WS_MAXIMIZEBOX;
        LONG_PTR wanted = style | WS_MINIMIZEBOX | WS_SYSMENU;
        wanted = window_->visibility() == QWindow::FullScreen ? wanted & ~frame : wanted | frame;
        if (wanted == style) return;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, wanted);
        SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        studio::log::info("qml-window", std::format("window style=0x{:X} snap={}", static_cast<unsigned long long>(wanted), (wanted & WS_THICKFRAME) != 0));
    }

    // Nobody sees a virtual monitor: with a real one connected, the window goes there. Also
    // brings back a window left where no screen is any more.
    void leaveVirtualScreen(const char* why) {
        if (window_->visibility() == QWindow::FullScreen || IsIconic(hwnd_)) return;
        const HMONITOR at = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONULL);
        if (at && !isVirtual(at)) return;
        HMONITOR real = nullptr;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM out) -> BOOL {
            MONITORINFO info{sizeof(info)};
            if (isVirtual(m) || !GetMonitorInfoW(m, &info)) return TRUE;
            auto& found = *reinterpret_cast<HMONITOR*>(out);
            if (!found || (info.dwFlags & MONITORINFOF_PRIMARY)) found = m;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&real));
        MONITORINFO info{sizeof(info)};
        RECT r{};
        if (!real || !GetMonitorInfoW(real, &info) || !GetWindowRect(hwnd_, &r)) return;
        const bool zoomed = IsZoomed(hwnd_);
        if (zoomed) ShowWindow(hwnd_, SW_RESTORE);
        const LONG areaW = info.rcWork.right - info.rcWork.left, areaH = info.rcWork.bottom - info.rcWork.top;
        // The first move may rescale the window for the new screen; the second one centres it.
        for (int pass = 0; pass < 2; ++pass) {
            GetWindowRect(hwnd_, &r);
            const LONG w = std::min(r.right - r.left, areaW), h = std::min(r.bottom - r.top, areaH);
            SetWindowPos(hwnd_, nullptr, info.rcWork.left + (areaW - w) / 2, info.rcWork.top + (areaH - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (zoomed) ShowWindow(hwnd_, SW_MAXIMIZE);
        studio::log::info("qml-window", std::format("moved to a real screen ({})", why));
    }

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override {
        if (type != "windows_generic_MSG") return false;
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->hwnd != hwnd_) return false;
        switch (msg->message) {
        case WM_NCCALCSIZE: // the whole window is ours
            if (result) *result = 0;
            return true;
        case WM_NCPAINT:
            if (result) *result = 0;
            return true;
        case WM_NCACTIVATE: // -1: no frame is painted
            if (result) *result = DefWindowProcW(hwnd_, WM_NCACTIVATE, msg->wParam, -1);
            return true;
        case WM_WINDOWPOSCHANGED: {
            const bool arranged = arranged_ && arranged_(hwnd_);
            if (arranged != wasArranged_) {
                wasArranged_ = arranged;
                window_->setProperty("arranged", arranged);
                studio::log::info("ui-window", std::format("snapped={}", arranged));
            }
            return false;
        }
        case WM_DISPLAYCHANGE: // once Windows has finished moving things around
            QTimer::singleShot(1200, window_, [this] { leaveVirtualScreen("display change"); });
            return false;
        default: return false;
        }
    }

private:
    static bool isVirtual(HMONITOR monitor) {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) return false;
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i, device.cb = sizeof(device))
            if (!wcscmp(device.DeviceName, info.szDevice)) return wcsstr(device.DeviceString, L"Virtual Display") != nullptr;
        return false;
    }
    QQuickWindow* window_;
    HWND hwnd_;
    BOOL(WINAPI* arranged_)(HWND) = nullptr;
    bool wasArranged_ = false;
};
