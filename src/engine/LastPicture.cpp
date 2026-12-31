// SPDX-License-Identifier: GPL-3.0-only
#include "studio/engine/LastPicture.h"
#include "studio/Log.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <objbase.h>

namespace studio::engine {

bool LastPicture::record(ID3D12GraphicsCommandList* list, const Frame& frame) {
    static const bool off = GetEnvironmentVariableW(L"STUDIO_TEST_NO_LAST_PICTURE", nullptr, 0) != 0; // to measure what it costs
    if (off || frame.generated || !frame.texture || std::chrono::steady_clock::now() < next_) return false;
    auto& slot = slots_[size_t(write_)];
    // The copy before the previous one: long finished, unless the GPU stopped answering.
    if (slot.fence && slot.fence->GetCompletedValue() < slot.value) return false;
    const auto desc = frame.texture->GetDesc();
    const auto& have = slot.readback.footprint.Footprint;
    if (!slot.readback.buffer || slot.readback.format != desc.Format || have.Width != desc.Width || have.Height != desc.Height) {
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        sink::ImageReadback fresh;
        if (FAILED(frame.texture->GetDevice(IID_PPV_ARGS(&device))) || !sink::prepareImageReadback(device.Get(), frame.texture, fresh)) {
            next_ = std::chrono::steady_clock::now() + kEvery;
            return false;
        }
        if (slot.readback.buffer) old_.push_back(std::move(slot.readback));
        slot.readback = std::move(fresh);
    }
    slot.fence.Reset();
    sink::recordImageReadback(list, frame.texture, slot.readback);
    recorded_ = true;
    ++copies_;
    return true;
}

void LastPicture::submitted(ID3D12Fence* fence, uint64_t value) {
    if (!recorded_) return;
    recorded_ = false;
    slots_[size_t(write_)].fence = fence;
    slots_[size_t(write_)].value = value;
    ready_ = write_;
    write_ = 1 - write_;
    next_ = std::chrono::steady_clock::now() + kEvery;
}

void LastPicture::discarded() { recorded_ = false; }

sink::RgbaImage thinned(const sink::RgbaImage& image, uint32_t width) {
    sink::RgbaImage out;
    if (!image.width || !image.height || !width) return out;
    const size_t bytes = image.pixels.size() / (size_t(image.width) * image.height);
    const uint32_t step = std::max(1u, image.width / width);
    out.width = image.width / step;
    out.height = std::max(1u, image.height / step);
    out.pixels.resize(size_t(out.width) * out.height * bytes);
    for (uint32_t y = 0; y < out.height; ++y)
        for (uint32_t x = 0; x < out.width; ++x)
            std::memcpy(out.pixels.data() + (size_t(y) * out.width + x) * bytes,
                        image.pixels.data() + (size_t(y) * step * image.width + size_t(x) * step) * bytes, bytes);
    return out;
}

double meanLevel(const sink::RgbaImage& image) {
    if (image.pixels.size() < 4) return 0;
    uint64_t sum = 0;
    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) sum += image.pixels[i] + image.pixels[i + 1] + image.pixels[i + 2];
    return double(sum) / (double(image.pixels.size() / 4) * 3);
}

bool LastPicture::save(const std::wstring& path) {
    if (path.empty() || ready_ < 0) return false;
    auto& slot = slots_[size_t(ready_)];
    if (!slot.fence || slot.fence->GetCompletedValue() == UINT64_MAX || slot.fence->GetCompletedValue() < slot.value) return false;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct ComScope { bool on; ~ComScope() { if (on) CoUninitialize(); } } scope{SUCCEEDED(com)};
    try {
        sink::RgbaImage raw;
        if (!sink::readImagePixels(slot.readback, raw)) return false;
        auto little = thinned(raw, 960);
        if (slot.readback.format != DXGI_FORMAT_R8G8B8A8_UNORM) {
            sink::RgbaImage sdr;
            if (!sink::toneMapHdrToSdr(little, slot.readback.format, sdr)) return false;
            little = std::move(sdr);
        }
        if (meanLevel(little) < 4) return false;
        const std::filesystem::path target(path);
        auto draft = target;
        draft.replace_extension(L".new.jpg");
        std::error_code error;
        std::filesystem::create_directories(target.parent_path(), error);
        std::filesystem::remove(draft, error);
        if (!sink::saveImage(draft.wstring(), little, true, sink::ImageAlpha::Opaque)) return false;
        std::filesystem::rename(draft, target, error);
        if (error) { std::error_code ignored; std::filesystem::remove(draft, ignored); return false; }
        log::info("last-picture", std::format("saved {}x{} copies={}", little.width, little.height, copies_));
        return true;
    } catch (const std::exception& e) {
        log::warn("last-picture", std::format("not saved: {}", e.what()));
        return false;
    }
}

} // namespace studio::engine
