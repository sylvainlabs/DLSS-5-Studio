// Headless export probe: runs the production export path (VideoExportJob) on
// one file so frame-timestamp policy can be verified without the GUI. It is a
// diagnostic harness, not a second implementation: features stay disabled so
// the run only exercises decode -> ingress -> encode -> mux -> verify.
//
//   studio_export_probe <input> <output> [--hevc] [--max-frames N]
//                         [--trim-start seconds] [--trim-end seconds]
//                         [--audio-stream index] [--rate-control cbr|vbr|cq]
//                         [--bitrate-mbps N]
//
// Exit codes: 0 completed, 1 export refused/failed, 2 bad arguments.
#include "studio/engine/VideoExportJob.h"

#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "studio/sink/VideoEncoder.h"

int wmain(int argc, wchar_t** argv)
{
    if (argc < 3) {
        std::fwprintf(stderr, L"usage: studio_export_probe <input> <output> [--hevc] [--video-hdr] [--dlss-fg] [--protect-crosshair] [--sr quality] [--sr-model N] [--sr-target 1440|2160] [--nr] [--nr-size percent] [--nr-first] [--max-frames N] [--trim-start seconds] [--trim-end seconds] [--audio-stream index] [--rate-control cbr|vbr|cq] [--bitrate-mbps N]\n");
        return 2;
    }
    const std::wstring input = argv[1];
    const std::wstring output = argv[2];
    bool hevc = false, videoHdr = false, dlssFg = false, protectCrosshair = false;
    unsigned maxFrames = 0;
    // Super resolution by videoSrQuality (0 DLSS SR, 1..4 RTX Video SR, 5 FSR, 24 NIS) and NR, to compare pictures.
    int srQuality = -1, srModel = 0, srTarget = 2160, nrSize = 100;
    bool nr = false, nrFirst = false;
    double trimStart = 0.0, trimEnd = 0.0;
    int audioStream = -1;
    auto rateControl = studio::sink::ExportRateControl::Cq;
    unsigned bitrateMbps = 0;
    for (int i = 3; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--hevc") {
            hevc = true;
        } else if (arg == L"--video-hdr") {
            videoHdr = true;
        } else if (arg == L"--dlss-fg") {
            dlssFg = true;
        } else if (arg == L"--protect-crosshair") {
            protectCrosshair = true;
        } else if (arg == L"--sr" && i + 1 < argc) {
            srQuality = int(std::wcstol(argv[++i], nullptr, 10));
        } else if (arg == L"--sr-model" && i + 1 < argc) {
            srModel = int(std::wcstol(argv[++i], nullptr, 10));
        } else if (arg == L"--sr-target" && i + 1 < argc) {
            srTarget = int(std::wcstol(argv[++i], nullptr, 10));
        } else if (arg == L"--nr") {
            nr = true;
        } else if (arg == L"--nr-first") {
            nr = nrFirst = true;
        } else if (arg == L"--nr-size" && i + 1 < argc) {
            nr = true;
            nrSize = int(std::wcstol(argv[++i], nullptr, 10));
        } else if (arg == L"--max-frames" && i + 1 < argc) {
            maxFrames = unsigned(std::wcstoul(argv[++i], nullptr, 10));
        } else if (arg == L"--trim-start" && i + 1 < argc) {
            trimStart = std::wcstod(argv[++i], nullptr);
        } else if (arg == L"--trim-end" && i + 1 < argc) {
            trimEnd = std::wcstod(argv[++i], nullptr);
        } else if (arg == L"--audio-stream" && i + 1 < argc) {
            audioStream = int(std::wcstol(argv[++i], nullptr, 10));
        } else if (arg == L"--rate-control" && i + 1 < argc) {
            const std::wstring value = argv[++i];
            if (value == L"cbr") rateControl = studio::sink::ExportRateControl::Cbr;
            else if (value == L"vbr") rateControl = studio::sink::ExportRateControl::Vbr;
            else if (value == L"cq") rateControl = studio::sink::ExportRateControl::Cq;
            else {
                std::fwprintf(stderr, L"invalid rate control: %ls\n", value.c_str());
                return 2;
            }
        } else if (arg == L"--bitrate-mbps" && i + 1 < argc) {
            bitrateMbps = unsigned(std::wcstoul(argv[++i], nullptr, 10));
            if (bitrateMbps > 300) {
                std::fwprintf(stderr, L"bitrate must be 0..300 Mbps\n");
                return 2;
            }
        } else {
            std::fwprintf(stderr, L"unknown argument: %ls\n", arg.c_str());
            return 2;
        }
    }

    studio::engine::EnhancementSettings settings;
    settings.videoHdr.enabled = videoHdr;
    if (dlssFg) settings.multiplier = 2;
    if (protectCrosshair) settings.hudProtect = studio::engine::HudProtectMode::Center;
    if (srQuality >= 0) {
        settings.sr = true;
        settings.videoSrQuality = uint32_t(srQuality);
        settings.dlssSrModel = uint32_t(srModel);
        settings.srTarget = srTarget == 1440 ? studio::pipeline::SrTarget::Qhd : studio::pipeline::SrTarget::Uhd4K;
    }
    if (nr) {
        settings.nr = true;
        settings.nrRuntime = studio::engine::NrRuntime::NvidiaOriginal;
        settings.lowLatency = nrFirst;
        settings.nrPolicy = studio::pipeline::nrSizePolicyForPercent(unsigned(std::clamp(nrSize, 25, 100)));
    }
    if (const auto error = settings.validate(); !error.empty()) {
        std::fwprintf(stderr, L"settings refused: %ls\n", error.c_str());
        return 2;
    }
    auto options = studio::engine::PlayerOptions::from(settings);
    options.exportStartSeconds = trimStart;
    options.exportEndSeconds = trimEnd;
    options.audioStreamIndex = audioStream;
    options.exportRateControl = rateControl;
    options.settings.exportBitrateMbps = bitrateMbps;
    if (rateControl != studio::sink::ExportRateControl::Cq && bitrateMbps == 0) {
        std::fwprintf(stderr, L"CBR/VBR require --bitrate-mbps N\n");
        return 2;
    }
    std::atomic<bool> cancel{false};
    const bool ok = studio::engine::exportVideo(input, output, options, hevc, cancel,
        [](double progress, const std::wstring& message) {
            std::wprintf(L"[%5.1f%%] %ls\n", progress * 100.0, message.c_str());
            std::fflush(stdout);
        },
        maxFrames);
    std::wprintf(L"export result=%ls\n", ok ? L"ok" : L"failed");
    return ok ? 0 : 1;
}
