#include "studio/source/ProgramAudioTap.h"
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <tlhelp32.h>
#include "studio/sink/AudioFormat.h"
#include "studio/sink/RecordingAudioTap.h"
#include "studio/Log.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <thread>
#include <vector>

namespace studio::source {
using Microsoft::WRL::ComPtr;
namespace {
struct Handle { HANDLE value = nullptr; ~Handle() { if (value) CloseHandle(value); } };
struct Activation final : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                       Microsoft::WRL::FtmBase, IActivateAudioInterfaceCompletionHandler> {
    Handle done;
    HRESULT hr = E_PENDING;
    ComPtr<IAudioClient> client;
    Activation() { done.value = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
    STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
        ComPtr<IUnknown> unknown; HRESULT result = E_FAIL;
        hr = operation->GetActivateResult(&result, &unknown);
        if (SUCCEEDED(hr)) hr = result;
        if (SUCCEEDED(hr)) hr = unknown.As(&client);
        SetEvent(done.value);
        return S_OK;
    }
};
}
// The program's slider in the Windows volume mixer: the sound arrives after it (but before the
// master volume), so the recording takes it out again. 0 = muted or not found.
class MixerSlider {
public:
    float read(uint32_t pid) {
        float exact = 0, family = 0; bool haveExact = false; std::vector<uint32_t> children;
        ComPtr<IMMDeviceEnumerator> all; ComPtr<IMMDeviceCollection> devices; UINT count = 0;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all))) ||
            FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) || FAILED(devices->GetCount(&count))) return 0;
        for (UINT d = 0; d < count; ++d) {
            ComPtr<IMMDevice> device; ComPtr<IAudioSessionManager2> manager; ComPtr<IAudioSessionEnumerator> sessions; int n = 0;
            if (FAILED(devices->Item(d, &device)) || FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&n))) continue;
            for (int i = 0; i < n; ++i) {
                ComPtr<IAudioSessionControl> control; ComPtr<IAudioSessionControl2> two; ComPtr<ISimpleAudioVolume> volume;
                AudioSessionState state = AudioSessionStateInactive; DWORD owner = 0; float value = 0;
                if (FAILED(sessions->GetSession(i, &control)) || FAILED(control->GetState(&state)) || state != AudioSessionStateActive || FAILED(control.As(&two)) ||
                    FAILED(two->GetProcessId(&owner)) || !owner || FAILED(control.As(&volume)) || FAILED(volume->GetMasterVolume(&value))) continue;
                if (owner == pid) { exact = std::max(exact, value); haveExact = true; continue; }
                if (haveExact) continue;
                if (children.empty()) children = family_(pid);
                if (std::find(children.begin(), children.end(), owner) != children.end()) family = std::max(family, value);
            }
        }
        return haveExact ? exact : family;
    }
private:
    static std::vector<uint32_t> family_(uint32_t pid) {
        std::vector<uint32_t> out{pid};
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return out;
        std::vector<std::pair<uint32_t, uint32_t>> pairs; PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) pairs.emplace_back(entry.th32ParentProcessID, entry.th32ProcessID);
        CloseHandle(snapshot);
        for (size_t i = 0; i < out.size(); ++i) for (const auto& [parent, child] : pairs)
            if (parent == out[i] && std::find(out.begin(), out.end(), child) == out.end()) out.push_back(child);
        return out;
    }
};
struct ProgramAudioTap::Impl {
    std::thread worker;
    Handle stop;
    uint32_t pid = 0;
    std::atomic<int64_t> delay{0};

    static sink::AudioFormat outputFormat() {
        ComPtr<IMMDeviceEnumerator> all; ComPtr<IMMDevice> device; ComPtr<IAudioClient> client; WAVEFORMATEX* raw = nullptr; sink::WavePcmFormat format;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&all))) && SUCCEEDED(all->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
            SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))) && SUCCEEDED(client->GetMixFormat(&raw)))
            sink::parseWavePcm(raw, sizeof(WAVEFORMATEX) + raw->cbSize, format);
        CoTaskMemFree(raw);
        return format.layout;
    }
    HRESULT open(ComPtr<IAudioClient>& client) {
        AUDIOCLIENT_ACTIVATION_PARAMS params{};
        params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        params.ProcessLoopbackParams.TargetProcessId = pid ? pid : GetCurrentProcessId();
        params.ProcessLoopbackParams.ProcessLoopbackMode = pid ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT value{}; value.vt = VT_BLOB; value.blob.cbSize = sizeof(params); value.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
        const auto handler = Microsoft::WRL::Make<Activation>();
        if (!handler || !handler->done.value) return E_OUTOFMEMORY;
        ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
        const HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &value, handler.Get(), &operation);
        if (FAILED(hr)) return hr;
        if (WaitForSingleObject(handler->done.value, 3000) != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        client = handler->client;
        return handler->hr;
    }
    bool wanted() const { return sink::recordingAudioActive() && WaitForSingleObject(stop.value, 0) == WAIT_TIMEOUT; }
    HRESULT stream() {
        ComPtr<IAudioClient> client; ComPtr<IAudioCaptureClient> capture; Handle ready;
        HRESULT hr = open(client);
        if (FAILED(hr)) return hr;
        // This endpoint has no mix format; Windows converts to the one asked for. Asking a 7.1
        // output for stereo comes back at a fifth of the level, so take the output's own
        // speakers and let the recorder mix them down.
        const sink::AudioFormat format = outputFormat();
        WAVEFORMATEXTENSIBLE wave{};
        wave.Format = {WAVE_FORMAT_EXTENSIBLE, WORD(format.channels), 48000, 48000 * 4 * format.channels, WORD(4 * format.channels), 32, 22};
        wave.Samples.wValidBitsPerSample = 32; wave.dwChannelMask = format.mask; wave.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 2000000, 0, &wave.Format, nullptr);
        if (FAILED(hr)) return hr;
        ready.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!ready.value) return HRESULT_FROM_WIN32(GetLastError());
        if (FAILED(hr = client->SetEventHandle(ready.value))) return hr;
        if (FAILED(hr = client->GetService(IID_PPV_ARGS(&capture)))) return hr;
        LARGE_INTEGER frequency{}, counter{}; QueryPerformanceFrequency(&frequency); QueryPerformanceCounter(&counter);
        const int64_t offsetUs = sink::recordingClockUs() - int64_t(double(counter.QuadPart) * 1e6 / double(frequency.QuadPart));
        if (FAILED(hr = client->Start())) return hr;
        struct StopClient { IAudioClient* client; ~StopClient() { client->Stop(); } } stopClient{client.Get()};
        log::info("program-audio", std::format("recording sound of process={} channels={} delayMs={:.1f}", pid ? std::to_string(pid) : "all others", format.channels, delay.load() / 1e4));
        std::vector<float> silence, scaled; MixerSlider slider; float gain = 1; uint64_t nextRead = 0; uint64_t frameTotal = 0, loudPackets = 0; int64_t nextUs = 0;
        const HANDLE events[] = {stop.value, ready.value};
        while (wanted()) {
            // The program may be silent for long: no packets then, the track is filled with silence.
            if (WaitForMultipleObjects(2, events, FALSE, 100) == WAIT_FAILED) return HRESULT_FROM_WIN32(GetLastError());
            if (pid && GetTickCount64() >= nextRead) {
                nextRead = GetTickCount64() + 200;
                const float value = slider.read(pid);
                const float wanted = value > 0.01f ? 1 / value : 1.0f;
                if (std::abs(wanted - gain) > 0.01f) { gain = wanted; log::info("program-audio", std::format("volume mixer at {:.0f} %, compensated", value * 100)); }
            }
            UINT next = 0;
            if (FAILED(hr = capture->GetNextPacketSize(&next))) return hr;
            while (next) {
                BYTE* data = nullptr; UINT frames = 0; DWORD flags = 0; UINT64 position = 0, qpc = 0;
                hr = capture->GetBuffer(&data, &frames, &flags, &position, &qpc);
                if (FAILED(hr)) return hr;
                if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) || !data;
                const int64_t length = int64_t(frames) * 1000000 / 48000;
                const int64_t at = qpc && !(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) ? int64_t(qpc / 10) + offsetUs : nextUs ? nextUs : sink::recordingClockUs() - length;
                nextUs = at + length;
                if (frames) if (const auto out = sink::recordingAudioSink()) {
                    if (silent) silence.assign(size_t(frames) * format.channels, 0.0f);
                    const float* pcm = silent ? silence.data() : reinterpret_cast<const float*>(data);
                    if (!silent && gain != 1) { scaled.assign(pcm, pcm + size_t(frames) * format.channels); for (float& v : scaled) v *= gain; pcm = scaled.data(); }
                    out->renderedPcm(pcm, frames, format, at + delay.load() / 10, this);
                }
                frameTotal += frames; loudPackets += !silent;
                if (FAILED(hr = capture->ReleaseBuffer(frames))) return hr;
                if (FAILED(hr = capture->GetNextPacketSize(&next))) return hr;
            }
        }
        log::info("program-audio", std::format("stopped seconds={:.1f} packetsWithSound={} delayMs={:.1f}", double(frameTotal) / 48000, loudPackets, delay.load() / 1e4));
        return S_OK;
    }
    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD pause = 50;
        while (WaitForSingleObject(stop.value, pause) == WAIT_TIMEOUT) {
            pause = 50;
            if (!sink::recordingAudioActive()) continue;
            const HRESULT hr = stream();
            if (FAILED(hr)) { log::warn("program-audio", std::format("no sound from the program hr=0x{:08X}; trying again", uint32_t(hr))); pause = 2000; }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
};
ProgramAudioTap::ProgramAudioTap() : p_(std::make_unique<Impl>()) {}
ProgramAudioTap::~ProgramAudioTap() { stop(); }
void ProgramAudioTap::start(uint32_t processId) {
    if (p_->worker.joinable() && p_->pid == processId) return;
    stop();
    p_->pid = processId;
    if (!p_->stop.value) p_->stop.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!p_->stop.value) return;
    ResetEvent(p_->stop.value);
    p_->worker = std::thread([this] {
        try { p_->run(); } catch (const std::exception& e) { log::error("program-audio", e.what()); }
    });
}
void ProgramAudioTap::stop() {
    if (!p_->worker.joinable()) return;
    SetEvent(p_->stop.value); p_->worker.join();
}
void ProgramAudioTap::pictureShown(int64_t value) {
    if (value <= 0 || value > 5000000) return;
    const auto before = p_->delay.load();
    // Slowly: the sound must not jump with a single late picture.
    p_->delay = before ? before + (value - before) / 32 : value;
}
}
