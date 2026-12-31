#pragma once
// A small live picture of the window or monitor chosen in the screen dialog, before it is
// opened: about five a second, reduced on the GPU, with the crop and the HDR choice applied.
// None of the enhancements is.
#include "studio/source/ScreenCaptureSource.h"
#include "studio/source/WindowRange.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace studio::source {
struct ScreenPreviewPicture {
    enum class State { Picture, Minimized, Unavailable } state = State::Unavailable;
    std::vector<uint8_t> bgra;                  // width x height, tightly packed
    unsigned width = 0, height = 0;
    unsigned sourceWidth = 0, sourceHeight = 0; // what a capture would deliver
    uint64_t target = 0;
    ScreenRange range = ScreenRange::Unknown;
};
class ScreenPreview {
public:
    // Called on the preview's own thread. Destroying the preview does not wait for it.
    explicit ScreenPreview(std::function<void(ScreenPreviewPicture&&)>);
    ~ScreenPreview();
    void show(const ScreenCaptureOptions&);
    struct Shared;
private:
    std::shared_ptr<Shared> shared_;
};
}
