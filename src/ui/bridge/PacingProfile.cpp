// SPDX-License-Identifier: GPL-3.0-only
// FPS 模式: one choice instead of six switches. "free" aims at the display refresh, "cap" at a
// fixed output rate; both measure the game and pick the multiplier for every pair. "manual" puts
// the settings from before back.
#include "../QmlPlayerBridge_p.h"

namespace studio::ui {
namespace {
constexpr int kMostFrames = 6; // above this the generated frames cost more than they show
}
double QmlPlayerBridge::gameFps() const {
    const auto& s = impl_->snapshot;
    if (!s.running || s.failed) return 0;
    return s.screenGameFps > 0 ? s.screenGameFps : 0;
}
QVariantMap QmlPlayerBridge::pacingProfile() const {
    const auto saved = impl_->prefs.value("pacingProfile").toMap();
    const auto mode = saved.value("mode", "manual").toString();
    const double refresh = impl_->displayRefreshHz > 1 ? impl_->displayRefreshHz : 60;
    const int fps = saved.value("fps", 60).toInt();
    const double target = mode == QLatin1String("cap") ? std::min(double(fps), refresh) : refresh;
    // Game rates that fill the target exactly: every shown frame then stays up equally long.
    QVariantList exact;
    for (int m = 2; m <= 4; ++m) exact << QVariantMap{{"multiplier", m}, {"fps", target / m}};
    return {{"mode", mode}, {"fps", fps}, {"target", target}, {"game", gameFps()}, {"exact", exact}};
}
bool QmlPlayerBridge::setPacingProfile(const QString& mode, int fps) {
    auto& i = *impl_;
    auto saved = i.prefs.value("pacingProfile").toMap();
    const auto before = saved.value("mode", "manual").toString();
    if (mode == QLatin1String("manual")) {
        if (before == mode) return true;
        const auto own = saved.value("own").toMap();
        saved = {{"mode", mode}, {"fps", saved.value("fps", 60)}};
        i.prefs["pacingProfile"] = saved; i.savePrefs();
        if (!own.isEmpty()) {
            setFgAdaptive(own.value("adaptive").toBool()); setPacingRepair(own.value("repair").toBool());
            setVfgAutoRegulate(own.value("regulate").toBool()); setVariableRefresh(own.value("vrr").toBool());
            setOutputRateMode(own.value("rateMode").toInt()); setOutputCustomFps(own.value("rate", 60.0).toDouble());
            setFgMultiplier(own.value("multiplier", 2).toInt()); setFgEnabled(own.value("fg").toBool());
            if (own.contains("content")) { setContentRate(own.value("content").toInt()); setFgSmooth(own.value("smooth").toBool()); }
        }
        emit pacingProfileChanged();
        return true;
    }
    const bool cap = mode == QLatin1String("cap");
    if (!cap && mode != QLatin1String("free")) return false;
    if (before == QLatin1String("manual"))
        saved["own"] = QVariantMap{{"adaptive", fgAdaptive()}, {"repair", pacingRepair()}, {"regulate", vfgAutoRegulate()}, {"vrr", variableRefresh()},
                                   {"rateMode", outputRateMode()}, {"rate", outputCustomFps()}, {"multiplier", fgMultiplier()}, {"fg", fgEnabled()}, {"content", contentRate()}, {"smooth", fgSmooth()}};
    if (fps > 0) saved["fps"] = std::clamp(fps, 30, 480);
    saved["mode"] = mode;
    i.prefs["pacingProfile"] = saved; i.savePrefs();
    const double refresh = i.displayRefreshHz > 1 ? i.displayRefreshHz : 60;
    const double target = cap ? std::min(double(saved.value("fps", 60).toInt()), refresh) : refresh;
    const double game = gameFps() > 0 ? gameFps() : sourceFps() > 0 ? sourceFps() : 30;
    // A ceiling: every pair uses the multiplier that lands closest to the target. Adaptive
    // needs one above 2X; the extra room also covers a game that drops.
    const int most = std::min(kMostFrames, fgMaxMultiplier());
    const int ceiling = most < 3 ? most : std::clamp(int(std::lround(target / game)) + 1, 3, std::max(3, most));
    setFgMultiplier(ceiling);
    setFgEnabled(true);
    setFgAdaptive(true); setPacingRepair(true); setVfgAutoRegulate(true);
    if (vrrState() >= 2) setVariableRefresh(true);
    if (cap) { setOutputCustomFps(target); setOutputRateMode(2); } else setOutputRateMode(1);
    if (sourceKind() == QLatin1String("capture") || sourceKind() == QLatin1String("screen")) setContentRate(int(engine::ContentRate::Auto));
    studio::log::info("pacing-profile", std::format("mode={} target={:.2f} game={:.2f} ceiling={}X", cap ? "cap" : "free", target, game, ceiling));
    emit pacingProfileChanged();
    return true;
}
}
