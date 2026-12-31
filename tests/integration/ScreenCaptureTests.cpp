#include <audioclient.h>
#include <mmdeviceapi.h>
#include "studio/source/ScreenCaptureSource.h"
#include "studio/source/VirtualDesktop.h"
#include "studio/diagnostics/StutterMonitor.h"
#include "studio/gfx/D3D12DeviceContext.h"
#include "studio/gfx/CommandSlotRing.h"
#include "studio/pipeline/EnhanceGraph.h"
#include "studio/sink/ImageExportSink.h"
#include "studio/engine/EngineController.h"
#include <windows.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <dxgi1_6.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <thread>
extern "C" {
#include <libavutil/frame.h>
}
using namespace studio;
namespace {
int failures=0;
GUID homeDesktop{};
// The test pattern moves itself: Windows only lets a process move its own windows.
// WM_APP+3 goes to another virtual desktop, WM_APP+4 back; both return 1 on success.
LRESULT moveDesktop(HWND w,bool away){
    constexpr CLSID managerClass{0xaa509086,0x5ca9,0x4c25,{0x8f,0x95,0x58,0x9d,0x3c,0x07,0xb4,0x8a}}; // CLSID_VirtualDesktopManager
    Microsoft::WRL::ComPtr<IVirtualDesktopManager> manager;
    if(FAILED(CoCreateInstance(managerClass,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&manager))))return 0;
    if(!away)return SUCCEEDED(manager->MoveWindowToDesktop(w,homeDesktop));
    if(FAILED(manager->GetWindowDesktopId(w,&homeDesktop)))return 0;
    for(const auto& desktop:source::vdesk::desktops())
        if(desktop.id!=homeDesktop&&SUCCEEDED(manager->MoveWindowToDesktop(w,desktop.id)))return 1;
    return 0;
}
void check(bool pass,const char* name){std::cout<<"SCREEN "<<name<<" pass="<<pass<<std::endl;failures+=!pass;}
void pump(){MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
LRESULT CALLBACK pattern(HWND w,UINT m,WPARAM wp,LPARAM lp){
    if(m==WM_TIMER){InvalidateRect(w,nullptr,FALSE);return 0;}
    if(m==WM_APP+1){KillTimer(w,1);return 0;}
    if(m==WM_APP+2){SetTimer(w,1,16,nullptr);return 0;}
    if(m==WM_APP+3||m==WM_APP+4)return moveDesktop(w,m==WM_APP+3);
    if(m==WM_PAINT){PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);
        const COLORREF colors[]={RGB(225,30,45),RGB(20,210,70),RGB(25,60,225)};
        for(int i=0;i<3;++i){RECT band{r.right*i/3,0,r.right*(i+1)/3,r.bottom};auto brush=CreateSolidBrush(colors[i]);FillRect(dc,&band,brush);DeleteObject(brush);}
        RECT moving{int(GetTickCount64()/10%std::max(1L,r.right-24)),8,0,32};moving.right=moving.left+24;FillRect(dc,&moving,HBRUSH(GetStockObject(WHITE_BRUSH)));EndPaint(w,&ps);return 0;}
    if(m==WM_CLOSE){DestroyWindow(w);return 0;}if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProcW(w,m,wp,lp);
}
bool next(source::ScreenCaptureSource& source,pipeline::FramePacket& p,const AVFrame** f,unsigned timeout=3000){
    const auto end=GetTickCount64()+timeout;while(GetTickCount64()<end){auto status=source.read(p,f);if(status==source::SourceReadStatus::Frame)return true;if(status==source::SourceReadStatus::Error){std::wcerr<<source.status()<<std::endl;return false;}pump();Sleep(2);}return false;
}
bool content(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,source::ScreenCaptureSource& source,pipeline::FramePacket& p,const AVFrame* f){
    pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc gd;gd.sourceWidth=gd.workWidth=f->width;gd.sourceHeight=gd.workHeight=f->height;gd.rgbInput=true;gd.noFeatures=true;gd.enableNr=gd.enableSr=gd.enableFg=false;gd.hdrInput=p.colorInfo.isHdrPath();
    pipeline::EnhanceGraph::FrameOutputs out;sink::RgbaImage image;
    bool ok=graph.initialize(gd)&&graph.createViews()&&graph.process(f,double(p.pts.to100ns())/10000,true,out,1,&p.colorInfo, &p.hardwareSurface);
    if(ok)ok=sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),image);
    if(ok){const unsigned y=image.height/2;for(unsigned i=0;i<3;++i){unsigned x=image.width*(2*i+1)/6;auto* pixel=&image.pixels[(size_t(y)*image.width+x)*4];std::cout<<"PIXEL "<<i<<" "<<int(pixel[0])<<","<<int(pixel[1])<<","<<int(pixel[2])<<std::endl;ok&=pixel[i]>160&&pixel[(i+1)%3]<110&&pixel[(i+2)%3]<110;}}
    out={};ring.drainQueue();graph.shutdown();return ok;
}
}
int xessResize(HWND target,unsigned multiplier,bool resizeTarget,unsigned seconds=45){
    using Clock=std::chrono::steady_clock;
    HWND host=CreateWindowW(L"STATIC",L"DLSS 5 Studio XeSS capture regression",WS_OVERLAPPEDWINDOW|WS_VISIBLE,900,40,640,400,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    SetWindowDisplayAffinity(host,WDA_EXCLUDEFROMCAPTURE);
    engine::EngineController controller;engine::PlayerOptions settings;
    settings.nr=settings.sr=false;settings.fg=true;settings.fgMultiplier=multiplier;settings.settings.frameGenerationBackend=engine::FrameGenerationBackend::XeSS;
    source::ScreenCaptureOptions options;options.target=uint64_t(target);options.fps=60;options.cursor=false;
    controller.open(host,options.uri(),settings);
    const auto end=Clock::now()+std::chrono::seconds(resizeTarget?100:seconds);
    auto lastProgress=Clock::now(),lastReport=Clock::now();uint64_t lastFrames=0;unsigned dimensions=0,lastW=0,lastH=0,phase=0;bool ok=true;
    const SIZE sizes[]={{800,451},{1280,720},{800,450},{1280,721},{960,540},{800,451}};
    auto nextResize=Clock::now()+std::chrono::seconds(3);
    while(Clock::now()<end){
        pump();Sleep(10);const auto s=controller.snapshot();
        if(s.failed){std::wcout<<L"XESS failure "<<s.status<<std::endl;ok=false;break;}
        if(s.frames>lastFrames){lastFrames=s.frames;lastProgress=Clock::now();}
        if(s.sourceWidth&&s.sourceHeight&&(s.sourceWidth!=lastW||s.sourceHeight!=lastH)){
            lastW=s.sourceWidth;lastH=s.sourceHeight;++dimensions;
            std::cout<<"XESS_DIMENSIONS "<<lastW<<'x'<<lastH<<" frames="<<s.frames<<std::endl;
        }
        if(Clock::now()-lastReport>std::chrono::seconds(1)){
            lastReport=Clock::now();const auto& f=s.metrics.flow;
            std::cout<<"XESS_PROGRESS multiplier="<<multiplier<<" frames="<<s.frames<<" presented="<<f.counters.xessSdkPresented<<" providerFps="<<f.xessSdkSubmitFps<<std::endl;
            if(!std::isfinite(f.xessSdkSubmitFps)||f.xessSdkSubmitFps>100000||f.counters.xessSdkPresented>1000000){ok=false;break;}
        }
        if(Clock::now()-lastProgress>std::chrono::seconds(12)){ok=false;break;}
        if(resizeTarget&&Clock::now()>=nextResize&&s.frames>20){
            if(phase==std::size(sizes)){if(Clock::now()-lastProgress<std::chrono::seconds(1))break;}
            else{
                RECT r{0,0,sizes[phase].cx,sizes[phase].cy};AdjustWindowRectEx(&r,DWORD(GetWindowLongPtrW(target,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(target,GWL_EXSTYLE)));
                SetWindowPos(target,nullptr,40,40,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
                ++phase;nextResize=Clock::now()+std::chrono::seconds(3);
            }
        }
    }
    const auto s=controller.snapshot();ok=ok&&s.running&&!s.failed&&s.frames>100&&dimensions>=(resizeTarget?6u:2u)&&s.metrics.flow.counters.xessSdkPresented>0;
    check(ok,resizeTarget?"XeSS real WGC repeated resize continues provider and frame progress":"browser video fullscreen keeps XeSS capture progressing");
    controller.stop();const auto drain=Clock::now()+std::chrono::seconds(10);while(!controller.idle()&&Clock::now()<drain){pump();Sleep(10);}
    check(controller.idle(),"XeSS resize engine drains after stop");DestroyWindow(host);return ok&&controller.idle()?0:1;
}
int recordCrop(source::ScreenCaptureOptions options, unsigned width, unsigned height,
               const std::filesystem::path& directory, std::wstring_view mode){
    const HWND host=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",L"DLSS 5 Studio cropped recording test",
        WS_OVERLAPPEDWINDOW|WS_VISIBLE,860,40,640,400,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!host)return 2;
    engine::EngineController controller;
    engine::PlayerOptions settings;
    settings.nr=settings.sr=settings.fg=false;
    settings.settings.forceSdrPreview=mode!=L"hdr"&&mode!=L"hdr-replay";
    controller.open(host,options.uri(),settings);
    const auto waitFor=[&](auto ready, uint64_t milliseconds){
        const auto until=GetTickCount64()+milliseconds;
        while(!ready()&&GetTickCount64()<until){pump();Sleep(4);}
        return ready();
    };
    const bool started=waitFor([&]{
        const auto snapshot=controller.snapshot();
        return snapshot.sourceWidth==width&&snapshot.sourceHeight==height&&snapshot.frames>=10;
    },10000);
    check(started,"capture delivers the requested cropped dimensions");
    engine::RecordingSettings output;
    output.directory=directory.wstring();
    output.audio=false;
    output.hevc=mode==L"hevc";
    output.fpsLimit=60;
    const bool replay=mode==L"replay"||mode==L"hdr-replay";
    std::wstring error;
    auto state=[&]{return replay?controller.replaySnapshot():controller.recordingSnapshot();};
    const bool armed=started&&(replay?controller.setReplay(true,output,error):controller.requestRecording(output,error));
    const bool recorded=armed&&waitFor([&]{const auto current=state();return current.frames>=72||current.failed;},8000)
        &&!state().failed;
    if(replay){
        check(recorded&&controller.saveReplay(output.directory,error),"save cropped replay");
    }else controller.stopRecording();
    const bool saved=recorded&&waitFor([&]{return state().saved>=1;},7000);
    const auto result=state();
    std::wcout<<L"CROP_RECORD source="<<width<<L"x"<<height<<L" frames="<<result.frames<<L" saved="<<result.saved
              <<L" path="<<result.path<<L" error="<<result.error<<L" requestError="<<error<<std::endl;
    check(saved&&!result.failed,"cropped output finishes with encoded frames");
    if(replay)controller.setReplay(false,output,error);
    controller.stop();
    check(waitFor([&]{return controller.idle();},10000),"cropped recording session drains");
    DestroyWindow(host);
    return failures?1:0;
}
// Picture and sound of one recording: a second process flashes its window white once a second and
// plays a very quiet tone with it. --record-sound <folder> <multiplier, 1 = no frame generation>.
int flashAndBeep(){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    static std::atomic<bool> white{false};
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"StudioFlash";
    wc.lpfnWndProc=[](HWND w,UINT m,WPARAM a,LPARAM b)->LRESULT{
        if(m==WM_PAINT){PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);FillRect(dc,&r,HBRUSH(GetStockObject(white?WHITE_BRUSH:BLACK_BRUSH)));
            RECT moving{int(GetTickCount64()/10%600),8,0,32};moving.right=moving.left+24;FillRect(dc,&moving,HBRUSH(GetStockObject(GRAY_BRUSH)));EndPaint(w,&ps);return 0;}
        return DefWindowProcW(w,m,a,b);};
    RegisterClassW(&wc);const HWND window=CreateWindowW(wc.lpszClassName,L"DLSS 5 Studio flash and beep",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,660,420,nullptr,nullptr,wc.hInstance,nullptr);
    using Microsoft::WRL::ComPtr;ComPtr<IMMDeviceEnumerator> all;ComPtr<IMMDevice> device;ComPtr<IAudioClient> client;ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX wave{WAVE_FORMAT_IEEE_FLOAT,2,48000,384000,8,32,0};UINT size=0;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&all)))||FAILED(all->GetDefaultAudioEndpoint(eRender,eConsole,&device))||
       FAILED(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(client.GetAddressOf())))||
       FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,1000000,0,&wave,nullptr))||FAILED(client->GetService(IID_PPV_ARGS(&render))))return 3;
    client->GetBufferSize(&size);client->Start();uint64_t t=0;
    for(const auto end=GetTickCount64()+25000;GetTickCount64()<end;){
        const bool on=GetTickCount64()%1000<120;white=on;
        UINT used=0;client->GetCurrentPadding(&used);BYTE* data=nullptr;
        if(used<960&&SUCCEEDED(render->GetBuffer(480,&data))){auto* f=reinterpret_cast<float*>(data);for(int i=0;i<480;++i,++t)f[2*i]=f[2*i+1]=on?0.002f*float(std::sin(6.283185307*double(t%48)/48)):0;render->ReleaseBuffer(480,0);}
        MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageW(&msg);
        static uint64_t next=0;if(GetTickCount64()>=next){next=GetTickCount64()+30;InvalidateRect(window,nullptr,FALSE);UpdateWindow(window);}
        Sleep(1);
    }
    return 0;
}
int recordSound(const wchar_t* folder,unsigned multiplier){
    wchar_t self[32768];GetModuleFileNameW(nullptr,self,32768);std::wstring command=L"\""+std::wstring(self)+L"\" --flash";STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION child{};
    if(!CreateProcessW(self,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&child))return 2;
    source::ScreenCaptureOptions options;options.fps=60;options.cursor=false;options.clientArea=true;
    for(int i=0;i<100&&!options.target;++i){for(auto& t:source::ScreenCaptureSource::targets(source::ScreenTargetKind::Window))if(t.processId==child.dwProcessId)options.target=t.handle;Sleep(20);}
    const HWND host=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",L"DLSS 5 Studio sound recording test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,860,40,640,400,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    engine::EngineController controller;engine::PlayerOptions settings;settings.nr=settings.sr=false;settings.fg=multiplier>1;settings.fgMultiplier=std::max(2u,multiplier);settings.settings.forceSdrPreview=true;
    controller.open(host,options.uri(),settings);
    const auto waitFor=[&](auto ready,uint64_t ms){const auto until=GetTickCount64()+ms;while(!ready()&&GetTickCount64()<until){pump();Sleep(4);}return ready();};
    check(waitFor([&]{return controller.snapshot().frames>=60;},12000),"capture runs");
    engine::RecordingSettings output;output.directory=folder;output.audio=true;output.fpsLimit=60;output.bitrateMbps=20;std::wstring error;
    check(controller.requestRecording(output,error),"recording starts");waitFor([]{return false;},7000);
    check(controller.recordingSnapshot().audio,"the recording has a sound track");
    controller.stopRecording();check(waitFor([&]{return controller.recordingSnapshot().saved>=1;},7000),"file saved");
    const auto live=controller.snapshot();std::wcout<<L"SOUND_RECORD path="<<controller.recordingSnapshot().path<<L" gameFps="<<live.screenGameFps<<L" evened="<<live.pacingRepaired<<L"/"<<live.pacingFrames<<std::endl;
    controller.stop();waitFor([&]{return controller.idle();},10000);DestroyWindow(host);TerminateProcess(child.hProcess,0);CloseHandle(child.hThread);CloseHandle(child.hProcess);
    return failures?1:0;
}
// Saves one processed picture of a still game frame for NR off / on, captured as an SDR
// window and as an "HDR" one: --nr-effect <picture.bmp> <output folder>.
// The picture lives in a second process (--nr-picture): DLSS 5 Studio never captures itself.
int nrPicture(const wchar_t* picture){
    const auto bitmap=static_cast<HBITMAP>(LoadImageW(nullptr,picture,IMAGE_BITMAP,0,0,LR_LOADFROMFILE|LR_CREATEDIBSECTION));
    BITMAP info{};if(!bitmap||!GetObjectW(bitmap,sizeof(info),&info))return 2;
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"StudioNrEffectPicture";
    static HBITMAP shown;shown=bitmap;
    wc.lpfnWndProc=[](HWND w,UINT m,WPARAM a,LPARAM b)->LRESULT{
        if(m==WM_TIMER){InvalidateRect(w,nullptr,FALSE);return 0;}
        if(m!=WM_PAINT)return DefWindowProcW(w,m,a,b);
        PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps),mem=CreateCompatibleDC(dc);const auto old=SelectObject(mem,shown);BITMAP i{};GetObjectW(shown,sizeof(i),&i);
        BitBlt(dc,0,0,i.bmWidth,i.bmHeight,mem,0,0,SRCCOPY);static int phase=0;SetPixel(dc,0,0,++phase&1?RGB(1,1,1):0);
        SelectObject(mem,old);DeleteDC(mem);EndPaint(w,&ps);return 0;};
    RegisterClassW(&wc);
    HWND game=CreateWindowExW(WS_EX_NOACTIVATE,wc.lpszClassName,L"NR effect picture",WS_POPUP,0,0,info.bmWidth,info.bmHeight,nullptr,nullptr,wc.hInstance,nullptr);
    ShowWindow(game,SW_SHOWNOACTIVATE);SetTimer(game,1,16,nullptr);
    const auto end=GetTickCount64()+120000;while(GetTickCount64()<end&&IsWindow(game)){pump();Sleep(4);}
    return 0;
}
int nrEffect(const wchar_t* picture,const std::wstring& folder){
    const auto waitFor=[](auto ready,uint64_t milliseconds){const auto end=GetTickCount64()+milliseconds;while(GetTickCount64()<end){pump();if(ready())return true;Sleep(10);}return false;};
    wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);std::wstring command=std::format(L"\"{}\" --nr-picture \"{}\"",self,picture);
    STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION child{};
    if(!CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&start,&child))return 2;
    HWND game=nullptr;waitFor([&]{game=FindWindowW(L"StudioNrEffectPicture",nullptr);return game!=nullptr;},8000);
    if(!game){TerminateProcess(child.hProcess,1);return 2;}
    HWND host=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",L"NR effect output",WS_POPUP,1940,40,960,540,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    ShowWindow(host,SW_SHOWNOACTIVATE);
    for(int hdr=0;hdr<2;++hdr)for(int nr=0;nr<2;++nr){
        source::ScreenCaptureOptions options;options.kind=source::ScreenTargetKind::Window;options.target=uint64_t(game);options.hdrWindow=hdr!=0;options.cursor=false;
        engine::EngineController engine;engine::PlayerOptions settings;settings.nr=nr!=0;engine.open(host,options.uri(),settings);
        waitFor([&]{const auto s=engine.snapshot();return s.failed||(s.frames>90&&(!nr||s.nrEvaluated>60));},20000);
        const auto path=folder+(hdr?L"\\hdr":L"\\sdr")+(nr?L"_nr":L"_off")+L".png";
        engine.saveFrame(path,0,sink::HdrScreenshotMode::AutoSdr);
        const bool saved=waitFor([&]{return !engine.snapshot().savedFramePath.empty();},15000);
        const auto s=engine.snapshot();std::wcout<<L"NR-EFFECT hdr="<<hdr<<L" nr="<<nr<<L" frames="<<s.frames<<L" evaluated="<<s.nrEvaluated<<L" saved="<<saved<<L" "<<s.status<<std::endl;
        check(saved&&!s.failed,"NR effect picture saved");
        engine.stop();waitFor([&]{return engine.idle();},10000);
    }
    DestroyWindow(host);TerminateProcess(child.hProcess,0);CloseHandle(child.hThread);CloseHandle(child.hProcess);return failures?1:0;
}
int wmain(int argc,wchar_t** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(argc==2&&std::wstring(argv[1])==L"--flash")return flashAndBeep();
    if(argc==4&&std::wstring(argv[1])==L"--record-sound")return recordSound(argv[2],unsigned(_wtoi(argv[3])));
    if(argc==3&&std::wstring(argv[1])==L"--nr-picture")return nrPicture(argv[2]);
    if(argc==4&&std::wstring(argv[1])==L"--nr-effect")return nrEffect(argv[2],argv[3]);
    if(argc>3&&std::wstring(argv[1])==L"--xess-window")
        return xessResize(reinterpret_cast<HWND>(_wcstoui64(argv[2],nullptr,0)),unsigned(_wtoi(argv[3])),false,argc>4?unsigned(_wtoi(argv[4])):45);
    if(argc>1&&std::wstring(argv[1])==L"--target"){
        WNDCLASSW wc{};wc.lpfnWndProc=pattern;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"StudioScreenTestPattern";RegisterClassW(&wc);
        auto window=CreateWindowW(wc.lpszClassName,L"DLSS 5 Studio capture test pattern",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,40,660,420,nullptr,nullptr,wc.hInstance,nullptr);SetTimer(window,1,16,nullptr);
        auto end=GetTickCount64()+240000;MSG msg;while(GetTickCount64()<end){if(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){if(msg.message==WM_QUIT)break;TranslateMessage(&msg);DispatchMessageW(&msg);}else Sleep(2);}return 0;
    }
    wchar_t path[32768];GetModuleFileNameW(nullptr,path,32768);std::wstring command=L"\""+std::wstring(path)+L"\" --target";
    STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION process{};if(!CreateProcessW(path,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&process))return 2;
    struct Child {PROCESS_INFORMATION p;HWND window=nullptr;~Child(){if(window)PostMessageW(window,WM_CLOSE,0,0);if(WaitForSingleObject(p.hProcess,3000)==WAIT_TIMEOUT)TerminateProcess(p.hProcess,1);CloseHandle(p.hThread);CloseHandle(p.hProcess);}} child{process};
    for(int i=0;i<100&&!child.window;++i){for(auto& t:source::ScreenCaptureSource::targets(source::ScreenTargetKind::Window))if(t.processId==process.dwProcessId)child.window=HWND(t.handle);Sleep(20);}if(!child.window)return 3;
    if(argc>1&&std::wstring(argv[1])==L"--xess-resize")return xessResize(child.window,argc>2?unsigned(_wtoi(argv[2])):4,true);
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status st;gfx::DeviceContextDesc dd;dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),4,st))return 4;
    source::ScreenCaptureOptions options;check(options.fps==0,"default follows display refresh");options.target=uint64_t(child.window);options.fps=60;options.cursor=false;
    source::ScreenCaptureOptions parsed;check(source::ScreenCaptureOptions::parse(options.uri(),parsed)&&parsed.target==options.target,"URI round trip");check(!source::ScreenCaptureOptions::parse(options.uri()+L":3",parsed),"reject malformed URI");
    {source::ScreenCaptureOptions game=options;game.borderless=true;game.cursor=false;source::ScreenCaptureOptions back;
     check(source::ScreenCaptureOptions::parse(game.uri(),back)&&back.borderless&&!back.cursor&&back.target==game.target,"borderless URI round trip");
     game.borderless=false;game.cursor=true;check(source::ScreenCaptureOptions::parse(game.uri(),back)&&!back.borderless&&back.cursor,"old cursor field keeps the border");
     check(!back.clientArea,"old URI keeps the whole window");game.clientArea=true;
     check(source::ScreenCaptureOptions::parse(game.uri(),back)&&back.clientArea&&back.cursor&&!back.borderless,"client area URI round trip");
     check(!back.stripFrame,"the program keeps its frame by default");game.stripFrame=true;
     check(source::ScreenCaptureOptions::parse(game.uri(),back)&&back.stripFrame&&back.clientArea,"frame removal URI round trip");
     check(!back.hdrWindow,"a window is captured as SDR by default");game.hdrWindow=true;
     check(source::ScreenCaptureOptions::parse(game.uri(),back)&&back.hdrWindow&&back.stripFrame,"HDR window URI round trip");game.centerWindow=true;
     check(source::ScreenCaptureOptions::parse(game.uri(),back)&&back.centerWindow&&back.hdrWindow,"centred window URI round trip");}
    source::SourceOpenDesc desc;desc.path=options.uri();desc.d3d12Device=ctx.device();desc.d3d12Queue=ctx.directQueue();source::ScreenCaptureSource source;
    bool opened=source.open(desc);check(opened,"WGC open");if(!opened){std::wcerr<<source.status()<<std::endl;return 5;}
    check(diagnostics::stutterMonitor().gameProcess==process.dwProcessId,"the captured program is known as soon as the capture opens");
    pipeline::FramePacket p;const AVFrame* f=nullptr;bool frame=next(source,p,&f);check(frame,"WGC first real frame");if(!frame)return 6;
    if(argc==6&&std::wstring_view(argv[1])==L"--record-crop"){
        const unsigned width=unsigned(_wtoi(argv[2])),height=unsigned(_wtoi(argv[3]));
        if(width<16||height<16||width>unsigned(f->width)||height>unsigned(f->height))return 2;
        options.right=unsigned(f->width)-width;
        options.bottom=unsigned(f->height)-height;
        source.close();ring.shutdown();ctx.shutdown();
        const std::wstring_view mode=argv[4];
        if(mode!=L"h264"&&mode!=L"hevc"&&mode!=L"replay"&&mode!=L"hdr"&&mode!=L"hdr-replay")return 2;
        return recordCrop(options,width,height,argv[5],mode);
    }
    check(content(ctx,ring,source,p,f),"WGC shared GPU graph RGB stripe content");
    const auto initialReceived=source.metrics().received,initialDropped=source.metrics().dropped;
    auto end=GetTickCount64()+4000;unsigned frames=0;int64_t last=0;bool monotonic=true;
    while(GetTickCount64()<end){if(source.read(p,&f)==source::SourceReadStatus::Frame){monotonic&=p.pts.to100ns()>last;last=p.pts.to100ns();++frames;}pump();Sleep(2);}
    const auto received=source.metrics().received-initialReceived,dropped=source.metrics().dropped-initialDropped;
    check(monotonic&&frames>60&&frames<=245&&frames+2>=received-dropped&&dropped<received/10+2,"sustained capture follows producer with monotonic PTS and bounded loss");std::cout<<"RATE fourSecondsFrames="<<frames<<" received="<<received<<" dropped="<<dropped<<std::endl;
    // Hold every lease: source must stop producing rather than overwrite.
    std::vector<AVFrame*> held;for(int i=0;i<6;++i)if(next(source,p,&f))held.push_back(av_frame_clone(f));
    auto before=source.metrics().delivered;end=GetTickCount64()+200;while(GetTickCount64()<end){source.read(p,&f);Sleep(2);}check(held.size()==6&&source.metrics().delivered==before,"bounded pool refuses reuse while all leases held");
    for(auto* value:held)av_frame_free(&value);held.clear();check(next(source,p,&f),"pool resumes after lease release");
    ShowWindow(child.window,SW_MINIMIZE);Sleep(100);check(source.read(p,&f)==source::SourceReadStatus::Waiting,"minimized waits");ShowWindow(child.window,SW_RESTORE);check(next(source,p,&f)&&pipeline::breaksHistory(p.flags),"restore resets temporal history");
    SetWindowPos(child.window,nullptr,40,40,820,510,SWP_NOZORDER);end=GetTickCount64()+3000;bool resized=false;
    while(GetTickCount64()<end&&next(source,p,&f)){if(f->width>660){resized=true;break;}}
    check(resized&&unsigned(f->width)==source.info().width,"resize updates dimensions");check(content(ctx,ring,source,p,f),"resize retains RGB content");
    check(resized&&std::abs(source.info().displayAspect-double(f->width)/f->height)<1e-9,"resize updates source display aspect");
    SetWindowPos(child.window,nullptr,40,40,460,720,SWP_NOZORDER);end=GetTickCount64()+4000;resized=false;
    while(GetTickCount64()<end&&next(source,p,&f)){
        if(f->height>f->width){resized=true;break;}
    }
    check(resized&&pipeline::hasFrameFlag(p.flags,pipeline::FrameFlagBits::Resize)&&
          std::abs(source.info().displayAspect-double(f->width)/f->height)<1e-9,
          "portrait resize publishes new DAR and temporal reset flag together");
    check(resized&&content(ctx,ring,source,p,f),"portrait resize retains actual RGB content");
    // A static window cannot rely on an animation to deliver another frame
    // after the300ms pool debounce. Exercise that source contract directly,
    // independently of a QML Timer's render-loop wakeups in an inactive window.
    PostMessageW(child.window,WM_APP+1,0,0);Sleep(80);
    SetWindowPos(child.window,nullptr,40,40,700,430,SWP_NOZORDER);
    end=GetTickCount64()+4000;bool staticResized=false;
    while(GetTickCount64()<end&&next(source,p,&f)){
        if(f->width>f->height&&f->width>600){staticResized=true;break;}
    }
    check(staticResized&&pipeline::hasFrameFlag(p.flags,pipeline::FrameFlagBits::Resize)&&
          source.info().width==unsigned(f->width)&&source.info().height==unsigned(f->height)&&
          std::abs(source.info().displayAspect-double(f->width)/f->height)<1e-9,
          "static window resize updates real frame metadata without ongoing animation");
    PostMessageW(child.window,WM_APP+2,0,0);
    source.close();options.left=30;options.right=30;options.top=20;options.bottom=20;desc.path=options.uri();check(source.open(desc)&&next(source,p,&f)&&f->width<820,"cropped source opens");source.close();
    options.left=options.right=options.top=options.bottom=0;
    options.fps=0;check(source::ScreenCaptureOptions::parse(options.uri(),parsed)&&parsed.fps==0,"automatic rate URI round trip");
    MONITORINFOEXW monitorInfo{};monitorInfo.cbSize=sizeof(monitorInfo);DEVMODEW displayMode{};displayMode.dmSize=sizeof(displayMode);
    const bool displayKnown=GetMonitorInfoW(MonitorFromWindow(child.window,MONITOR_DEFAULTTONEAREST),&monitorInfo)&&EnumDisplaySettingsW(monitorInfo.szDevice,ENUM_CURRENT_SETTINGS,&displayMode);
    desc.path=options.uri();const bool autoOpened=source.open(desc)&&next(source,p,&f);
    check(autoOpened&&displayKnown&&source.info().nominalRateNum>0&&source.info().nominalRateDen>0&&std::abs(source.info().averageFps-displayMode.dmDisplayFrequency)<1.1,"automatic window rate matches target display");
    check(autoOpened&&p.duration.to100ns()>0&&std::abs(double(p.duration.to100ns())*source.info().averageFps-10000000)<1000,"automatic first frame has valid nominal duration");
    std::cout<<"AUTO rate="<<source.info().nominalRateNum<<"/"<<source.info().nominalRateDen<<" displayHz="<<displayMode.dmDisplayFrequency<<std::endl;
    if(autoOpened)check(content(ctx,ring,source,p,f),"automatic window capture actual RGB content");source.close();
    if(argc>1&&std::wstring(argv[1])==L"--engine"){
        HWND host=CreateWindowW(L"STATIC",L"Screen engine test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,880,40,720,480,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        SetWindowDisplayAffinity(host,WDA_EXCLUDEFROMCAPTURE);engine::EngineController engine;engine::PlayerOptions settings;settings.nr=true;settings.fg=true;settings.fgMultiplier=4;engine.open(host,options.uri(),settings);
        end=GetTickCount64()+20000;while(GetTickCount64()<end){pump();Sleep(10);}auto snapshot=engine.snapshot();check(snapshot.running&&!snapshot.failed&&snapshot.frames>100&&snapshot.generated>100&&snapshot.nrEvaluated>100,"screen NR and DLSS4x actual evaluation");std::wcout<<L"ENGINE "<<snapshot.status<<L" frames="<<snapshot.frames<<L" generated="<<snapshot.generated<<L" nr="<<snapshot.nrEvaluated<<std::endl;
        const auto framesBeforeResize=snapshot.frames;
        SetWindowPos(child.window,nullptr,40,40,820,510,SWP_NOZORDER);
        end=GetTickCount64()+10000;bool engineResized=false;
        while(GetTickCount64()<end){
            pump();Sleep(10);snapshot=engine.snapshot();
            if(snapshot.sourceWidth>snapshot.sourceHeight&&snapshot.sourceWidth>700&&snapshot.frames>framesBeforeResize+5){engineResized=true;break;}
            if(snapshot.failed)break;
        }
        check(engineResized&&std::abs(snapshot.sourceDisplayAspect-double(snapshot.sourceWidth)/snapshot.sourceHeight)<1e-9,
              "engine window resize refreshes UI dimensions and DAR while frames advance");
        engine.stop();end=GetTickCount64()+10000;while(!engine.idle()&&GetTickCount64()<end){pump();Sleep(10);}check(engine.idle(),"engine stop drains");DestroyWindow(host);
    }
    HWND excluded=CreateWindowW(L"STATIC",L"Screen exclusion test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,880,40,200,160,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    DWORD affinity=0;check(GetWindowDisplayAffinity(excluded,&affinity)&&affinity==WDA_NONE,"initial own window remains capturable");
    auto monitors=source::ScreenCaptureSource::targets(source::ScreenTargetKind::Monitor);check(!monitors.empty(),"enumerate monitors");
    {   // Issue #107: each monitor names the adapter driving its display path, the
        // adapter DXGI lists it under; a window target names its monitor's adapter.
        Microsoft::WRL::ComPtr<IDXGIFactory1> factory;CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        bool named=!monitors.empty()&&factory;
        for(const auto& m:monitors){
            bool listed=false;
            for(UINT a=0;factory;++a){Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;if(factory->EnumAdapters1(a,&adapter)==DXGI_ERROR_NOT_FOUND)break;
                DXGI_ADAPTER_DESC1 d{};adapter->GetDesc1(&d);const uint64_t luid=uint64_t(uint32_t(d.AdapterLuid.HighPart))<<32|d.AdapterLuid.LowPart;
                for(UINT o=0;;++o){Microsoft::WRL::ComPtr<IDXGIOutput> output;if(adapter->EnumOutputs(o,&output)==DXGI_ERROR_NOT_FOUND)break;
                    DXGI_OUTPUT_DESC od{};if(SUCCEEDED(output->GetDesc(&od))&&uint64_t(od.Monitor)==m.handle&&luid==m.displayAdapter)listed=true;}}
            std::cout<<"DISPLAY-ADAPTER monitor="<<m.handle<<" luid="<<std::hex<<m.displayAdapter<<std::dec<<" listedByDxgi="<<listed<<std::endl;
            named=named&&m.displayAdapter&&listed&&m.displayAdapter==source::displayAdapterLuid(reinterpret_cast<void*>(m.handle));
        }
        check(named,"monitors name the adapter that drives their display");
        bool window=false;const auto own=source::displayAdapterLuid(MonitorFromWindow(child.window,MONITOR_DEFAULTTONEAREST));
        for(const auto& t:source::ScreenCaptureSource::targets(source::ScreenTargetKind::Window))if(t.handle==uint64_t(child.window))window=own&&t.displayAdapter==own;
        check(window,"window target names its monitor's display adapter");
        check(!source::displayAdapterLuid(nullptr),"no monitor has no display adapter");
    }
    if(!monitors.empty())for(auto method:{source::ScreenCaptureMethod::Wgc,source::ScreenCaptureMethod::Duplication}){
        const auto monitor=MonitorFromWindow(child.window,MONITOR_DEFAULTTONEAREST);MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(monitor,&mi);
        RECT client{};GetClientRect(child.window,&client);POINT origin{};ClientToScreen(child.window,&origin);
        SetWindowPos(child.window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);Sleep(150);
        options.kind=source::ScreenTargetKind::Monitor;options.target=uint64_t(monitor);options.method=method;
        options.left=origin.x-mi.rcMonitor.left;options.top=origin.y-mi.rcMonitor.top;options.right=mi.rcMonitor.right-origin.x-client.right;options.bottom=mi.rcMonitor.bottom-origin.y-client.bottom;
        desc.path=options.uri();bool ok=source.open(desc)&&next(source,p,&f);check(ok&&content(ctx,ring,source,p,f),method==source::ScreenCaptureMethod::Wgc?"WGC monitor actual RGB content":"DXGI monitor actual RGB content");if(!ok)std::wcerr<<source.status()<<std::endl;
        check(GetWindowDisplayAffinity(excluded,&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE,"monitor capture excludes own window");
        source.close();check(GetWindowDisplayAffinity(excluded,&affinity)&&affinity==WDA_NONE,"stop restores original window affinity");
    }
    DestroyWindow(excluded);
    options.left=options.top=options.right=options.bottom=0;
    // Windows virtual desktops: a window on a desktop that is not shown is cloaked by
    // the shell, yet must stay listed and keep being captured with real content.
    // Needs a second desktop (Win+Ctrl+D); without one the case is reported as skipped.
    if(source::vdesk::desktops().size()<2)std::cout<<"SCREEN virtual desktop cases skipped: create a second desktop with Win+Ctrl+D"<<std::endl;
    else{
        SetWindowPos(child.window,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
        DWORD_PTR moved=0;
        const bool away=SendMessageTimeoutW(child.window,WM_APP+3,0,0,SMTO_ABORTIFHUNG,5000,&moved)&&moved;
        check(away,"test window moves to another virtual desktop");
        if(away){
            Sleep(300);
            check(source::vdesk::shellCloaked(child.window),"window on another virtual desktop is cloaked by the shell");
            bool listed=false;
            for(const auto& t:source::ScreenCaptureSource::targets(source::ScreenTargetKind::Window))
                if(t.handle==uint64_t(child.window))listed=t.otherDesktop&&t.desktopNumber>0;
            check(listed,"window on another virtual desktop stays listed with its desktop number");
            options.kind=source::ScreenTargetKind::Window;options.target=uint64_t(child.window);options.method=source::ScreenCaptureMethod::Wgc;options.fps=60;options.cursor=false;
            desc.path=options.uri();const bool ok=source.open(desc)&&next(source,p,&f,5000);
            check(ok&&content(ctx,ring,source,p,f),"WGC window on another virtual desktop actual RGB content");if(!ok)std::wcerr<<source.status()<<std::endl;
            const auto before=source.metrics().delivered;end=GetTickCount64()+1000;
            while(GetTickCount64()<end){source.read(p,&f);pump();Sleep(2);}
            std::cout<<"VDESK oneSecondFrames="<<source.metrics().delivered-before<<std::endl;
            check(ok&&source.metrics().delivered>before+20,"window on another virtual desktop keeps delivering frames");
            source.close();
            DWORD_PTR back=0;
            check(SendMessageTimeoutW(child.window,WM_APP+4,0,0,SMTO_ABORTIFHUNG,5000,&back)&&back,"test window returns to the shown desktop");
            Sleep(300);
            check(!source::vdesk::shellCloaked(child.window),"window back on the shown desktop is not cloaked");
        }
    }
    {   // 游戏模式: the captured window sits in the middle of its monitor, without its frame.
        SetWindowPos(child.window,nullptr,300,200,0,0,SWP_NOSIZE|SWP_NOZORDER);Sleep(100);RECT before{},after{},client{};GetWindowRect(child.window,&before);
        source::ScreenCaptureOptions game;game.kind=source::ScreenTargetKind::Window;game.target=uint64_t(child.window);game.clientArea=game.stripFrame=game.centerWindow=true;
        source::SourceOpenDesc gameDesc=desc;gameDesc.path=game.uri();
        const bool opened=source.open(gameDesc)&&next(source,p,&f);const auto until=GetTickCount64()+2500;while(GetTickCount64()<until){source.read(p,&f);Sleep(5);}
        POINT origin{};GetClientRect(child.window,&client);ClientToScreen(child.window,&origin);MONITORINFO area{sizeof(area)};GetMonitorInfoW(MonitorFromWindow(child.window,MONITOR_DEFAULTTONEAREST),&area);
        const long left=origin.x-area.rcMonitor.left,right=area.rcMonitor.right-origin.x-client.right,top=origin.y-area.rcMonitor.top,bottom=area.rcMonitor.bottom-origin.y-client.bottom;
        std::cout<<"CENTRE margins left="<<left<<" right="<<right<<" top="<<top<<" bottom="<<bottom<<std::endl;
        check(opened&&std::abs(left-right)<=2&&std::abs(top-bottom)<=2,"game window centred while captured");
        source.close();Sleep(200);GetWindowRect(child.window,&after);check(before.left==after.left&&before.top==after.top,"game window put back on close");
    }
    options.kind=source::ScreenTargetKind::Window;options.target=uint64_t(child.window);options.method=source::ScreenCaptureMethod::Wgc;desc.path=options.uri();check(source.open(desc),"window reopen");PostMessageW(child.window,WM_CLOSE,0,0);WaitForSingleObject(process.hProcess,3000);auto closed=source.read(p,&f);
    // The source first waits for the program's next window (a game that recreates it).
    check(closed==source::SourceReadStatus::Waiting,"closed target waits for the program's next window");
    end=GetTickCount64()+20000;while(closed==source::SourceReadStatus::Waiting&&GetTickCount64()<end){Sleep(50);closed=source.read(p,&f);}
    check(closed==source::SourceReadStatus::Error,"closed target reports error");source.close();
    std::cout<<"SCREEN failures="<<failures<<std::endl;return failures?1:0;
}
