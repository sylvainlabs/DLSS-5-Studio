// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "studio/engine/PresentCapture.h"
#include "studio/sink/ImageExportSink.h"
#include <array>
#include <chrono>
#include <vector>

namespace studio::engine {

// The last picture seen in a session, for the list of recent sources. One real frame is copied
// into memory every few seconds with a frame that is presented anyway; a small JPEG is written
// once, when the session ends. It never asks for a frame and never holds one back.
class LastPicture final : public PresentCapture {
public:
    static constexpr auto kFirst = std::chrono::seconds(3);
    static constexpr auto kEvery = std::chrono::seconds(10);
    bool record(ID3D12GraphicsCommandList* list, const Frame& frame) override;
    void submitted(ID3D12Fence* fence, uint64_t value) override;
    void discarded() override;
    // After the queue is drained. A nearly black picture is not kept.
    bool save(const std::wstring& path);

private:
    // A list prepared ahead may still use a buffer it recorded into, so none is released
    // before save(): a buffer of another size waits in `old_`.
    struct Slot { sink::ImageReadback readback; Microsoft::WRL::ComPtr<ID3D12Fence> fence; uint64_t value = 0; };
    std::array<Slot, 2> slots_;
    std::vector<sink::ImageReadback> old_;
    int write_ = 0;
    int ready_ = -1;
    bool recorded_ = false;
    unsigned copies_ = 0;
    std::chrono::steady_clock::time_point next_ = std::chrono::steady_clock::now() + kFirst;
};

// Every nth pixel of a packed picture (4 or 8 bytes per pixel), about `width` pixels wide.
sink::RgbaImage thinned(const sink::RgbaImage& image, uint32_t width);
// Mean of the three channels of an RGBA8 picture, 0-255.
double meanLevel(const sink::RgbaImage& image);

} // namespace studio::engine
