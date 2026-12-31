// The sound of one program (window capture) and of the desktop (screen capture), taken as a
// recording takes it. A child process plays a very quiet 1 kHz tone.
//   studio_program_audio_tests              the test
//   studio_program_audio_tests --pid N      only the level of a running program
// The audio client headers come before AudioFormat.h (ks.h).
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include "studio/source/ProgramAudioTap.h"
#include "studio/sink/AudioFormat.h"
#include "studio/sink/RecordingAudioTap.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using namespace studio;
using Microsoft::WRL::ComPtr;
namespace {
const float level = _wgetenv(L"TONE") ? float(_wtof(_wgetenv(L"TONE"))) : 0.002f;
constexpr double pi = 3.14159265358979;
int failures = 0;
void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; }
struct Listener final : sink::RecordingAudioSink {
    std::mutex m; std::vector<float> left; int64_t first = 0, last = 0, worst = 0; double square = 0; size_t blocks = 0;
    void renderedPcm(const float* pcm, size_t frames, const sink::AudioFormat& f, int64_t at, const void*) override {
        std::lock_guard lock(m);
        if (!first) first = at; else worst = std::max<int64_t>(worst, std::llabs(at - last));
        last = at + int64_t(frames) * 1000000 / 48000; ++blocks;
        for (size_t i = 0; i < frames; ++i) { left.push_back(pcm[i * f.channels]); square += double(pcm[i * f.channels]) * pcm[i * f.channels]; }
    }
    double tone() { // amplitude at 1 kHz over the last second
        std::lock_guard lock(m); const size_t n = std::min<size_t>(left.size(), 48000); if (n < 24000) return 0;
        double re = 0, im = 0; for (size_t i = 0; i < n; ++i) { const double a = 2 * pi * double(i) / 48, v = left[left.size() - n + i]; re += v * std::cos(a); im += v * std::sin(a); }
        return 2 * std::hypot(re, im) / double(n);
    }
    double rms() { std::lock_guard lock(m); return left.empty() ? 0 : std::sqrt(square / double(left.size())); }
};
// What Windows itself turns the sound down by (master volume of the default output).
float masterVolume() {
    ComPtr<IMMDeviceEnumerator> all; ComPtr<IMMDevice> device; ComPtr<IAudioEndpointVolume> volume; float v = 1, db = 0; BOOL mute = FALSE;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) || FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(volume.GetAddressOf())))) return 1;
    volume->GetMasterVolumeLevelScalar(&v); volume->GetMasterVolumeLevel(&db); volume->GetMute(&mute);
    { ComPtr<IAudioClient> c; WAVEFORMATEX* f = nullptr; if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(c.GetAddressOf()))) && SUCCEEDED(c->GetMixFormat(&f))) std::printf("mix rate=%lu channels=%u bits=%u\n", f->nSamplesPerSec, f->nChannels, f->wBitsPerSample); }
    std::printf("master volume=%.2f (%.1f dB, factor %.3f) mute=%d\n", v, db, std::pow(10.0, db / 20), mute); return v;
}
int play(int seconds, float slider) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IMMDeviceEnumerator> all; ComPtr<IMMDevice> device; ComPtr<IAudioClient> client; ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX wave{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 384000, 8, 32, 0};
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) || FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))) ||
        FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0, &wave, nullptr)) ||
        FAILED(client->GetService(IID_PPV_ARGS(&render)))) return 3;
    UINT size = 0;     ComPtr<ISimpleAudioVolume> own; float mine = 1; if (SUCCEEDED(client->GetService(IID_PPV_ARGS(&own)))) { if (slider < 1) own->SetMasterVolume(slider, nullptr); own->GetMasterVolume(&mine); std::printf("session volume=%.2f\n", mine); std::fflush(stdout); }
    client->GetBufferSize(&size); client->Start(); uint64_t t = 0;
    for (const auto end = GetTickCount64() + seconds * 1000ull; GetTickCount64() < end; Sleep(20)) {
        UINT used = 0; client->GetCurrentPadding(&used); BYTE* data = nullptr; const UINT n = size - used;
        if (!n || FAILED(render->GetBuffer(n, &data))) continue;
        for (UINT i = 0; i < n; ++i, ++t) reinterpret_cast<float*>(data)[2 * i] = reinterpret_cast<float*>(data)[2 * i + 1] = level * float(std::sin(2 * pi * double(t % 48) / 48));
        render->ReleaseBuffer(n, 0);
    }
    client->Stop(); if (own && slider < 1) own->SetMasterVolume(1, nullptr); return 0;
}
std::shared_ptr<Listener> listen(uint32_t pid, int64_t delay100ns, int ms = 2500) {
    auto listener = std::make_shared<Listener>(); source::ProgramAudioTap tap;
    tap.start(pid); if (delay100ns) tap.pictureShown(delay100ns);
    sink::addRecordingAudioSink(listener); Sleep(ms); sink::removeRecordingAudioSink(listener.get());
    const auto t = GetTickCount64(); tap.stop(); check(GetTickCount64() - t < 1500, "stops at once");
    return listener;
}
}
int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--play") return play(_wtoi(argv[2]), 1);
    if (argc == 4 && std::wstring(argv[1]) == L"--play") return play(_wtoi(argv[2]), float(_wtof(argv[3])));
    if (argc == 2 && std::wstring(argv[1]) == L"--desktop") { const auto l = listen(0, 0); std::printf("desktop tone=%.5f\n", l->tone()); return l->tone() > level * 0.1 ? 10 : 11; }
    if (argc == 3 && std::wstring(argv[1]) == L"--pid") {
        const auto l = listen(uint32_t(_wtoi(argv[2])), 0, 4000);
        std::printf("blocks=%zu seconds=%.2f rms=%.5f worstGapMs=%.2f\n", l->blocks, l->left.size() / 48000.0, l->rms(), l->worst / 1e3); return 0;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); masterVolume();
    // Siblings: a tap on this process would include its children.
    const auto run = [&](const wchar_t* what) {
        std::wstring command = L"\"" + std::wstring(argv[0]) + L"\" " + what; STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION started{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &started)) { std::printf("FAIL child\n"); std::exit(1); }
        CloseHandle(started.hThread); return started;
    };
    const auto child = run(L"--play 12");
    Sleep(500);
    DWORD code = 0;
    if (GetExitCodeProcess(child.hProcess, &code) && code == 3) { std::printf("SKIP no playback device\n"); return 0; }
    const auto game = listen(child.dwProcessId, 0), late = listen(child.dwProcessId, 1000000), other = [&] { const auto quiet = run(L"--desktop"); auto l = listen(quiet.dwProcessId, 0); WaitForSingleObject(quiet.hProcess, 8000); DWORD heard = 0; GetExitCodeProcess(quiet.hProcess, &heard); check(heard == 10, "a screen capture records the desktop"); CloseHandle(quiet.hProcess); return l; }();
    std::printf("rms program=%.6f expected=%.6f\n", game->rms(), level / std::sqrt(2.0));
    std::printf("tone: program=%.5f other=%.5f, gap %.2f ms\n", game->tone(), other->tone(), game->worst / 1e3);
    check(game->tone() > level * 0.5, "the chosen program is recorded");
    check(other->tone() < level * 0.02, "another program's sound stays out");
    check(game->worst < 5000, "times are continuous");
    const int64_t now = sink::recordingClockUs();
    check(game->first > now - 20000000 && game->last < now, "times are on the recording clock");
    check(late->blocks > 0, "sound can wait for the picture");
    WaitForSingleObject(child.hProcess, 12000);
    { // The program's own slider in the Windows volume mixer.
        const auto low = run(L"--play 4 0.25"); Sleep(800);
        const auto l = listen(low.dwProcessId, 0); std::printf("mixer slider at 25 %%: tone=%.5f\n", l->tone());
        check(l->tone() > level * 0.8 && l->tone() < level * 1.2, "the volume mixer does not change the recording");
        WaitForSingleObject(low.hProcess, 8000); CloseHandle(low.hProcess);
    }
 CloseHandle(child.hProcess);
    std::printf("program-audio failures=%d\n", failures);
    return failures != 0;
}
