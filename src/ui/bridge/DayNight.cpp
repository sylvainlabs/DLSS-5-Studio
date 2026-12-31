// SPDX-License-Identifier: GPL-3.0-only
// 光线自适应 (DayNightPanel.qml): follows the brightness of the captured picture. Automatic: the
// user's own settings stay, the shadows of a dark scene are kept from turning grey (DarkGuard.h).
// Presets: between one for bright and one for dark scenes, gradually when only live values
// differ (PresetBlend.h).
#include "../QmlPlayerBridge_p.h"
#include "studio/engine/PresetBlend.h"
#include "studio/pipeline/DarkGuard.h"
#include <QTimer>

namespace studio::ui {
namespace {
constexpr int tickMs = 250;
const engine::PresetEntry* findPreset(const std::vector<engine::PresetEntry>& entries, const QString& name) {
    const auto wanted = wideOf(name);
    const auto it = std::ranges::find_if(entries, [&](const auto& e) { return e.name == wanted; });
    return name.isEmpty() || it == entries.end() ? nullptr : &*it;
}
}

QString QmlPlayerBridge::dayNightObstacle() const {
    const auto options = impl_->prefs.value("dayNight").toMap();
    return presetFadeObstacle(options.value("day").toString(), options.value("night").toString());
}
QString QmlPlayerBridge::presetFadeObstacle(const QString& a, const QString& b) const {
    const auto& entries = impl_->facade.presets().entries();
    const auto *day = findPreset(entries, a), *night = findPreset(entries, b);
    if (!day || !night) return {};
    using O = engine::BlendObstacle;
    switch (engine::blendObstacle(*day, *night)) {
    case O::None: return {};
    case O::NodeMode: return tr("节点预设不支持渐变");
    case O::Contents: return tr("两个预设保存的内容不同");
    case O::Stages: return tr("两个预设的 NR 层数或启用的步骤不同");
    case O::NrModel: return tr("两个预设的 NR 模型或风格不同");
    case O::NrSize: return tr("两个预设的 NR 尺寸不同");
    case O::FrameGeneration: return tr("两个预设的补帧设置不同");
    case O::Other: return tr("两个预设还有其他需要重建的设置不同");
    }
    return {};
}

QVariantMap QmlPlayerBridge::dayNight() const {
    const auto saved = impl_->prefs.value("dayNight").toMap();
    const auto& entries = impl_->facade.presets().entries();
    const bool automatic = saved.value("mode", "auto").toString() != QLatin1String("presets");
    const bool ready = automatic || (findPreset(entries, saved.value("day").toString()) && findPreset(entries, saved.value("night").toString()));
    // What the detection does right now, and the preset on the picture.
    const double brightness = impl_->dayNightBrightness(), remaining = impl_->dayNight.remaining();
    const int step = impl_->dayNightApplied;
    const bool enabled = dayNightEnabled();
    const QString phase = !enabled ? QStringLiteral("off") : !ready ? QStringLiteral("unready") : impl_->dayNightHold ? QStringLiteral("paused")
        : brightness < 0 ? QStringLiteral("nosource") : !automatic && step < 0 ? QStringLiteral("measuring") : remaining > 0 ? QStringLiteral("pending")
        : impl_->dayNight.moving(brightness) ? QStringLiteral("moving") : QStringLiteral("active");
    const QString applied = automatic ? QStringLiteral("auto") : !enabled || !ready || step < 0 ? QStringLiteral("none") : step == 0 ? QStringLiteral("day") : step == 25 ? QStringLiteral("night")
        : impl_->dayNight.smooth ? QStringLiteral("mix") : step >= 13 ? QStringLiteral("night") : QStringLiteral("day");
    return {{"phase", phase}, {"applied", applied}, {"remaining", remaining},
            {"enabled", enabled}, {"mode", automatic ? "auto" : "presets"}, {"strength", saved.value("strength", 70)},
            {"reduced", 100 * double(pipeline::darkGuard().load())}, {"smooth", saved.value("smooth", true)},
            {"day", saved.value("day").toString()}, {"night", saved.value("night").toString()},
            {"threshold", saved.value("threshold", 22)}, {"delay", saved.value("delay", 4)}, {"ready", ready},
            {"brightness", brightness}, {"weight", impl_->dayNight.weight()}, {"obstacle", dayNightObstacle()}};
}

bool QmlPlayerBridge::setDayNightOption(const QString& key, const QVariant& value) {
    auto saved = impl_->prefs.value("dayNight").toMap();
    if (key == QLatin1String("mode")) {
        const auto mode = value.toString();
        if (mode != QLatin1String("auto") && mode != QLatin1String("presets")) return false;
        saved[key] = mode;
    } else if (key == QLatin1String("strength")) saved[key] = std::clamp(value.toDouble(), 10.0, 100.0);
    else if (key == QLatin1String("enabled") || key == QLatin1String("smooth")) saved[key] = value.toBool();
    else if (key == QLatin1String("day") || key == QLatin1String("night")) saved[key] = value.toString();
    else if (key == QLatin1String("threshold")) saved[key] = std::clamp(value.toDouble(), 5.0, 60.0);
    else if (key == QLatin1String("delay")) saved[key] = std::clamp(value.toDouble(), 1.0, 30.0);
    else return false;
    if (!saved.contains("mode")) { saved["mode"] = "auto"; if (key != QLatin1String("enabled")) saved["enabled"] = true; }
    impl_->prefs["dayNight"] = saved;
    impl_->savePrefs();
    impl_->dayNight.restart();
    impl_->dayNightApplied = -1;
    emit dayNightChanged();
    return true;
}

void QmlPlayerBridge::setDayNightHold(bool hold) {
    impl_->dayNightHold = hold;
    if (!hold) impl_->dayNightApplied = -1;
    emit dayNightChanged();
}

// On from the start. A choice saved by the older version, which only knew presets, does not count.
bool QmlPlayerBridge::dayNightEnabled() const {
    const auto saved = impl_->prefs.value("dayNight").toMap();
    return !saved.contains("mode") || saved.value("enabled", true).toBool();
}

void QmlPlayerBridge::startDayNight() {
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { tickDayNight(); });
    timer->start(tickMs);
    auto* second = new QTimer(this);
    connect(second, &QTimer::timeout, this, [this] { tickStutter(); tickGameLimit(); });
    second->start(1000);
}

void QmlPlayerBridge::tickDayNight() {
    auto& i = *impl_;
    tickLastPictures();
    const auto options = i.prefs.value("dayNight").toMap();
    const double brightness = i.dayNightBrightness();
    if (std::abs(brightness - i.dayNightShown) >= 0.5) { i.dayNightShown = brightness; emit dayNightChanged(); }
    if (std::abs(gameFps() - i.gameFpsShown) >= 0.5) { i.gameFpsShown = gameFps(); emit pacingProfileChanged(); }
    const bool automatic = options.value("mode", "auto").toString() != QLatin1String("presets");
    // A test measures the settings themselves; without a measurement what is there holds.
    if (!automatic || !dayNightEnabled() || i.dayNightHold || !i.snapshot.running) {
        if (pipeline::darkGuard().exchange(0) > 0) { i.dayNight.restart(); emit dayNightChanged(); }
        if (automatic) return;
    }
    if (!dayNightEnabled() || i.dayNightHold || brightness < 0 || applying()) return;
    if (automatic) {
        i.dayNight.smooth = true;
        i.dayNight.threshold = options.value("threshold", 22).toDouble();
        i.dayNight.delay = options.value("delay", 4).toDouble();
        const float guard = float(i.dayNight.update(brightness, tickMs / 1000.0) * std::clamp(options.value("strength", 70).toDouble(), 10.0, 100.0) / 100);
        if (std::abs(guard - pipeline::darkGuard().load()) < 0.002f) return;
        const bool was = pipeline::darkGuard().exchange(guard) > 0.35f;
        if (was != (guard > 0.35f)) studio::log::info("adaptive-light", std::format("guard={:.2f} brightness={:.1f}", guard, brightness));
        emit dayNightChanged();
        return;
    }
    const auto& entries = i.facade.presets().entries();
    const auto *day = findPreset(entries, options.value("day").toString()), *night = findPreset(entries, options.value("night").toString());
    if (!day || !night || day->kind != i.chain.mode || night->kind != i.chain.mode) return;
    const bool smooth = options.value("smooth", true).toBool() && engine::blendObstacle(*day, *night) == engine::BlendObstacle::None;
    i.dayNight.smooth = smooth;
    i.dayNight.threshold = options.value("threshold", 22).toDouble();
    i.dayNight.delay = options.value("delay", 4).toDouble();
    // Steps of 4 %: small enough not to show, few enough not to flood the engine.
    const double before = i.dayNight.remaining(), weight = i.dayNight.update(brightness, tickMs / 1000.0);
    if (std::ceil(before) != std::ceil(i.dayNight.remaining())) emit dayNightChanged();
    const int step = int(std::lround(weight * 25));
    if (step == i.dayNightApplied) return;
    const auto entry = smooth ? engine::blendPresets(*day, *night, float(step) / 25) : step >= 13 ? *night : *day;
    if (!applyPreset(entry, true)) { i.dayNightApplied = step; return; }
    if (i.dayNightApplied < 0 || step == 0 || step == 25)
        studio::log::info("day-night", std::format("night={}% brightness={:.1f} smooth={}", step * 4, brightness, smooth));
    i.dayNightApplied = step;
    emit dayNightChanged();
}
}
