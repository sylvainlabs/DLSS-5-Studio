// WGC lifecycle adapted from robmikh/Win32CaptureSample SimpleCapture.cpp,
// commit 49fefe79fd9b11025f0b5eb91783a98888516070, MIT, (c) 2019 Robert Mikhayelyan.
// DLSS 5 Studio changes: polling latest frames, leased shared textures/fences, crop,
// timestamp contract, DXGI compatibility ingress and shared enhancement graph.
#include "studio/diagnostics/StutterMonitor.h"
#include "studio/source/CaptureLimit.h"
#include "studio/source/ProgramAudioTap.h"
#include "studio/source/ScreenCaptureSource.h"
#include "studio/source/ScreenPreview.h"
#include "studio/source/BorderlessWindow.h"
#include "studio/source/VirtualDesktop.h"
#include "studio/source/WindowRange.h"
#include "studio/Log.h"
#include <DirectXPackedVector.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <wrl/client.h>
#include <algorithm>
#include <vector>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <climits>
#include <format>
#include <sstream>
#include <mutex>
#include <thread>
#include <utility>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/buffer.h>
}

namespace studio::source {
using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::Graphics::Capture;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
namespace {
int64_t host100ns(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()/100;}
int64_t qpc100ns(){LARGE_INTEGER q{},f{};QueryPerformanceCounter(&q);QueryPerformanceFrequency(&f);return int64_t(static_cast<long double>(q.QuadPart)*10000000/f.QuadPart);}
void check(HRESULT hr,const char* op){if(FAILED(hr)){log::error("screen",std::format("{} hr=0x{:08X}",op,uint32_t(hr)));winrt::check_hresult(hr);}}
// WGC IGraphicsCaptureItemInterop::CreateForWindow (and CreateForMonitor on
// some shells) requires an STA thread; calling it from EngineController's MTA
// thread returns E_ACCESSDENIED (0x80070005). GraphicsCaptureItem is agile, so
// create it on a short-lived STA thread and pass an agile_ref back to MTA.
void createCaptureItemOnSta(HWND window,HMONITOR monitor,winrt::agile_ref<GraphicsCaptureItem>& outAgile,HRESULT& outHr){
    outAgile={};
    outHr=E_FAIL;
    std::thread sta([&]{
        try{
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            struct StaApartmentGuard {~StaApartmentGuard()noexcept{winrt::uninit_apartment();}} guard;
            {
                auto interop=winrt::get_activation_factory<GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
                GraphicsCaptureItem item{nullptr};
                if(window)outHr=interop->CreateForWindow(window,winrt::guid_of<GraphicsCaptureItem>(),winrt::put_abi(item));
                else outHr=interop->CreateForMonitor(monitor,winrt::guid_of<GraphicsCaptureItem>(),winrt::put_abi(item));
                if(SUCCEEDED(outHr)&&item)outAgile=winrt::make_agile(item);
                else if(SUCCEEDED(outHr))outHr=E_FAIL;
            }
        }catch(const winrt::hresult_error& e){
            outHr=e.code();
        }catch(...){
            outHr=E_FAIL;
        }
    });
    sta.join();
}
struct NativeHandle {HANDLE value=nullptr;~NativeHandle(){if(value)CloseHandle(value);}};
// A window on a hidden virtual desktop is still composed and captured, but many
// programs stop drawing while their desktop is not shown (Chromium browsers treat it
// as occluded), so a long pause is explained instead of looking like a hang.
constexpr wchar_t otherDesktopNotice[]=L"窗口在其他虚拟桌面上，暂时没有新画面：部分程序（如 Chrome、Edge）在所在桌面不显示时会暂停绘制";
constexpr int64_t otherDesktopQuiet100ns=20000000;
// The list is shared with the GUI thread, which excludes windows shown during a
// capture. This thread never calls a window function while holding the lock, so it
// can never wait on a GUI thread that waits on the lock.
std::mutex exclusionMutex;
unsigned exclusionUsers=0;
std::vector<std::pair<HWND,DWORD>> excludedWindows;
bool qtWindow(HWND w){wchar_t name[8]{};return GetClassNameW(w,name,8)>=2&&name[0]==L'Q'&&name[1]==L't';}
bool listed(HWND w){for(const auto& entry:excludedWindows)if(entry.first==w)return true;return false;}
bool exclude(HWND w,DWORD& previous){
    if(GetWindowDisplayAffinity(w,&previous)&&SetWindowDisplayAffinity(w,WDA_EXCLUDEFROMCAPTURE))return true;
    log::warn("screen",std::format("window exclusion failed hwnd={} error={}",uint64_t(w),GetLastError()));return false;
}
void excludeOwnWindows(){
    {std::lock_guard lock(exclusionMutex);if(exclusionUsers++!=0)return;}
    // Every visible window, and every Qt window even while hidden: the control
    // pill is shown just after the capture opens and was captured into the
    // picture. A window created later is excluded when it is shown.
    std::vector<HWND> own;
    EnumWindows([](HWND w,LPARAM list)->BOOL{
        DWORD pid=0;GetWindowThreadProcessId(w,&pid);
        if(pid==GetCurrentProcessId()&&(IsWindowVisible(w)||qtWindow(w)))reinterpret_cast<std::vector<HWND>*>(list)->push_back(w);
        return TRUE;
    },reinterpret_cast<LPARAM>(&own));
    size_t count=0;
    for(HWND w:own){
        DWORD previous=0;if(!exclude(w,previous))continue;
        std::lock_guard lock(exclusionMutex);
        if(!listed(w)){excludedWindows.emplace_back(w,previous);++count;}
    }
    log::info("screen",std::format("own windows excluded from capture: {} of {}",count,own.size()));
}
void restoreOwnWindows(){
    std::vector<std::pair<HWND,DWORD>> restore;
    {std::lock_guard lock(exclusionMutex);if(!exclusionUsers||--exclusionUsers)return;restore.swap(excludedWindows);}
    for(auto [window,affinity]:restore)if(IsWindow(window)&&!SetWindowDisplayAffinity(window,affinity))log::warn("screen","window exclusion restore failed");
}
struct Surface {
    ComPtr<ID3D11Texture2D> producer;
    ComPtr<ID3D12Resource> consumer;
    ComPtr<ID3D12Fence> fence;
    unsigned width=0,height=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
};
DXGI_RATIONAL monitorRate(HMONITOR monitor){
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(monitor,&mi))return {};
    // DisplayConfig retains fractional modes such as 60000/1001 Hz.
    for(unsigned attempt=0;attempt<3;++attempt){
        UINT32 pathCount=0,modeCount=0;
        if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS)break;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const auto result=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr);
        if(result==ERROR_INSUFFICIENT_BUFFER)continue;
        if(result!=ERROR_SUCCESS)break;
        for(UINT32 i=0;i<pathCount;++i){
            const auto& path=paths[i];DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
            name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;name.header.size=sizeof(name);
            name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
            if(DisplayConfigGetDeviceInfo(&name.header)!=ERROR_SUCCESS||wcscmp(name.viewGdiDeviceName,mi.szDevice))continue;
            const auto r=path.targetInfo.refreshRate;
            if(r.Denominator&&r.Numerator<=INT_MAX&&r.Denominator<=INT_MAX&&double(r.Numerator)/r.Denominator>1&&double(r.Numerator)/r.Denominator<=1000)
                return {r.Numerator,r.Denominator};
        }
        break;
    }
    DEVMODEW mode{};mode.dmSize=sizeof(mode);
    if(EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>1&&mode.dmDisplayFrequency<=1000)return {mode.dmDisplayFrequency,1};
    return {};
}
// Frame kept in the pool. Two dropped a composed frame whenever one engine pass ran late;
// Magpie (GPL-3.0, GraphicsCaptureFrameSource.cpp) uses four for the same reason.
constexpr int poolFrames=4;
struct Insets {unsigned left=0,top=0,right=0,bottom=0;bool operator==(const Insets&)const=default;};
// Distance from the captured image's edges to the window's client area. The captured area
// is the DWM extended frame bounds (approach after Magpie's CalcWindowCapturedFrameBounds).
// Empty when the two do not describe the same size (DPI-virtualised or changing window):
// a wrong crop would be worse than a visible title bar.
Insets clientInsets(HWND window,int width,int height){
    RECT frame{},client{};POINT origin{};
    if(FAILED(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame)))||
       !GetClientRect(window,&client)||!ClientToScreen(window,&origin))return {};
    const int fw=frame.right-frame.left,fh=frame.bottom-frame.top;
    if(std::abs(fw-width)>2||std::abs(fh-height)>2||client.right<16||client.bottom<16)return {};
    const int left=std::clamp(int(origin.x-frame.left),0,width),top=std::clamp(int(origin.y-frame.top),0,height);
    const int right=std::clamp(width-left-int(client.right),0,width),bottom=std::clamp(height-top-int(client.bottom),0,height);
    if(width-left-right<16||height-top-bottom<16)return {};
    return {unsigned(left),unsigned(top),unsigned(right),unsigned(bottom)};
}
// What identifies the captured program when it replaces its window (a game switching
// display mode, a launcher handing over to the game).
// `others`: the program's windows already open then. They are never taken instead: closing
// one browser window must not start showing another one.
struct WindowIdentity {std::wstring image,className;DWORD pid=0;std::vector<HWND> others;};
std::wstring processImage(DWORD pid){
    NativeHandle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid)};
    wchar_t path[1024]{};DWORD size=1024;
    return process.value&&QueryFullProcessImageNameW(process.value,0,path,&size)?std::wstring(path,size):std::wstring{};
}
WindowIdentity identify(HWND window){
    WindowIdentity id;wchar_t name[256]{};
    GetWindowThreadProcessId(window,&id.pid);id.image=processImage(id.pid);
    if(GetClassNameW(window,name,256)>0)id.className=name;
    struct Known {WindowIdentity& id;HWND self;} known{id,window};
    EnumWindows([](HWND w,LPARAM param)->BOOL{
        auto& k=*reinterpret_cast<Known*>(param);DWORD pid=0;
        if(w==k.self||!IsWindowVisible(w))return TRUE;
        GetWindowThreadProcessId(w,&pid);
        if(pid==k.id.pid||(!k.id.image.empty()&&processImage(pid)==k.id.image))k.id.others.push_back(w);
        return TRUE;
    },reinterpret_cast<LPARAM>(&known));
    return id;
}
HWND findReplacement(const WindowIdentity& wanted){
    struct Search {const WindowIdentity& wanted;HWND best=nullptr;int64_t score=0;} search{wanted};
    if(wanted.image.empty())return nullptr;
    EnumWindows([](HWND w,LPARAM param)->BOOL{
        auto& s=*reinterpret_cast<Search*>(param);RECT r{};DWORD cloaked=0;
        if(!IsWindowVisible(w)||IsIconic(w)||GetWindow(w,GW_OWNER)||!GetClientRect(w,&r)||r.right<320||r.bottom<200)return TRUE;
        DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));if(cloaked)return TRUE;
        DWORD pid=0;GetWindowThreadProcessId(w,&pid);
        if(std::ranges::find(s.wanted.others,w)!=s.wanted.others.end())return TRUE;
        if(pid==GetCurrentProcessId()||(pid!=s.wanted.pid&&processImage(pid)!=s.wanted.image))return TRUE;
        wchar_t name[256]{};GetClassNameW(w,name,256);
        // Same process, then same window class, then the largest client area.
        const int64_t score=int64_t(r.right)*r.bottom+(pid==s.wanted.pid?1LL<<40:0)+(s.wanted.className==name?1LL<<39:0);
        if(score>s.score){s.score=score;s.best=w;}
        return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    return search.best;
}
bool hdrMonitor(IDXGIFactory1* factory,HMONITOR monitor){
    if(!factory)return false;
    for(UINT a=0;;++a){ComPtr<IDXGIAdapter1> adapter;if(factory->EnumAdapters1(a,&adapter)==DXGI_ERROR_NOT_FOUND)break;
        for(UINT o=0;;++o){ComPtr<IDXGIOutput> output;if(adapter->EnumOutputs(o,&output)==DXGI_ERROR_NOT_FOUND)break;
            DXGI_OUTPUT_DESC d{};if(FAILED(output->GetDesc(&d))||d.Monitor!=monitor)continue;
            ComPtr<IDXGIOutput6> six;DXGI_OUTPUT_DESC1 one{};
            return SUCCEEDED(output.As(&six))&&SUCCEEDED(six->GetDesc1(&one))&&one.ColorSpace==DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }
    }return false;
}
}
void excludeWindowFromScreenCapture(void* handle){
    const auto window=static_cast<HWND>(handle);
    if(!window||(GetWindowLongPtrW(window,GWL_STYLE)&WS_CHILD))return;
    // GUI thread, on its own window: holding the lock across the call is safe here.
    std::lock_guard lock(exclusionMutex);
    if(!exclusionUsers||listed(window))return;
    DWORD previous=0;
    if(exclude(window,previous)){excludedWindows.emplace_back(window,previous);log::info("screen",std::format("late window excluded from capture hwnd={}",uint64_t(window)));}
}
namespace {
// SDR white of a monitor in scRGB units (1.0 = 80 nits); the slider's maximum if Windows does not say.
double sdrWhiteOf(HMONITOR monitor){
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);UINT32 pathCount=0,modeCount=0;
    if(!GetMonitorInfoW(monitor,&mi)||GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS)return 6;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr)!=ERROR_SUCCESS)return 6;
    for(UINT32 i=0;i<pathCount;++i){
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(name),paths[i].sourceInfo.adapterId,paths[i].sourceInfo.id};
        if(DisplayConfigGetDeviceInfo(&name.header)!=ERROR_SUCCESS||wcscmp(name.viewGdiDeviceName,mi.szDevice)!=0)continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};white.header={DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL,sizeof(white),paths[i].targetInfo.adapterId,paths[i].targetInfo.id};
        if(DisplayConfigGetDeviceInfo(&white.header)==ERROR_SUCCESS&&white.SDRWhiteLevel)return white.SDRWhiteLevel/1000.0;
    }
    return 6;
}
// A capture of its own next to the engine's: one picture now and then, read back to memory.
struct LightCapture {
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice wrapped{nullptr};
    GraphicsCaptureItem item{nullptr};Direct3D11CaptureFramePool pool{nullptr};GraphicsCaptureSession session{nullptr};
    winrt::Windows::Graphics::SizeInt32 size{};DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    ~LightCapture(){try{if(session)session.Close();if(pool)pool.Close();}catch(...){}}
    bool open(HWND window,HMONITOR monitor,bool hdr){
        winrt::agile_ref<GraphicsCaptureItem> agile;HRESULT hr=E_FAIL;createCaptureItemOnSta(window,monitor,agile,hr);
        if(FAILED(hr)||!agile.get())return false;
        item=agile.get();size=item.Size();format=hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_B8G8R8A8_UNORM;
        if(size.Width<1||size.Height<1)return false;
        ComPtr<IDXGIDevice> dxgi;winrt::com_ptr<IInspectable> inspectable;
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context),"light device");
        check(device.As(&dxgi),"light DXGI");check(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),inspectable.put()),"light WinRT device");
        wrapped=inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        pool=Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped,DirectXPixelFormat(format),2,size);
        session=pool.CreateCaptureSession(item);session.IsCursorCaptureEnabled(false);
        try{if(winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",L"IsBorderRequired")){
            GraphicsCaptureAccess::RequestAccessAsync(GraphicsCaptureAccessKind::Borderless).get();session.IsBorderRequired(false);}}catch(const winrt::hresult_error&){}
        session.StartCapture();return true;
    }
    // The newest picture, waiting a little for a fresh one: those in the pool are old.
    Direct3D11CaptureFrame latest(unsigned wait){
        Direct3D11CaptureFrame best{nullptr};const auto end=GetTickCount64()+wait;
        const auto take=[&]{bool any=false;while(auto next=pool.TryGetNextFrame()){if(best)best.Close();best=std::move(next);any=true;}return any;};
        take();while(GetTickCount64()<end){Sleep(8);if(take())break;}
        return best;
    }
    ComPtr<ID3D11Texture2D> texture(const Direct3D11CaptureFrame& frame){
        ComPtr<ID3D11Texture2D> t;
        check(frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>()->GetInterface(IID_PPV_ARGS(&t)),"light texture");return t;
    }
    bool hdrIn(ID3D11Texture2D* source,double white){
        D3D11_TEXTURE2D_DESC d{};source->GetDesc(&d);if(d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT)return false;
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.MiscFlags=0;ComPtr<ID3D11Texture2D> copy;
        check(device->CreateTexture2D(&d,nullptr,&copy),"range copy");context->CopyResource(copy.Get(),source);
        D3D11_MAPPED_SUBRESOURCE map{};check(context->Map(copy.Get(),0,D3D11_MAP_READ,0,&map),"range map");
        const UINT step=std::max(1u,UINT(std::sqrt(double(d.Width)*d.Height/150000.0)));std::vector<float> samples;
        for(UINT y=0;y<d.Height;y+=step){const auto row=reinterpret_cast<const DirectX::PackedVector::HALF*>(static_cast<const uint8_t*>(map.pData)+size_t(y)*map.RowPitch);
            for(UINT x=0;x<d.Width;x+=step)for(int c=0;c<4;++c)samples.push_back(DirectX::PackedVector::XMConvertHalfToFloat(row[size_t(x)*4+c]));}
        context->Unmap(copy.Get(),0);return showsHdr(samples.data(),samples.size()/4,white);
    }
    // The part of the picture in `box`, halved on the GPU until it is about 700 wide.
    // asHdr: shown as an HDR picture (203 nits is white); else the display's SDR white is.
    bool reduced(ID3D11Texture2D* source,D3D11_BOX box,bool asHdr,double white,ScreenPreviewPicture& out){
        const UINT w=box.right-box.left,h=box.bottom-box.top;D3D11_TEXTURE2D_DESC d{};source->GetDesc(&d);
        UINT level=0;while((w>>(level+1))>=700&&(h>>(level+1))>=2)++level;
        D3D11_TEXTURE2D_DESC m{};m.Width=w;m.Height=h;m.MipLevels=level+1;m.ArraySize=1;m.Format=d.Format;m.SampleDesc.Count=1;
        m.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;m.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ComPtr<ID3D11Texture2D> mips,copy;ComPtr<ID3D11ShaderResourceView> view;
        check(device->CreateTexture2D(&m,nullptr,&mips),"preview texture");check(device->CreateShaderResourceView(mips.Get(),nullptr,&view),"preview view");
        context->CopySubresourceRegion(mips.Get(),0,0,0,0,source,0,&box);if(level)context->GenerateMips(view.Get());
        m.Width=std::max(1u,w>>level);m.Height=std::max(1u,h>>level);m.MipLevels=1;m.BindFlags=0;m.MiscFlags=0;m.Usage=D3D11_USAGE_STAGING;m.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&m,nullptr,&copy),"preview copy");context->CopySubresourceRegion(copy.Get(),0,0,0,0,mips.Get(),level,nullptr);
        D3D11_MAPPED_SUBRESOURCE map{};check(context->Map(copy.Get(),0,D3D11_MAP_READ,0,&map),"preview map");
        out.width=m.Width;out.height=m.Height;out.sourceWidth=w;out.sourceHeight=h;out.bgra.resize(size_t(m.Width)*m.Height*4);
        static const auto curve=[]{std::array<uint8_t,4097> t{};for(int i=0;i<=4096;++i){const double v=i/4096.0;t[size_t(i)]=uint8_t(std::lround(255*(v<=.0031308?v*12.92:1.055*std::pow(v,1/2.4)-.055)));}return t;}();
        const float scale=float(asHdr?80.0/203.0:1.0/std::max(.1,white));
        const auto shade=[&](float v){v*=scale;if(asHdr&&v>.75f)v=.75f+.25f*(1.f-std::exp(-(v-.75f)/.25f));return curve[size_t(std::clamp(v,0.f,1.f)*4096.f)];};
        for(UINT y=0;y<m.Height;++y){const auto* row=static_cast<const uint8_t*>(map.pData)+size_t(y)*map.RowPitch;auto* to=out.bgra.data()+size_t(y)*m.Width*4;
            if(d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT){memcpy(to,row,size_t(m.Width)*4);for(UINT x=0;x<m.Width;++x)to[size_t(x)*4+3]=255;continue;}
            const auto* half=reinterpret_cast<const DirectX::PackedVector::HALF*>(row);
            for(UINT x=0;x<m.Width;++x)for(int c=0;c<4;++c)to[size_t(x)*4+(c==3?3:2-c)]=c==3?255:shade(DirectX::PackedVector::XMConvertHalfToFloat(half[size_t(x)*4+c]));}
        context->Unmap(copy.Get(),0);return true;
    }
};
bool windowShowsHdr(HWND window,double white){
    LightCapture capture;if(!capture.open(window,nullptr,true))return false;
    // Three looks: a game may be in a fade or draw its brightest part a moment later.
    for(int look=0;look<3;++look){
        if(auto frame=capture.latest(150)){const bool hdr=capture.hdrIn(capture.texture(frame).Get(),white);frame.Close();if(hdr)return true;}
    }
    return false;
}
}
struct ScreenPreview::Shared {
    std::mutex mutex;ScreenCaptureOptions wanted;bool any=false;std::atomic<bool> stop=false;
    std::function<void(ScreenPreviewPicture&&)> deliver;
};
namespace {
void previewLoop(const std::shared_ptr<ScreenPreview::Shared>& shared){
    std::unique_ptr<LightCapture> capture;ScreenCaptureOptions now;double white=1;bool hdrDisplay=false;ScreenRange range=ScreenRange::Unknown;
    HMONITOR display=nullptr;ULONGLONG displayChecked=0,rangeChecked=0;bool hidden=false;
    ScreenPreviewPicture::State told=ScreenPreviewPicture::State::Picture;
    struct Restore {bool& hidden;~Restore(){if(hidden)restoreOwnWindows();}} restore{hidden};
    const auto say=[&](ScreenPreviewPicture::State state){if(state==told)return;told=state;ScreenPreviewPicture p;p.state=state;p.target=now.target;p.range=range;shared->deliver(std::move(p));};
    while(!shared->stop){
        ScreenCaptureOptions next;bool any;{std::lock_guard lock(shared->mutex);next=shared->wanted;any=shared->any;}
        if(!any){Sleep(30);continue;}
        const auto time=GetTickCount64();
        if(next.kind!=now.kind||next.target!=now.target){capture.reset();display=nullptr;range=ScreenRange::Unknown;rangeChecked=0;told=ScreenPreviewPicture::State::Picture;}
        now=next;const bool monitor=now.kind==ScreenTargetKind::Monitor;const HWND window=monitor?nullptr:reinterpret_cast<HWND>(now.target);
        // DLSS 5 Studio's own windows would show the preview in the preview.
        if(monitor!=hidden){hidden=monitor;if(monitor)excludeOwnWindows();else restoreOwnWindows();}
        try{
            if(window&&!IsWindow(window)){capture.reset();say(ScreenPreviewPicture::State::Unavailable);Sleep(200);continue;}
            if(window&&IsIconic(window)){capture.reset();say(ScreenPreviewPicture::State::Minimized);Sleep(200);continue;}
            const HMONITOR on=monitor?reinterpret_cast<HMONITOR>(now.target):MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
            if(on!=display||time-displayChecked>3000){
                ComPtr<IDXGIFactory1> factory;const bool hdr=SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))&&hdrMonitor(factory.Get(),on);
                if(hdr!=hdrDisplay)capture.reset();
                hdrDisplay=hdr;display=on;displayChecked=time;white=hdr?sdrWhiteOf(on):1;
                if(!hdr)range=ScreenRange::Sdr;else if(monitor)range=ScreenRange::Hdr;else if(range==ScreenRange::Sdr)range=ScreenRange::Unknown;
            }
            if(!capture){capture=std::make_unique<LightCapture>();if(!capture->open(window,on,hdrDisplay)){capture.reset();say(ScreenPreviewPicture::State::Unavailable);Sleep(500);continue;}}
            if(auto frame=capture->latest(120)){
                const auto content=frame.ContentSize();
                if(content.Width!=capture->size.Width||content.Height!=capture->size.Height){
                    frame.Close();capture->size=content;if(content.Width>0&&content.Height>0)capture->pool.Recreate(capture->wrapped,DirectXPixelFormat(capture->format),2,content);continue;}
                auto texture=capture->texture(frame);
                if(range==ScreenRange::Unknown&&time-rangeChecked>1500){rangeChecked=time;if(capture->hdrIn(texture.Get(),white))range=ScreenRange::Hdr;}
                const Insets edge=now.clientArea&&window?clientInsets(window,content.Width,content.Height):Insets{};
                const unsigned l=now.left+edge.left,t=now.top+edge.top,r=now.right+edge.right,b=now.bottom+edge.bottom;
                ScreenPreviewPicture p;p.target=now.target;p.range=range;
                if(l+r+16<=unsigned(content.Width)&&t+b+16<=unsigned(content.Height)&&
                   capture->reduced(texture.Get(),D3D11_BOX{l,t,0,unsigned(content.Width)-r,unsigned(content.Height)-b,1},hdrDisplay&&(monitor||now.hdrWindow),white,p)){
                    p.state=told=ScreenPreviewPicture::State::Picture;if(!shared->stop)shared->deliver(std::move(p));
                }else say(ScreenPreviewPicture::State::Unavailable);
                frame.Close();
            }
            Sleep(90);
        }catch(const winrt::hresult_error& e){log::warn("screen",std::format("preview failed hr=0x{:08X}",uint32_t(e.code())));capture.reset();say(ScreenPreviewPicture::State::Unavailable);Sleep(500);}
        catch(const std::exception& e){log::warn("screen",std::format("preview failed: {}",e.what()));capture.reset();say(ScreenPreviewPicture::State::Unavailable);Sleep(500);}
    }
}
}
ScreenPreview::ScreenPreview(std::function<void(ScreenPreviewPicture&&)> deliver):shared_(std::make_shared<Shared>()){
    shared_->deliver=std::move(deliver);
    std::thread([shared=shared_]{
        try{winrt::init_apartment(winrt::apartment_type::multi_threaded);previewLoop(shared);}
        catch(...){log::warn("screen","preview stopped");}
    }).detach();
}
ScreenPreview::~ScreenPreview(){shared_->stop=true;}
void ScreenPreview::show(const ScreenCaptureOptions& options){std::lock_guard lock(shared_->mutex);shared_->wanted=options;shared_->any=true;}
ScreenRange detectScreenRange(bool monitor,uint64_t target){
    const auto window=monitor?nullptr:reinterpret_cast<HWND>(target);
    if(!monitor&&!IsWindow(window))return ScreenRange::Unknown;
    const HMONITOR display=monitor?reinterpret_cast<HMONITOR>(target):MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    ComPtr<IDXGIFactory1> factory;
    if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return ScreenRange::Unknown;
    if(!hdrMonitor(factory.Get(),display))return ScreenRange::Sdr;
    if(monitor)return ScreenRange::Hdr;
    if(IsIconic(window)||!GraphicsCaptureSession::IsSupported())return ScreenRange::Unknown;
    try{
        const double white=sdrWhiteOf(display);const bool hdr=windowShowsHdr(window,white);
        log::info("screen",std::format("range of target={} hdr={} sdrWhite={:.2f}",target,hdr,white));
        return hdr?ScreenRange::Hdr:ScreenRange::Unknown;
    }catch(const winrt::hresult_error& e){log::warn("screen",std::format("range check failed hr=0x{:08X}",uint32_t(e.code())));}
    catch(const std::exception& e){log::warn("screen",std::format("range check failed: {}",e.what()));}
    return ScreenRange::Unknown;
}
uint64_t displayAdapterLuid(void* handle){
    MONITORINFOEXW mi{};mi.cbSize=sizeof(mi);
    if(!handle||!GetMonitorInfoW(static_cast<HMONITOR>(handle),&mi))return 0;
    for(unsigned attempt=0;attempt<3;++attempt){
        UINT32 pathCount=0,modeCount=0;
        if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathCount,&modeCount)!=ERROR_SUCCESS)return 0;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const auto result=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathCount,paths.data(),&modeCount,modes.data(),nullptr);
        if(result==ERROR_INSUFFICIENT_BUFFER)continue;
        if(result!=ERROR_SUCCESS)return 0;
        for(UINT32 i=0;i<pathCount;++i){
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
            name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;name.header.size=sizeof(name);
            name.header.adapterId=paths[i].sourceInfo.adapterId;name.header.id=paths[i].sourceInfo.id;
            if(DisplayConfigGetDeviceInfo(&name.header)!=ERROR_SUCCESS||wcscmp(name.viewGdiDeviceName,mi.szDevice))continue;
            const auto& id=paths[i].sourceInfo.adapterId;
            return uint64_t(uint32_t(id.HighPart))<<32|id.LowPart;
        }
        return 0;
    }
    return 0;
}
std::wstring ScreenCaptureOptions::uri()const{
    return std::format(L"screen:{}:{}:{}:{}:{}:{}:{}:{}:{}",unsigned(kind),target,unsigned(method),fps,unsigned(cursor)|(borderless?2u:0u)|(clientArea?4u:0u)|(stripFrame?8u:0u)|(hdrWindow?16u:0u)|(centerWindow?32u:0u),left,top,right,bottom);
}
bool ScreenCaptureOptions::parse(const std::wstring& uri,ScreenCaptureOptions& out){
    if(!uri.starts_with(L"screen:"))return false;
    auto body=uri.substr(7);std::replace(body.begin(),body.end(),L':',L' ');
    std::wistringstream in(body);unsigned kind=0,method=0,cursor=0;ScreenCaptureOptions v;
    if(!(in>>kind>>v.target>>method>>v.fps>>cursor>>v.left>>v.top>>v.right>>v.bottom))return false;
    in>>std::ws;if(!in.eof()||kind>1||method>1||cursor>63||!v.target||v.fps>240||
        v.left>16384||v.top>16384||v.right>16384||v.bottom>16384||(!kind&&method))return false;
    v.kind=ScreenTargetKind(kind);v.method=ScreenCaptureMethod(method);v.cursor=(cursor&1)!=0;v.borderless=(cursor&2)!=0;v.clientArea=(cursor&4)!=0&&!kind;v.hdrWindow=(cursor&16)!=0&&!kind;v.centerWindow=(cursor&32)!=0&&!kind;v.stripFrame=(cursor&8)!=0&&!kind;out=v;return true;
}
std::vector<ScreenCaptureTarget> ScreenCaptureSource::targets(ScreenTargetKind kind){
    std::vector<ScreenCaptureTarget> result;
    if(kind==ScreenTargetKind::Window){
        struct Walk {std::vector<ScreenCaptureTarget>& list;vdesk::Lookup desktops;size_t other=0;
            // One display-path query per monitor, not per window.
            std::vector<std::pair<HMONITOR,uint64_t>> adapters;
            uint64_t adapter(HMONITOR monitor){
                for(const auto& [m,luid]:adapters)if(m==monitor)return luid;
                return adapters.emplace_back(monitor,displayAdapterLuid(monitor)).second;
            }
        } walk{result};
        EnumWindows([](HWND window,LPARAM param)->BOOL{
            auto& walk=*reinterpret_cast<Walk*>(param);
            DWORD pid=0;GetWindowThreadProcessId(window,&pid);
            if(pid==GetCurrentProcessId()||!IsWindowVisible(window)||GetWindow(window,GW_OWNER)||GetWindowTextLengthW(window)==0)return TRUE;
            // A cloaked window is not on screen and is left out, except one the shell
            // cloaked because it is on another virtual desktop: WGC still captures it.
            DWORD cloaked=0;DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
            vdesk::Placement desktop;if(cloaked&&!walk.desktops.otherDesktop(window,desktop))return TRUE;
            wchar_t title[1024]{};GetWindowTextW(window,title,1024);RECT r{};GetClientRect(window,&r);
            if(r.right<=0||r.bottom<=0)return TRUE;
            ScreenCaptureTarget target{ScreenTargetKind::Window,uint64_t(window),pid,title,unsigned(r.right),unsigned(r.bottom),0};
            target.otherDesktop=desktop.other;target.desktopNumber=desktop.number;target.desktopName=std::move(desktop.name);
            target.displayAdapter=walk.adapter(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST));
            if(desktop.other)++walk.other;
            walk.list.push_back(std::move(target));return TRUE;
        },reinterpret_cast<LPARAM>(&walk));
        // Windows on the shown desktop keep their Z order and come first (the default
        // pick stays one of them); each other desktop follows in Task View order.
        std::stable_sort(result.begin(),result.end(),[](const ScreenCaptureTarget& a,const ScreenCaptureTarget& b){
            return std::pair{a.otherDesktop,a.desktopNumber}<std::pair{b.otherDesktop,b.desktopNumber};
        });
        if(walk.other||!walk.desktops.available())
            log::info("screen",std::format("windows listed={} onOtherVirtualDesktops={} desktopManager={}",result.size(),walk.other,walk.desktops.available()));
    }else{
        EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM param)->BOOL{
            MONITORINFOEXW info{};info.cbSize=sizeof(info);if(!GetMonitorInfoW(monitor,&info))return TRUE;
            DEVMODEW mode{};mode.dmSize=sizeof(mode);EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode);
            auto& list=*reinterpret_cast<std::vector<ScreenCaptureTarget>*>(param);
            list.push_back({ScreenTargetKind::Monitor,uint64_t(monitor),0,std::format(L"{}  {} x {}  {} Hz",info.szDevice,mode.dmPelsWidth,mode.dmPelsHeight,mode.dmDisplayFrequency),mode.dmPelsWidth,mode.dmPelsHeight,mode.dmDisplayFrequency});
            list.back().displayAdapter=displayAdapterLuid(monitor);return TRUE;
        },reinterpret_cast<LPARAM>(&result));
    }return result;
}
struct ScreenCaptureSource::Impl {
    ScreenCaptureOptions options;SourceInfo info;ScreenCaptureMetrics metrics;
    ComPtr<ID3D11Device5> device;ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D12Device> consumer;ComPtr<ID3D11Fence> producerFence;ComPtr<ID3D12Fence> fence;
    ComPtr<IDXGIOutputDuplication> duplication;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice wrapped{nullptr};
    GraphicsCaptureItem item{nullptr};Direct3D11CaptureFramePool pool{nullptr};GraphicsCaptureSession session{nullptr};
    winrt::event_token arrivedToken{};
    HANDLE frameEvent=nullptr;
    winrt::Windows::Graphics::SizeInt32 poolSize{};
    // A window being resized reports a new content size on almost every frame.
    // Each new size used to recreate the pool and rebuild the whole effect graph
    // (about 0.6 s with NR + frame generation, audit 2026-10-15 B2), so the video
    // stood still for as long as the drag lasted. Frames keep the current size
    // (the new content clipped or padded) until the size has held for settle100ns.
    winrt::Windows::Graphics::SizeInt32 pendingSize{};
    int64_t pendingSince=0;
    int64_t resizedAt=0;
    bool resizeNeedsFrame=false,borderDisabled=false;
    static constexpr int64_t settle100ns=3000000;
    bool resizeSettled(winrt::Windows::Graphics::SizeInt32 size,int64_t now){
        if(size.Width!=pendingSize.Width||size.Height!=pendingSize.Height){pendingSize=size;pendingSince=now;}
        return now-pendingSince>=settle100ns;
    }
    void applyPendingSize(){
        poolSize=pendingSize;pendingSize={};pool.Recreate(wrapped,DirectXPixelFormat(format),poolFrames,poolSize);wasWaiting=true;updateInsets();
        resizedAt=host100ns();resizeNeedsFrame=true;
        log::info("screen",std::format("capture size {}x{} after resizing settled",poolSize.Width,poolSize.Height));
    }
    bool pictureWanted=false;
    int64_t pictureAskedAt=0;
    // Quiet for a while, and not asked again at once.
    bool mustAsk(int64_t now){
        if(!pictureWanted||now-lastFrameHost<settle100ns||now-pictureAskedAt<10000000)return false;
        pictureAskedAt=now;return true;
    }
    void recoverStaticResize(int64_t now){
        if(!(resizeNeedsFrame&&now-resizedAt>=settle100ns)&&!mustAsk(now))return;
        // Recreate discards pending frames and WGC need not issue another for a
        // static window. Restart this session once, after a grace period, to
        // obtain a real new-size frame. Never repaint the target or fabricate
        // pixels/timestamps; moving sources keep their existing session.
        resizeNeedsFrame=false;
        if(pool&&arrivedToken.value){pool.FrameArrived(arrivedToken);arrivedToken={};}
        session.Close();pool.Close();
        pool=Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped,DirectXPixelFormat(format),poolFrames,poolSize);
        if(frameEvent)arrivedToken=pool.FrameArrived([ev=frameEvent](auto&&,auto&&){SetEvent(ev);});
        session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(options.cursor);
        if(borderDisabled)session.IsBorderRequired(false);
        applyMinUpdateInterval();
        session.StartCapture();wasWaiting=true;
        log::info("screen","restarted WGC session for a picture of a still target");
    }
    // Client-area crop, recomputed when the window's size or frame style changes.
    Insets insets;
    void updateInsets(){
        const HWND window=reinterpret_cast<HWND>(options.target);
        const Insets next=options.clientArea&&options.kind==ScreenTargetKind::Window&&IsWindow(window)?clientInsets(window,poolSize.Width,poolSize.Height):Insets{};
        if(next==insets)return;
        insets=next;
        log::info("screen",std::format("client area insets={},{},{},{} of {}x{}",insets.left,insets.top,insets.right,insets.bottom,poolSize.Width,poolSize.Height));
    }
    unsigned cropLeft()const{return options.left+insets.left;}
    unsigned cropTop()const{return options.top+insets.top;}
    unsigned cropX()const{return options.left+options.right+insets.left+insets.right;}
    unsigned cropY()const{return options.top+options.bottom+insets.top+insets.bottom;}
    // The program's own title bar and frame, removed for the length of the capture.
    // Checked again once a second: games put it back on a display mode change. One that
    // keeps doing so is left alone and cropped instead.
    // Brightness for 日夜自动预设: 24 rows of the picture, four times a second, read back
    // only when the GPU is done with them. Taken before any effect, so the preset it
    // selects cannot feed back into the measurement.
    ComPtr<ID3D11Texture2D> lumaRows;
    bool lumaPending=false;
    uint64_t lumaNext=0;
    static constexpr UINT lumaRowCount=24;
    void sampleBrightness(ID3D11Texture2D* texture,unsigned x,unsigned y,unsigned w,unsigned h){
        D3D11_TEXTURE2D_DESC desc{};if(lumaRows)lumaRows->GetDesc(&desc);
        if(lumaPending){
            D3D11_MAPPED_SUBRESOURCE map{};
            if(FAILED(context->Map(lumaRows.Get(),0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&map)))return;
            double sum=0;unsigned count=0,black=0;
            for(UINT r=0;r<lumaRowCount;++r)for(UINT i=0;i<desc.Width;i+=8){
                double v=0;const auto* row=static_cast<const uint8_t*>(map.pData)+size_t(r)*map.RowPitch;
                if(desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT){
                    const auto* c=reinterpret_cast<const DirectX::PackedVector::HALF*>(row)+size_t(i)*4;
                    const double l=.2126*DirectX::PackedVector::XMConvertHalfToFloat(c[0])+.7152*DirectX::PackedVector::XMConvertHalfToFloat(c[1])+.0722*DirectX::PackedVector::XMConvertHalfToFloat(c[2]);
                    v=std::pow(std::clamp(l*80/203,0.0,1.0),1/2.2);
                }else{const auto* c=row+size_t(i)*4;v=(.0722*c[0]+.7152*c[1]+.2126*c[2])/255;}
                sum+=v;black+=v<.02;++count;
            }
            context->Unmap(lumaRows.Get(),0);lumaPending=false;
            // A black loading screen is not a night scene: the last value stays.
            if(count&&black<count*97/100)metrics.brightness=100*sum/count;
        }
        const auto now=GetTickCount64();
        if(now<lumaNext||w<8||h<lumaRowCount)return;
        lumaNext=now+250;
        if(!lumaRows||desc.Width!=w||desc.Format!=format){
            lumaRows.Reset();D3D11_TEXTURE2D_DESC wanted{w,lumaRowCount,1,1,format,{1,0},D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0};
            if(FAILED(device->CreateTexture2D(&wanted,nullptr,&lumaRows)))return;
        }
        for(UINT r=0;r<lumaRowCount;++r){
            const UINT line=y+(2*r+1)*h/(2*lumaRowCount);const D3D11_BOX box{x,line,0,x+w,line+1,1};
            context->CopySubresourceRegion(lumaRows.Get(),0,0,r,0,texture,0,&box);
        }
        lumaPending=true;
    }
    CaptureLimit limit;
    ProgramAudioTap sound;
    uint64_t overLimit=0;
    CenteredWindow centered;
    unsigned centerMoves=0;
    void centerWindow(HWND window){
        if(!options.centerWindow||centerMoves>=12||!centered.apply(window))return;
        ++centerMoves;log::info("screen",std::format("window centred on its monitor target={} times={}",uint64_t(window),centerMoves));
    }
    BorderlessWindow frameless;
    unsigned frameRemovals=0;
    void removeFrame(HWND window){
        if(!options.stripFrame||frameRemovals>=8||!frameless.apply(window))return;
        ++frameRemovals;
        log::info("screen",std::format("window frame removed target={} times={}",uint64_t(window),frameRemovals));
    }
    // Windows 11 rounds the corners of the captured image too. Restored on close.
    HWND squared=nullptr;
    void squareCorners(HWND window){
        const DWM_WINDOW_CORNER_PREFERENCE square=DWMWCP_DONOTROUND;
        if(options.clientArea&&SUCCEEDED(DwmSetWindowAttribute(window,DWMWA_WINDOW_CORNER_PREFERENCE,&square,sizeof(square))))squared=window;
    }
    void restoreCorners()noexcept{
        const DWM_WINDOW_CORNER_PREFERENCE normal=DWMWCP_DEFAULT;
        if(squared&&IsWindow(squared))DwmSetWindowAttribute(squared,DWMWA_WINDOW_CORNER_PREFERENCE,&normal,sizeof(normal));
        squared=nullptr;
    }
    // Backlog: a late engine pass leaves the next composed frame waiting. Showing both in
    // order avoids the visible skip; if the engine stays behind, go back to the newest
    // frame so the delay cannot grow.
    static constexpr unsigned backlogLimit=3;
    unsigned backlogRun=0;
    // The captured window was destroyed: look for the program's next window for a while.
    WindowIdentity identity;
    int64_t lostSince=0,nextSearch=0;
    static constexpr int64_t reattach100ns=150000000,searchEvery100ns=2500000;
    bool reattach(HWND window){
        winrt::agile_ref<GraphicsCaptureItem> agile;HRESULT hr=E_FAIL;
        createCaptureItemOnSta(window,nullptr,agile,hr);
        if(FAILED(hr)||!agile.get()){log::warn("screen",std::format("replacement window not capturable hr=0x{:08X}",uint32_t(hr)));return false;}
        if(pool&&arrivedToken.value){pool.FrameArrived(arrivedToken);arrivedToken={};}
        try{if(session)session.Close();}catch(...){}
        try{if(pool)pool.Close();}catch(...){}
        item=agile.get();options.target=uint64_t(window);identity=identify(window);targetPid=identity.pid;diagnostics::stutterMonitor().gameProcess=identity.pid;sound.start(targetPid);frameRemovals=0;centerMoves=0;centerWindow(window);removeFrame(window);
        poolSize=item.Size();pendingSize={};resizeNeedsFrame=false;backlogRun=0;
        squareCorners(window);updateInsets();
        pool=Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped,DirectXPixelFormat(format),poolFrames,poolSize);
        if(frameEvent)arrivedToken=pool.FrameArrived([ev=frameEvent](auto&&,auto&&){SetEvent(ev);});
        session=pool.CreateCaptureSession(item);session.IsCursorCaptureEnabled(options.cursor);
        if(borderDisabled)session.IsBorderRequired(false);
        applyMinUpdateInterval();session.StartCapture();
        wasWaiting=true;lostSince=0;lastColorCheck=0;message.clear();
        log::info("screen",std::format("reattached to replacement window target={} size={}x{}",options.target,poolSize.Width,poolSize.Height));
        return true;
    }
    std::array<std::shared_ptr<Surface>,6> slots;
    AVFrame* frame=nullptr;
    unsigned missed=0;uint64_t signal=0,sequence=0;int64_t lastPts=0,nextPts=0,clockOffset=0,lastColorCheck=0;
    DWORD targetPid=0;bool hdr=false,wasWaiting=false,exclusion=false;
    // The captured window is on a virtual desktop that is not shown (checked once a
    // second, without COM) and the host time of the last delivered frame.
    bool otherDesktop=false;int64_t lastFrameHost=0;
    // An output's color space changes only with the display configuration, which
    // invalidates the DXGI factory. Walking the outputs with a new factory every
    // second cost about 0.4 ms on the engine thread (one 20 ms spike, bench
    // 2026-10-27), so it is repeated only when the factory or the monitor changed.
    ComPtr<IDXGIFactory1> displayFactory;HMONITOR displayMonitor=nullptr;
    bool displayHdr(HMONITOR monitor,bool& value){
        if(displayFactory&&displayFactory->IsCurrent()&&monitor==displayMonitor)return false;
        displayFactory.Reset();displayMonitor=monitor;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&displayFactory))))displayFactory.Reset();
        value=hdrMonitor(displayFactory.Get(),monitor)&&(options.kind==ScreenTargetKind::Monitor||options.hdrWindow);return true;
    }
    std::wstring message;DXGI_FORMAT format=DXGI_FORMAT_B8G8R8A8_UNORM;
    ~Impl(){av_frame_free(&frame);}
    // The GPU that drives the target's display against the one DLSS 5 Studio processes on
    // (issue #107, two-GPU setups). When they differ, Windows copies every captured
    // frame between the two; recorded when the capture opens and when the target
    // moves to a display driven by another adapter. Only the display-path query
    // (about 0.1 ms) runs, and only when the monitor changed.
    HMONITOR pathMonitor=nullptr;uint64_t displayAdapter=~0ull;
    void logGpuPath(HMONITOR monitor){
        if(!consumer||monitor==pathMonitor)return;
        pathMonitor=monitor;
        const auto display=displayAdapterLuid(monitor);
        if(display==displayAdapter)return;
        displayAdapter=display;
        const auto own=consumer->GetAdapterLuid();
        const uint64_t processing=uint64_t(uint32_t(own.HighPart))<<32|own.LowPart;
        ComPtr<IDXGIFactory4> names;
        const auto name=[&](uint64_t luid){
            ComPtr<IDXGIAdapter1> adapter;DXGI_ADAPTER_DESC1 d{};
            if(!luid||!names||FAILED(names->EnumAdapterByLuid(LUID{DWORD(luid&0xFFFFFFFFu),LONG(luid>>32)},IID_PPV_ARGS(&adapter)))||FAILED(adapter->GetDesc1(&d)))return std::string("unknown");
            return winrt::to_string(std::wstring_view(d.Description));
        };
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&names))))names.Reset();
        const bool cross=display&&display!=processing;
        (cross?log::warn:log::info)("screen",std::format("gpu path display adapter={} luid={:016X} processing adapter={} luid={:016X} crossGpu={}{}",
            name(display),display,name(processing),processing,display?(cross?"true":"false"):"unknown",
            cross?" (Windows copies every captured frame between the two GPUs; a display connected to the processing GPU avoids the copy)":""));
    }
    int64_t interval()const{return 10000000LL*info.nominalRateDen/info.nominalRateNum;}
    void updateRate(HMONITOR monitor){
        auto rate=options.fps?DXGI_RATIONAL{options.fps,1}:monitorRate(monitor);
        if(!rate.Numerator||!rate.Denominator){
            if(info.nominalRateNum)return; // Retain the last known rate on a transient query failure.
            rate={60,1};log::warn("screen","display refresh query failed; using 60 FPS limit");
        }
        if(info.nominalRateNum==int(rate.Numerator)&&info.nominalRateDen==int(rate.Denominator))return;
        info.nominalRateNum=int(rate.Numerator);info.nominalRateDen=int(rate.Denominator);
        info.averageFps=double(rate.Numerator)/rate.Denominator;nextPts=0;
        if(sequence)wasWaiting=true;
        log::info("screen-rate",std::format("followDisplay={} limit={}/{} ({:.3f} Hz) monitor={}",options.fps==0,rate.Numerator,rate.Denominator,info.averageFps,uint64_t(monitor)));
        applyMinUpdateInterval();
    }
    // WGC's default MinUpdateInterval (16 ms on Windows 11 24H2) skips a frame that
    // composes sooner than that after the last one: a 60 FPS window on a 165 Hz
    // display arrived at 55 FPS (every third refresh) and no limit above 60 was
    // reachable. On any refresh grid, composed frames of a source at or below the
    // limit are at least half a limit interval apart, so ask for that less 1 ms of
    // timestamp jitter; the deadline accumulator in read() still enforces the limit.
    void applyMinUpdateInterval(){
        if(!session||!info.nominalRateNum)return;
        try{
            if(!winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",L"MinUpdateInterval"))return;
            const int64_t value=std::max<int64_t>(10000,interval()/2-10000);
            const auto previous=session.MinUpdateInterval().count();
            if(previous==value)return;
            session.MinUpdateInterval(winrt::Windows::Foundation::TimeSpan{value});
            log::info("screen-rate",std::format("WGC minUpdateInterval={:.3f} ms (was {:.3f} ms)",value/1e4,previous/1e4));
        }catch(const winrt::hresult_error& e){
            log::warn("screen-rate",std::format("WGC minUpdateInterval kept hr=0x{:08X}",uint32_t(e.code())));
        }
    }
    void color(){
        auto& c=info.color;c={};c.pixelFormat=hdr?pipeline::SourcePixelFormat::Rgba16F:pipeline::SourcePixelFormat::Bgra8;
        c.range=pipeline::ColorRange::Full;c.matrix=pipeline::YuvMatrix::BT709;
        c.transfer=hdr?pipeline::TransferFunction::Linear:pipeline::TransferFunction::SRGB;
        c.primaries=pipeline::ColorPrimaries::BT709;c.scRgb=hdr;
    }
    std::shared_ptr<Surface> acquire(unsigned width,unsigned height){
        for(auto& slot:slots){if(slot&&slot.use_count()!=1)continue;
            if(!slot||slot->width!=width||slot->height!=height||slot->format!=format){
                auto next=std::make_shared<Surface>();next->width=width;next->height=height;next->format=format;next->fence=fence;
                D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=height;td.MipLevels=td.ArraySize=1;td.Format=format;td.SampleDesc.Count=1;
                td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;td.MiscFlags=D3D11_RESOURCE_MISC_SHARED_NTHANDLE|D3D11_RESOURCE_MISC_SHARED;
                check(device->CreateTexture2D(&td,nullptr,&next->producer),"Create shared texture");
                ComPtr<IDXGIResource1> resource;check(next->producer.As(&resource),"shared IDXGIResource1");NativeHandle handle;
                check(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,nullptr,&handle.value),"texture NT handle");
                check(consumer->OpenSharedHandle(handle.value,IID_PPV_ARGS(&next->consumer)),"Open texture D3D12");slot=std::move(next);
            }return slot;
        }return {};
    }
    // Windows 11 lets a desktop app turn the yellow capture border off after asking
    // for borderless access (granted without a prompt outside the app store). Older
    // systems keep the border; the capture itself is unaffected either way.
    void dropBorder(){
        try{
            if(!winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",L"IsBorderRequired")){
                log::info("screen","capture border: kept (this Windows has no IsBorderRequired)");return;
            }
            const auto access=GraphicsCaptureAccess::RequestAccessAsync(GraphicsCaptureAccessKind::Borderless).get();
            session.IsBorderRequired(false);
            borderDisabled=!session.IsBorderRequired();
            log::info("screen",std::format("capture border: off access={} required={}",int(access),session.IsBorderRequired()));
        }catch(const winrt::hresult_error& e){
            log::warn("screen",std::format("capture border kept hr=0x{:08X} {}",uint32_t(e.code()),winrt::to_string(e.message())));
        }
    }
    void startDuplication(){
        ComPtr<IDXGIDevice> dxgi;check(device.As(&dxgi),"DXGI device");ComPtr<IDXGIAdapter> adapter;check(dxgi->GetAdapter(&adapter),"adapter");
        for(UINT i=0;;++i){ComPtr<IDXGIOutput> output;const auto hr=adapter->EnumOutputs(i,&output);if(hr==DXGI_ERROR_NOT_FOUND)break;check(hr,"EnumOutputs");
            DXGI_OUTPUT_DESC d{};check(output->GetDesc(&d),"output description");if(uint64_t(d.Monitor)!=options.target)continue;
            if(d.Rotation!=DXGI_MODE_ROTATION_IDENTITY)throw winrt::hresult_error(E_NOTIMPL,L"旋转显示器请使用 Windows 采集方式");
            ComPtr<IDXGIOutput5> five;check(output.As(&five),"IDXGIOutput5");
            const DXGI_FORMAT formats[]={format};check(five->DuplicateOutput1(device.Get(),0,1,formats,&duplication),"DuplicateOutput1");return;
        }throw winrt::hresult_error(DXGI_ERROR_NOT_FOUND,L"兼容方式要求显示器连接在处理显卡上；请选择 Windows 采集");
    }
};
ScreenCaptureSource::ScreenCaptureSource():p_(std::make_unique<Impl>()){}
ScreenCaptureSource::~ScreenCaptureSource(){close();}
bool ScreenCaptureSource::open(const SourceOpenDesc& desc){
    close();p_=std::make_unique<Impl>();auto& p=*p_;
    try{
        if(!ScreenCaptureOptions::parse(desc.path,p.options)||!desc.d3d12Device)throw winrt::hresult_error(E_INVALIDARG,L"屏幕采集参数无效");
        const auto& o=p.options;HWND window=o.kind==ScreenTargetKind::Window?reinterpret_cast<HWND>(o.target):nullptr;
        if(window){GetWindowThreadProcessId(window,&p.targetPid);if(!IsWindow(window)||p.targetPid==GetCurrentProcessId())throw winrt::hresult_error(E_INVALIDARG,L"窗口已关闭或属于 DLSS 5 Studio");}
        HMONITOR monitor=window?MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST):reinterpret_cast<HMONITOR>(o.target);
        p.otherDesktop=window&&vdesk::shellCloaked(window);
        if(p.otherDesktop)log::info("screen","target window is on another virtual desktop; WGC captures it while that desktop is hidden");
        p.displayHdr(monitor,p.hdr);p.format=p.hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_B8G8R8A8_UNORM;
        p.consumer=static_cast<ID3D12Device*>(desc.d3d12Device);
        p.logGpuPath(monitor);
        ComPtr<IDXGIFactory4> factory;check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"factory");ComPtr<IDXGIAdapter> adapter;
        check(factory->EnumAdapterByLuid(p.consumer->GetAdapterLuid(),IID_PPV_ARGS(&adapter)),"processing adapter");
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
        check(D3D11CreateDevice(adapter.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context),"D3D11CreateDevice");
        check(device.As(&p.device),"D3D11 device5");check(context.As(&p.context),"D3D11 context4");
        check(p.device->CreateFence(0,D3D11_FENCE_FLAG_SHARED,IID_PPV_ARGS(&p.producerFence)),"producer fence");NativeHandle handle;
        check(p.producerFence->CreateSharedHandle(nullptr,GENERIC_ALL,nullptr,&handle.value),"fence NT handle");
        check(p.consumer->OpenSharedHandle(handle.value,IID_PPV_ARGS(&p.fence)),"Open fence D3D12");
        if(o.kind==ScreenTargetKind::Monitor){excludeOwnWindows();p.exclusion=true;}
        if(o.method==ScreenCaptureMethod::Duplication){
            if(o.cursor)throw winrt::hresult_error(E_NOTIMPL,L"兼容方式请关闭鼠标指针，或改用 Windows 采集");
            p.startDuplication();DXGI_OUTDUPL_DESC d{};p.duplication->GetDesc(&d);p.poolSize={int(d.ModeDesc.Width),int(d.ModeDesc.Height)};
        }else{
            if(!GraphicsCaptureSession::IsSupported())throw winrt::hresult_error(E_NOTIMPL,L"系统不支持 Windows Graphics Capture");
            winrt::agile_ref<GraphicsCaptureItem> agileItem;
            HRESULT createHr=E_FAIL;
            createCaptureItemOnSta(window,monitor,agileItem,createHr);
            if(FAILED(createHr)){
                const char* op=window?"CreateForWindow":"CreateForMonitor";
                if(window&&createHr==E_ACCESSDENIED){
                    log::error("screen",std::format("{} hr=0x{:08X} (STA; target window may be elevated/UIPI-blocked or DRM/protected)",op,uint32_t(createHr)));
                    throw winrt::hresult_error(createHr,L"无法采集此窗口：目标窗口可能以管理员权限运行（请尝试以管理员身份运行 DLSS 5 Studio），或启用了防截屏 / DRM 保护");
                }
                check(createHr,op);
            }
            // Where the item is not agile it is gone with the short-lived thread (0x800401FD): made here then.
            try{p.item=agileItem.get();if(p.item)(void)p.item.Size();}
            catch(const winrt::hresult_error& e){
                log::warn("screen",std::format("capture item lost with its thread hr=0x{:08X}, made on this thread",uint32_t(e.code())));p.item=nullptr;
                auto interop=winrt::get_activation_factory<GraphicsCaptureItem,IGraphicsCaptureItemInterop>();
                check(window?interop->CreateForWindow(window,winrt::guid_of<GraphicsCaptureItem>(),winrt::put_abi(p.item)):
                    interop->CreateForMonitor(monitor,winrt::guid_of<GraphicsCaptureItem>(),winrt::put_abi(p.item)),window?"CreateForWindow":"CreateForMonitor");
            }
            if(!p.item)check(E_FAIL,window?"CreateForWindow":"CreateForMonitor");
            ComPtr<IDXGIDevice> dxgi;check(device.As(&dxgi),"DXGI device");winrt::com_ptr<IInspectable> inspectable;
            check(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(),inspectable.put()),"WinRT device");p.wrapped=inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
            p.poolSize=p.item.Size();p.pool=Direct3D11CaptureFramePool::CreateFreeThreaded(p.wrapped,DirectXPixelFormat(p.format),poolFrames,p.poolSize);
            if(window){p.identity=identify(window);p.centerWindow(window);p.removeFrame(window);p.squareCorners(window);p.updateInsets();}
            p.frameEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            if(p.frameEvent)p.arrivedToken=p.pool.FrameArrived([ev=p.frameEvent](auto&&,auto&&){SetEvent(ev);});
            p.session=p.pool.CreateCaptureSession(p.item);p.session.IsCursorCaptureEnabled(o.cursor);
            if(o.borderless||o.kind==ScreenTargetKind::Monitor)p.dropBorder();
            p.updateRate(monitor);p.applyMinUpdateInterval();
            p.session.StartCapture();
        }
        if(p.poolSize.Width<=int(p.cropX())||p.poolSize.Height<=int(p.cropY()))throw winrt::hresult_error(E_INVALIDARG,L"裁剪范围超出画面");
        p.info.opened=true;p.info.kind=pipeline::SourceKind::ScreenCapture;p.info.width=p.poolSize.Width-p.cropX();p.info.height=p.poolSize.Height-p.cropY();p.info.displayAspect=double(p.info.width)/p.info.height;
        p.updateRate(monitor);p.info.hardwareDecodeActive=true;
        p.info.videoDecodePath=o.method==ScreenCaptureMethod::Wgc?"WGC shared GPU":"DXGI duplication shared GPU";
        p.info.containerName="screen";p.info.videoCodecName="GPU RGB";p.info.videoPixelFormatName=p.hdr?"scRGB FP16":"BGRA8 sRGB";p.color();
        // Who is captured, from the first picture on: the limiter and the stutter analysis ask for it.
        diagnostics::stutterMonitor().gameProcess=p.targetPid;
        p.sound.start(p.targetPid);
        p.clockOffset=host100ns()-qpc100ns();p.lastFrameHost=host100ns();p.frame=av_frame_alloc();if(!p.frame)throw std::bad_alloc();
        log::info("screen",std::format("opened method={} target={} size={}x{} hdr={} fpsLimit={:.3f} followDisplay={} cursor={} borderless={} otherVirtualDesktop={} pool=6 cpuReadback=0 audioCapture=while-recording",unsigned(o.method),o.target,p.info.width,p.info.height,p.hdr,p.info.averageFps,o.fps==0,o.cursor,o.borderless||o.kind==ScreenTargetKind::Monitor,p.otherDesktop));
        return true;
    }catch(const winrt::hresult_error& e){p.message=std::format(L"屏幕采集失败 0x{:08X}：{}",uint32_t(e.code()),e.message().c_str());log::error("screen",winrt::to_string(p.message));}
    catch(const std::exception& e){p.message=L"屏幕采集资源分配失败";log::error("screen",e.what());}
    auto error=p.message;close();p.message=error;return false;
}
SourceReadStatus ScreenCaptureSource::read(pipeline::FramePacket& packet,const AVFrame** output){
    auto& p=*p_;*output=nullptr;if(!p.info.opened)return SourceReadStatus::Error;
    try{
        HWND window=p.options.kind==ScreenTargetKind::Window?reinterpret_cast<HWND>(p.options.target):nullptr;
        if(window){DWORD pid=0;GetWindowThreadProcessId(window,&pid);if(!IsWindow(window)||pid!=p.targetPid){
                const auto t=host100ns();
                if(!p.lostSince){p.lostSince=t;p.nextSearch=0;p.wasWaiting=true;log::info("screen","captured window closed; looking for the program's next window");}
                if(t-p.lostSince>Impl::reattach100ns){p.message=L"采集窗口已关闭，请重新选择窗口";return SourceReadStatus::Error;}
                if(t>=p.nextSearch){p.nextSearch=t+Impl::searchEvery100ns;if(const HWND next=findReplacement(p.identity))try{p.reattach(next);}
                    catch(const winrt::hresult_error& e){p.targetPid=0;log::warn("screen",std::format("reattach failed hr=0x{:08X}; searching again",uint32_t(e.code())));}}
                if(p.lostSince)p.message=L"采集窗口已关闭，正在等待程序的新窗口";
                return SourceReadStatus::Waiting;
            }
            p.lostSince=0;
            if(IsIconic(window)){p.message=L"窗口已最小化，等待恢复";p.wasWaiting=true;return SourceReadStatus::Waiting;}}
        const auto now=host100ns();
        if(now-p.lastColorCheck>10000000){
            p.lastColorCheck=now;
            const auto monitor=window?MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST):reinterpret_cast<HMONITOR>(p.options.target);
            MONITORINFO mi{sizeof(mi)};
            if(!GetMonitorInfoW(monitor,&mi)){p.message=L"显示器已断开，请重新选择目标";return SourceReadStatus::Error;}
            if(window){
                // Switching virtual desktops (or moving the window to another one)
                // keeps the session; only the explanation for a quiet window changes.
                const bool other=vdesk::shellCloaked(window);
                if(other!=p.otherDesktop){p.otherDesktop=other;log::info("screen",std::format("target window virtual desktop shown={}",!other));}
                if(!other&&p.message==otherDesktopNotice)p.message.clear();
                if(!IsIconic(window)){p.removeFrame(window);p.centerWindow(window);}
                p.updateInsets(); // borderless/windowed switch at an unchanged size
            }
            if(!p.options.fps)p.updateRate(monitor);
            p.logGpuPath(monitor);
            bool hdr=p.hdr;
            if(p.displayHdr(monitor,hdr)&&hdr!=p.hdr){
                p.hdr=hdr;p.format=hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_B8G8R8A8_UNORM;p.color();p.wasWaiting=true;
                p.info.videoPixelFormatName=hdr?"scRGB FP16":"BGRA8 sRGB";
                if(p.duplication){p.duplication.Reset();p.startDuplication();}
                else p.pool.Recreate(p.wrapped,DirectXPixelFormat(p.format),poolFrames,p.poolSize);
                log::info("screen",std::format("source color changed scRgb={}",hdr));return SourceReadStatus::Waiting;
            }
        }
        ComPtr<ID3D11Texture2D> texture;Direct3D11CaptureFrame captured{nullptr};int64_t pts=0;
        struct FrameLease {Direct3D11CaptureFrame& frame;~FrameLease(){if(frame)try{frame.Close();}catch(...){}}} frameLease{captured};
        struct DupLease {IDXGIOutputDuplication* value=nullptr;~DupLease(){if(value)value->ReleaseFrame();}} lease;
        if(p.duplication){DXGI_OUTDUPL_FRAME_INFO fi{};ComPtr<IDXGIResource> resource;const auto hr=p.duplication->AcquireNextFrame(0,&fi,&resource);
            if(hr==DXGI_ERROR_WAIT_TIMEOUT){
                if(p.mustAsk(now)){p.duplication.Reset();p.startDuplication();p.wasWaiting=true;}
                return SourceReadStatus::Waiting;
            }
            if(hr==DXGI_ERROR_ACCESS_LOST){p.duplication.Reset();p.startDuplication();p.wasWaiting=true;return SourceReadStatus::Waiting;}
            check(hr,"AcquireNextFrame");lease.value=p.duplication.Get();check(resource.As(&texture),"duplication texture");
            if(!fi.LastPresentTime.QuadPart)return SourceReadStatus::Waiting;
            LARGE_INTEGER freq{};QueryPerformanceFrequency(&freq);pts=int64_t(static_cast<long double>(fi.LastPresentTime.QuadPart)*10000000/freq.QuadPart)+p.clockOffset;++p.metrics.received;
        }else{
            if(p.frameEvent)ResetEvent(p.frameEvent);
            const bool newestOnly=p.backlogRun>=Impl::backlogLimit;
            for(int i=0;i<poolFrames;++i){
                auto next=p.pool.TryGetNextFrame();if(!next){p.backlogRun=0;break;}
                ++p.metrics.received;
                if(captured){captured.Close();++p.metrics.dropped;++p.missed;}
                captured=std::move(next);
                // The rest stays queued: wake the engine again without waiting for a new frame.
                if(!newestOnly){++p.backlogRun;if(p.frameEvent)SetEvent(p.frameEvent);break;}
            }
            if(!captured){
                // Apply a settled size even when no further frame arrives.
                if(p.pendingSize.Width>0&&p.pendingSize.Height>0&&p.resizeSettled(p.pendingSize,now))p.applyPendingSize();
                else p.recoverStaticResize(now);
                if(p.otherDesktop&&p.message.empty()&&now-p.lastFrameHost>otherDesktopQuiet100ns)p.message=otherDesktopNotice;
                return SourceReadStatus::Waiting;
            }
            const auto size=captured.ContentSize();
            if(size.Width!=p.poolSize.Width||size.Height!=p.poolSize.Height){
                if(size.Width<=0||size.Height<=0){captured.Close();captured=nullptr;p.wasWaiting=true;return SourceReadStatus::Waiting;}
                if(p.resizeSettled(size,now)){captured.Close();captured=nullptr;p.applyPendingSize();return SourceReadStatus::Waiting;}
                // Still resizing: deliver this frame at the current size below.
            }else p.pendingSize={};
            p.resizeNeedsFrame=false;
            auto access=captured.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();check(access->GetInterface(IID_PPV_ARGS(&texture)),"capture surface");
            pts=captured.SystemRelativeTime().count()+p.clockOffset;
        }
        if(pts<=p.lastPts||!p.limit.take(pts,p.interval())){++p.metrics.dropped;++p.overLimit;return SourceReadStatus::Waiting;}
        D3D11_TEXTURE2D_DESC td{};texture->GetDesc(&td);
        if(td.Format!=p.format)throw winrt::hresult_error(E_UNEXPECTED,L"采集颜色格式发生变化，请重新连接");
        unsigned w=std::min(td.Width,unsigned(p.poolSize.Width)),h=std::min(td.Height,unsigned(p.poolSize.Height));
        if(w<=p.cropX()||h<=p.cropY()){p.message=L"窗口小于裁剪范围，等待尺寸恢复";p.wasWaiting=true;return SourceReadStatus::Waiting;}
        w-=p.cropX();h-=p.cropY();
        av_frame_unref(p.frame);auto slot=p.acquire(w,h);if(!slot){++p.metrics.dropped;++p.missed;return SourceReadStatus::Waiting;}
        p.sampleBrightness(texture.Get(),p.cropLeft(),p.cropTop(),w,h);
        D3D11_BOX box{p.cropLeft(),p.cropTop(),0,p.cropLeft()+w,p.cropTop()+h,1};p.context->CopySubresourceRegion(slot->producer.Get(),0,0,0,0,texture.Get(),0,&box);
        check(p.context->Signal(p.producerFence.Get(),++p.signal),"producer Signal");p.context->Flush();
        auto* owner=new std::shared_ptr<Surface>(slot);
        p.frame->buf[0]=av_buffer_create(reinterpret_cast<uint8_t*>(owner),sizeof(*owner),[](void*,uint8_t* bytes){delete reinterpret_cast<std::shared_ptr<Surface>*>(bytes);},nullptr,0);
        if(!p.frame->buf[0]){delete owner;throw std::bad_alloc();}
        p.frame->data[0]=reinterpret_cast<uint8_t*>(slot->producer.Get());p.frame->format=AV_PIX_FMT_D3D11;p.frame->width=int(w);p.frame->height=int(h);p.frame->pts=pts;
        packet={};packet.sequence=++p.sequence;p.pictureWanted=false;
        // No more than the limit allows: a 165 FPS program at a 60 limit runs at 60 for us.
        if(p.missed&&p.lastPts&&p.interval()>0)packet.missedBefore=std::min<unsigned>(p.missed,unsigned(std::max<int64_t>(0,(pts-p.lastPts+p.interval()/2)/p.interval()-1)));
        p.missed=0;packet.pts={pts,10000000};packet.duration=p.lastPts?pipeline::Rational{pts-p.lastPts,10000000}:pipeline::Rational{p.info.nominalRateDen,p.info.nominalRateNum};
        packet.sourceKind=pipeline::SourceKind::ScreenCapture;packet.colorInfo=p.info.color;
        packet.arrivalHost100ns=host100ns();packet.decodedHost100ns=packet.arrivalHost100ns;
        if(p.sequence==1)packet.flags|=uint32_t(pipeline::FrameFlagBits::Open);
        if(w!=p.info.width||h!=p.info.height){
            packet.flags|=uint32_t(pipeline::FrameFlagBits::Resize);
            p.info.width=w;p.info.height=h;p.info.displayAspect=double(w)/h;
        }
        // A game that hangs for a tenth of a second goes on with the same scene: marked as skipped
        // pictures, which keeps the history (EngineController, kRetainHistoryGapMs). Starting over
        // at each of them made a loaded machine hang again, and left no time to measure anything.
        if(const auto gap=p.lastPts?pts-p.lastPts:0;p.wasWaiting||gap>std::max<int64_t>(p.interval()*2,2500000))packet.flags|=uint32_t(pipeline::FrameFlagBits::Discontinuity);
        else if(gap>std::max<int64_t>(p.interval()*2,1000000))packet.flags|=uint32_t(pipeline::FrameFlagBits::Drop);
        packet.hardwareSurface={slot->consumer.Get(),0,p.fence.Get(),p.signal,w,h};
        p.lastPts=pts;p.wasWaiting=false;p.message.clear();p.lastFrameHost=packet.arrivalHost100ns;++p.metrics.delivered;
        // WGC's compositor timestamp can be ahead of the CPU callback. Keep
        // that signed delta in diagnostics, not in the ingress CPU duration.
        p.metrics.ageMs=double(packet.arrivalHost100ns-now)/10000;
        if(p.metrics.delivered==1||p.metrics.delivered%300==0)log::info("screen-timing",std::format("readCpuMs={:.3f} compositorToReadMs={:.3f} delivered={} received={} dropped={}",p.metrics.ageMs,double(packet.arrivalHost100ns-pts)/10000,p.metrics.delivered,p.metrics.received,p.metrics.dropped));
        *output=p.frame;return SourceReadStatus::Frame;
    }catch(const winrt::hresult_error& e){p.message=std::format(L"屏幕采集错误 0x{:08X}：{}",uint32_t(e.code()),e.message().c_str());log::error("screen",winrt::to_string(p.message));return SourceReadStatus::Error;}
    catch(const std::exception& e){p.message=L"屏幕采集资源分配失败";log::error("screen",e.what());return SourceReadStatus::Error;}
}
void ScreenCaptureSource::close()noexcept{
    if(!p_)return;
    p_->sound.stop();
    try{if(p_->pool&&p_->arrivedToken.value){p_->pool.FrameArrived(p_->arrivedToken);p_->arrivedToken={};}}catch(...){}
    try{if(p_->session)p_->session.Close();}catch(...){}
    try{if(p_->pool)p_->pool.Close();}catch(...){}
    if(p_->frameEvent){CloseHandle(p_->frameEvent);p_->frameEvent=nullptr;}
    p_->restoreCorners();p_->frameless.restore();p_->centered.restore();
    p_->session=nullptr;p_->pool=nullptr;p_->item=nullptr;p_->wrapped=nullptr;p_->duplication.Reset();
    if(p_->exclusion){restoreOwnWindows();p_->exclusion=false;}
    av_frame_free(&p_->frame);p_->slots={};p_->fence.Reset();p_->producerFence.Reset();p_->context.Reset();p_->device.Reset();p_->consumer.Reset();p_->info.opened=false;
}
const SourceInfo& ScreenCaptureSource::info()const{return p_->info;}
std::wstring ScreenCaptureSource::status()const{return p_->message;}
ScreenCaptureMetrics ScreenCaptureSource::metrics()const{return p_->metrics;}
void ScreenCaptureSource::pictureShown(int64_t delay){if(p_)p_->sound.pictureShown(delay);}
void ScreenCaptureSource::requestPicture(){if(p_)p_->pictureWanted=true;}
void* ScreenCaptureSource::frameEvent()const{return p_?p_->frameEvent:nullptr;}
}
