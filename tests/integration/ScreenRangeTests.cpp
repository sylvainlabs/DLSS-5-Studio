// The HDR check and the preview of the screen dialog, on two small windows of this program kept
// under all others: one drawn in SDR, one in scRGB with highlights at 800 nits.
#include "studio/source/ScreenPreview.h"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>
using namespace studio;
using Microsoft::WRL::ComPtr;
int failures = 0;
void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what); if (!ok) ++failures; }
struct Window {
    HWND handle = nullptr; ComPtr<IDXGISwapChain1> chain; ComPtr<ID3D11DeviceContext> context; ComPtr<ID3D11RenderTargetView> view; float colour[4]{};
    Window(ID3D11Device* device, IDXGIFactory2* factory, bool hdr) {
        handle = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"StudioRange", L"range", WS_POPUP, 60, 60, 400, 240, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        SetWindowPos(handle, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        DXGI_SWAP_CHAIN_DESC1 d{}; d.Width = 400; d.Height = 240; d.Format = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 2; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        factory->CreateSwapChainForHwnd(device, handle, &d, nullptr, nullptr, &chain);
        ComPtr<IDXGISwapChain3> three;
        if (hdr && SUCCEEDED(chain.As(&three))) three->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
        ComPtr<ID3D11Texture2D> back; chain->GetBuffer(0, IID_PPV_ARGS(&back)); device->CreateRenderTargetView(back.Get(), nullptr, &view); device->GetImmediateContext(&context);
        const float level = hdr ? 10.f : 1.f; colour[0] = level; colour[1] = level * .5f; colour[3] = 1;
    }
    void draw() { context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr); context->ClearRenderTargetView(view.Get(), colour); chain->Present(1, 0); }
    ~Window() { DestroyWindow(handle); }
};
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"StudioRange"; RegisterClassW(&wc);
    ComPtr<IDXGIFactory2> factory; ComPtr<ID3D11Device> device;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr))) return 2;
    Window sdr(device.Get(), factory.Get(), false), hdr(device.Get(), factory.Get(), true);
    const auto pump = [&](const std::function<bool()>& done, DWORD limit) {
        const auto end = GetTickCount64() + limit; MSG m;
        while (GetTickCount64() < end && !done()) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); sdr.draw(); hdr.draw(); }
        return done();
    };
    pump([] { return false; }, 300);
    source::ScreenRange a{}, b{}, c{}; std::atomic<bool> ready = false;
    const HMONITOR monitor = MonitorFromWindow(sdr.handle, MONITOR_DEFAULTTONEAREST);
    std::thread worker([&] {
        c = source::detectScreenRange(true, uint64_t(monitor)); a = source::detectScreenRange(false, uint64_t(sdr.handle)); b = source::detectScreenRange(false, uint64_t(hdr.handle)); ready = true; });
    pump([&] { return ready.load(); }, 8000); worker.join();
    const bool on = c == source::ScreenRange::Hdr;
    std::printf("display hdr=%d\n", on);
    check(a == (on ? source::ScreenRange::Unknown : source::ScreenRange::Sdr), "an SDR window is not taken for HDR");
    check(b == (on ? source::ScreenRange::Hdr : source::ScreenRange::Sdr), "an HDR window is found on an HDR display");
    std::mutex lock; source::ScreenPreviewPicture last; int count = 0;
    source::ScreenPreview preview([&](source::ScreenPreviewPicture&& p) { std::lock_guard g(lock); last = std::move(p); ++count; });
    const auto shown = [&](HWND window, bool asHdr, unsigned left) {
        source::ScreenCaptureOptions o; o.target = uint64_t(window); o.hdrWindow = asHdr; o.left = left;
        preview.show(o); { std::lock_guard g(lock); count = 0; }
        return pump([&] { std::lock_guard g(lock); return count >= 3 && last.target == o.target && last.sourceWidth == 400 - left; }, 5000);
    };
    const auto middle = [&](int c) { std::lock_guard g(lock); return last.bgra.empty() ? -1 : int(last.bgra[(size_t(last.height / 2) * last.width + last.width / 2) * 4 + size_t(c)]); };
    check(shown(sdr.handle, false, 0), "preview of an SDR window");
    std::printf("sdr bgr=%d,%d,%d\n", middle(0), middle(1), middle(2));
    check(middle(2) >= 250 && middle(1) > 115 && middle(1) < 140 && middle(0) < 6, "its colours are right");
    check(shown(sdr.handle, false, 100), "the crop is applied");
    check(shown(hdr.handle, on, 0), "preview of an HDR window");
    std::printf("hdr bgr=%d,%d,%d\n", middle(0), middle(1), middle(2));
    check(middle(2) > 240, "its highlights are bright");
    ShowWindow(sdr.handle, SW_MINIMIZE);
    source::ScreenCaptureOptions o; o.target = uint64_t(sdr.handle); preview.show(o);
    check(pump([&] { std::lock_guard g(lock); return last.state == source::ScreenPreviewPicture::State::Minimized; }, 3000), "a minimised window says so");
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
