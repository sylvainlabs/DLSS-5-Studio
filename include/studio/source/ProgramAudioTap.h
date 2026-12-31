#pragma once
#include <cstdint>
#include <memory>

namespace studio::source {
// The sound of a captured program, for recordings. A window or screen capture plays no sound
// itself: the program is already heard from the PC, so nothing here is played. While something
// records, Windows hands over what that program (and its children) plays, before the volume
// slider and without other programs; it goes the way every other source's sound goes
// (sink/RecordingAudioTap.h).
class ProgramAudioTap {
public:
    ProgramAudioTap(); ~ProgramAudioTap();
    // processId 0: everything except DLSS 5 Studio (a screen capture).
    void start(uint32_t processId);
    void stop();
    // How long after its capture a picture is shown (100 ns). The recording holds the picture
    // as shown, so the sound waits as long.
    void pictureShown(int64_t delay100ns);
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
}
