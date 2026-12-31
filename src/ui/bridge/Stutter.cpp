// SPDX-License-Identifier: GPL-3.0-only
// 流畅度 (ProStutterPanel.qml): the live stutter analysis in words, and the automatic correction.
// Only settings that cost no picture quality are touched; the rest is advice.
#include "../QmlPlayerBridge_p.h"
#include "studio/diagnostics/DiagnosticTrace.h"
#include "studio/gfx/GpuSchedulingPriority.h"

namespace studio::ui {
namespace {
using diagnostics::StutterCause;
using diagnostics::StutterStep;
QString causeId(StutterCause c) {
    static constexpr const char* ids[] = {"none", "gameRate", "gameHitch", "gpuShared", "gpuOurs", "rebuild", "engine", "display"};
    return QLatin1String(ids[size_t(c)]);
}
QString stepId(StutterStep s) {
    static constexpr const char* ids[] = {"none", "priority", "equal", "faster", "fewer"};
    return QLatin1String(ids[size_t(s)]);
}
}

QVariantMap QmlPlayerBridge::stutter() const {
    const auto& i = *impl_;
    const auto& r = i.stutter;
    const bool live = i.snapshot.running && !i.snapshot.failed && isCapture();
    const bool automatic = i.prefBool("stutterAuto", true);
    QVariantMap counts;
    for (size_t c = 1; c < r.counts.size(); ++c) if (r.counts[c]) counts[causeId(StutterCause(c))] = r.counts[c];
    return {{"phase", !live ? "off" : !r.ready ? "measuring" : r.active ? "rough" : r.perMinute >= 2 ? "some" : "smooth"},
            {"cause", causeId(r.cause)}, {"gameFps", r.gameFps}, {"targetFps", r.targetFps}, {"shownFps", r.shownFps},
            {"perMinute", r.perMinute}, {"uneven", r.unevenPercent}, {"since", r.sinceSeconds}, {"counts", counts},
            {"workMs", r.workMs}, {"budgetMs", r.budgetMs}, {"samePc", sourceKind() == QLatin1String("screen")},
            {"gpu", r.system.gpu}, {"gpuSelf", r.system.gpuSelf}, {"gpuGame", r.system.gpuGame}, {"gpuOther", r.system.gpuOther},
            {"otherName", QString::fromStdString(r.system.otherName)}, {"cpu", r.system.cpu},
            {"powerLimited", r.system.powerLimited}, {"thermalLimited", r.system.thermalLimited},
            {"vrr", i.snapshot.displayVrr >= 4}, {"auto", automatic}, {"trying", stepId(i.stutterFix.trying())},
            {"exhausted", i.stutterFix.exhausted()}, {"done", i.stutterDone}};
}

QVariantList QmlPlayerBridge::stutterHistory(int seconds) const {
    QVariantList out;
    const auto& h = impl_->stutter.history;
    for (size_t i = h.size() > size_t(std::max(0, seconds)) ? h.size() - size_t(std::max(0, seconds)) : 0; i < h.size(); ++i)
        out.append(QVariantMap{{"fps", h[i].gameFps}, {"hitches", h[i].hitches}, {"cause", causeId(h[i].cause)}});
    return out;
}

void QmlPlayerBridge::setStutterAuto(bool on) {
    impl_->prefs["stutterAuto"] = on;
    impl_->savePrefs();
    if (!on && impl_->stutterFix.trying() != StutterStep::None) undoStutterStep();
    impl_->stutterFix.reset();
    emit stutterChanged();
}
void QmlPlayerBridge::retryStutterFix() {
    if (impl_->stutterFix.trying() != StutterStep::None) return;
    impl_->stutterFix.reset(); impl_->stutterDone.clear();
    emit stutterChanged();
}

void QmlPlayerBridge::undoStutterStep() {
    switch (impl_->stutterFix.trying()) {
    case StutterStep::GpuPriority: case StutterStep::GpuEqual: applyPreference(QStringLiteral("gpuPriority")); break;
    case StutterStep::FasterFrames: setVfgQuality(impl_->stutterWas); break;
    case StutterStep::FewerFrames: setFgMultiplier(impl_->stutterWas); break;
    default: break;
    }
}

void QmlPlayerBridge::tickStutter() {
    auto& i = *impl_;
    const bool live = i.snapshot.running && !i.snapshot.failed && isCapture();
    if (!live) {
        if (!i.loadSampler.running() && i.stutterSession == 0) return;
        // A step nobody could judge does not outlive its game.
        if (i.stutterFix.trying() != StutterStep::None) undoStutterStep();
        applyPreference(QStringLiteral("gpuPriority")); // what a step left behind for this game only
        i.loadSampler.stop(); i.stutterFix.reset(); i.stutterSession = 0; emit stutterChanged();
        return; // the last analysis stays readable
    }
    if (i.stutterSession != i.snapshot.sessionId) {
        if (i.stutterFix.trying() != StutterStep::None) undoStutterStep();
        i.stutterFix.reset(); i.stutterDone.clear(); i.stutterSession = i.snapshot.sessionId;
    }
    applyAutomaticGpuPriority();
    i.loadSampler.start();
    i.stutter = diagnostics::stutterMonitor().report(diagnostics::traceHostNow());
    const auto& r = i.stutter;
    if (++i.stutterTicks % 30 == 0 && r.ready)
        studio::log::info("stutter", std::format("active={} cause={} perMinute={:.1f} gameFps={:.2f} targetFps={:.2f} shownFps={:.1f} uneven={:.1f} workMs={:.2f} budgetMs={:.2f} gpu={:.0f} self={:.0f} game={:.0f} other={:.0f} cpu={:.0f} clock={:.0f} power={} thermal={} trying={}",
            r.active, causeId(r.cause).toStdString(), r.perMinute, r.gameFps, r.targetFps, r.shownFps, r.unevenPercent, r.workMs, r.budgetMs,
            r.system.gpu, r.system.gpuSelf, r.system.gpuGame, r.system.gpuOther, r.system.cpu, r.system.clockMhz, r.system.powerLimited, r.system.thermalLimited,
            stepId(i.stutterFix.trying()).toStdString()));
    // Tests run on settings of their own, and a rebuild is not a moment to judge.
    if (i.prefBool("stutterAuto", true) && !i.dayNightHold && !applying() && !paused()) {
        const auto s = settings();
        const auto priority = gfx::gpuPriorityStatus();
        diagnostics::StutterFixContext c;
        const bool samePc = sourceKind() == QLatin1String("screen"); // a console does not share this card
        c.canPriority = samePc && priority.requested == gfx::GpuPriority::Realtime;
        c.canEqual = samePc && int(priority.requested) > int(gfx::GpuPriority::Normal);
        c.canFaster = fgActive() && s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality != 0 && primaryGpuVendor() == 0x10deu;
        c.canFewer = fgActive() && s.multiplier > 2;
        const auto trying = i.stutterFix.trying();
        const auto d = i.stutterFix.update(r, c, 1);
        using Act = diagnostics::StutterFix::Act;
        if (d.act == Act::Apply) {
            switch (d.step) {
            case StutterStep::GpuPriority: i.stutterWas = int(priority.requested); gfx::requestGpuPriority(gfx::GpuPriority::High, false); break;
            case StutterStep::GpuEqual: i.stutterWas = int(priority.requested); gfx::requestGpuPriority(gfx::GpuPriority::Normal, false); break;
            case StutterStep::FasterFrames: i.stutterWas = int(s.vfgQuality); setVfgQuality(s.vfgQuality == 2 ? 1 : 0); break;
            case StutterStep::FewerFrames: i.stutterWas = int(s.multiplier); setFgMultiplier(int(s.multiplier) - 1); break;
            default: break;
            }
        } else if (d.act == Act::Revert) {
            // The decision is taken: update() already forgot the step.
            switch (trying) {
            case StutterStep::GpuPriority: case StutterStep::GpuEqual: applyPreference(QStringLiteral("gpuPriority")); break;
            case StutterStep::FasterFrames: setVfgQuality(i.stutterWas); break;
            case StutterStep::FewerFrames: setFgMultiplier(i.stutterWas); break;
            default: break;
            }
        } else if (d.act == Act::Keep && (d.step == StutterStep::GpuPriority || d.step == StutterStep::GpuEqual) && gpuPriorityMode() == QLatin1String("auto")) {
            // Nobody chose the priority by hand: what helped stays for the next time.
            i.prefs["gpuPriority"] = d.step == StutterStep::GpuPriority ? QStringLiteral("high") : QStringLiteral("normal");
            i.savePrefs(); emit preferencesChanged();
        }
        if (d.act == Act::Keep || d.act == Act::Revert) i.stutterDone.append(QVariantMap{{"step", stepId(d.step)}, {"kept", d.act == Act::Keep}});
        if (d.act != Act::Nothing)
            studio::log::info("stutter-fix", std::format("{} step={} before={:.2f} after={:.2f}", d.act == Act::Apply ? "apply" : d.act == Act::Keep ? "keep" : "revert", stepId(d.step).toStdString(), d.before, d.after));
    }
    emit stutterChanged();
}
}
