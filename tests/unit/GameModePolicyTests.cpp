#include "studio/ui/GameModePolicy.h"
#include "studio/ui/GamePadExit.h"
#include "studio/engine/PreviewView.h"
#include <cmath>
#include <iostream>

int main() {
    using namespace studio::ui;
    int failures = 0, checks = 0;
    const auto check = [&](bool ok, const char* text) {
        ++checks;
        if (!ok) { ++failures; std::cerr << "FAIL " << text << '\n'; }
    };
    {
        studio::ui::PadHold pad;
        check(!pad.update(true, 1000) && !pad.update(true, 2100), "both pad buttons: not before the hold is over");
        check(pad.update(true, 2250) && !pad.update(true, 2500), "then exactly one exit");
        check(!pad.update(false, 2600) && !pad.update(true, 2700) && !pad.update(false, 3000) && !pad.update(true, 3100) && !pad.update(true, 4200) && pad.update(true, 4350), "a short press starts over");
        pad.reset();
        check(!pad.update(true, 9000) && !pad.update(true, 20000), "still held on the way in: ignored until released");
        check(!pad.update(false, 20100) && !pad.update(true, 20200) && pad.update(true, 21500), "then it works again");
    }
    // This matrix includes opening (no first video frame yet), all exit paths,
    // panel takeover, and the two different input contracts for scaled output.
    for (bool session : {false, true})
    for (bool fullscreen : {false, true})
    for (bool refused : {false, true})
    for (bool panel : {false, true})
    for (bool scaled : {false, true}) {
        const auto mode = gameInputMode(session, fullscreen, refused, panel, scaled);
        if (!session || !fullscreen || refused)
            check(mode == GameInputMode::Off, "exit/failure always restores input");
        else if (panel)
            check(mode == GameInputMode::Panel, "panel owns input regardless of scale");
        else
            check(mode == (scaled ? GameInputMode::Scaled : GameInputMode::Through),
                  "opening can take over without waiting for enhancement startup");
    }
    check(!gameViewportScaled(false, 0), "default keeps exact source coordinates");
    check(gameViewportScaled(true, 0), "dialog fill enables fullscreen viewport");
    check(gameViewportScaled(false, 0, true), "a game smaller than the screen is enlarged by default");
    check(!gameViewportScaled(false, 1, true), "original pixels keeps it over the game, for the mouse");
    check(gamePictureSmaller(960, 540, 1920, 1080, 3840, 2160), "1080p window on a 4K screen");
    check(!gamePictureSmaller(0, 0, 3840, 2160, 3840, 2160), "a full screen game is left alone");
    check(!gamePictureSmaller(-2, -29, 3844, 2189, 3840, 2160), "so is one whose frame is not removed yet");
    check(gamePictureSmaller(-76, 58, 3840, 2160, 3840, 2160), "a full size game whose title bar stays hangs off the screen");
    check(gamePictureSmaller(2, 58, 3840, 2160, 3840, 2160), "downwards only too");
    check(!gamePictureSmaller(3, -3, 3838, 2158, 3840, 2160), "a few pixels are not worth blocking the mouse");
    check(!gamePictureSmaller(640, 0, 3840, 2160, 5120, 2160), "16:9 centred on an ultrawide already fits");
    check(gamePictureSmaller(0, 0, 3840, 2160, 5120, 2160), "but not in its corner");
    check(gamePictureSmaller(0, 360, 3840, 1440, 3840, 2160) == false, "a full width film shape already fits");
    check(!gamePictureSmaller(0, 0, 0, 0, 3840, 2160), "an unknown size changes nothing");
    for (int mode = 2; mode <= 6; ++mode)
        check(gameViewportScaled(false, mode), "explicit transforms cannot use absolute mouse passthrough");

    studio::engine::PreviewView view;
    view.mode = 3;
    const auto stretched = view.renderedSize(1920, 1080, 800, 600);
    check(stretched.first == 1920 && stretched.second == 1080, "stretch fills both monitor dimensions");
    const auto corner = view.sourcePoint(1920, 1080, 1920, 1080, 800, 600);
    check(corner.first == 1 && corner.second == 1, "stretch retains the bottom-right source corner");
    view.mode = 2;
    const auto filled = view.renderedSize(1920, 1080, 800, 600);
    check(filled.first >= 1920 && filled.second >= 1080, "fill covers the monitor and may crop");
    view.mode = 0;
    const auto portrait = view.renderedSize(1920, 1080, 600, 900);
    check(std::abs(portrait.first - 720) < .01 && portrait.second == 1080,
          "portrait source fits with the resized aspect rather than the opening aspect");
    std::cout << "Game mode policy: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
