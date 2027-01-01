#pragma once

namespace studio::ui {
// Scaled output must not pass absolute mouse positions to an unscaled window.
// Keyboard/gamepad input can still belong to the foreground capture target.
enum class GameInputMode { Off, Panel, Through, Scaled };

// aspectMode 1 (original pixels) keeps the picture exactly over the game: the choice for
// games played with a visible pointer, since clicks then land where they are seen.
constexpr bool gameViewportScaled(bool fill, int aspectMode, bool smaller = false) {
    return fill || aspectMode > 1 || (aspectMode == 0 && smaller);
}

// The game's picture (x, y, w, h from the screen's corner) leaves room on a screen of
// screenW x screenH, or hangs off it: shown as large as it fits, centred. A window as large as the
// screen hangs off when it keeps its title bar, which nothing can remove on a program run as
// administrator. False when it already sits where it would be shown: clicks keep going through.
constexpr bool gamePictureSmaller(int x, int y, int w, int h, int screenW, int screenH) {
    constexpr int slack = 8;
    if (w < 16 || h < 16 || screenW < 16 || screenH < 16) return false;
    const double byWidth = double(screenW) / w, byHeight = double(screenH) / h;
    const double scale = byWidth < byHeight ? byWidth : byHeight;
    if (w >= screenW - slack && h >= screenH - slack)
        return x < -slack - (w - screenW) || x > slack || y < -slack - (h - screenH) || y > slack;
    const auto near8 = [](double a, double b) { return a - b <= slack && b - a <= slack; };
    return !(near8(w * scale, w) && near8(h * scale, h) && near8(x, (screenW - w) / 2.0) && near8(y, (screenH - h) / 2.0));
}

constexpr GameInputMode gameInputMode(bool session, bool fullscreen, bool refused,
                                     bool panel, bool scaled) {
    // Opening a source is sufficient; feature initialization is not an entry delay.
    if (!session || !fullscreen || refused) return GameInputMode::Off;
    if (panel) return GameInputMode::Panel;
    return scaled ? GameInputMode::Scaled : GameInputMode::Through;
}
}
