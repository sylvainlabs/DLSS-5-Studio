// SPDX-License-Identifier: GPL-3.0-only
// 流畅度 (ProStutterPanel.qml): the live stutter analysis in words, and the stutter test.
// Only settings that cost no picture quality are tried; the rest is advice. Nothing changes by
// itself: the test puts everything back and its recommendation waits for the user.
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
    const auto& t = i.stutterTest;
    using Phase = diagnostics::StutterTest::Phase;
    QVariantList tried, recommended;
    for (const auto& e : t.tried()) tried.append(QVariantMap{{"step", stepId(e.step)}, {"helped", e.helped}});
    for (const auto e : t.recommended()) recommended.append(stepId(e));
    const auto numbers = [](const diagnostics::StutterTest::Measure& m) { return QVariantMap{{"perMinute", m.perMinute}, {"gameFps", m.gameFps}, {"shownFps", m.shownFps}}; };
    const QVariantMap test{{"phase", t.phase() == Phase::Baseline ? "baseline" : t.phase() == Phase::Trying ? "trying" : t.phase() == Phase::Done ? "done" : "idle"},
        {"step", stepId(t.trying())}, {"progress", t.progress()}, {"left", t.secondsLeft()}, {"tried", tried}, {"recommended", recommended},
        {"before", numbers(t.before())}, {"after", numbers(t.after())}, {"smooth", t.wasSmooth()}, {"applied", i.stutterApplied}};
    QVariantMap counts;
    for (size_t c = 1; c < r.counts.size(); ++c) if (r.counts[c]) counts[causeId(StutterCause(c))] = r.counts[c];
    return {{"phase", !live ? "off" : !r.ready ? "measuring" : r.active ? "rough" : r.perMinute >= 2 ? "some" : "smooth"},
            {"cause", causeId(r.cause)}, {"gameFps", r.gameFps}, {"targetFps", r.targetFps}, {"shownFps", r.shownFps},
            {"perMinute", r.perMinute}, {"uneven", r.unevenPercent}, {"since", r.sinceSeconds}, {"counts", counts},
            {"workMs", r.workMs}, {"budgetMs", r.budgetMs}, {"samePc", sourceKind() == QLatin1String("screen")},
            {"gpu", r.system.gpu}, {"gpuSelf", r.system.gpuSelf}, {"gpuGame", r.system.gpuGame}, {"gpuOther", r.system.gpuOther},
            {"otherName", QString::fromStdString(r.system.otherName)}, {"cpu", r.system.cpu},
            {"powerLimited", r.system.powerLimited}, {"thermalLimited", r.system.thermalLimited},
            {"vrr", i.snapshot.displayVrr >= 4}, {"test", test}};
}

QVariantList QmlPlayerBridge::stutterHistory(int seconds) const {
    QVariantList out;
    const auto& h = impl_->stutter.history;
    for (size_t i = h.size() > size_t(std::max(0, seconds)) ? h.size() - size_t(std::max(0, seconds)) : 0; i < h.size(); ++i)
        out.append(QVariantMap{{"fps", h[i].gameFps}, {"hitches", h[i].hitches}, {"cause", causeId(h[i].cause)}});
    return out;
}

bool QmlPlayerBridge::applyStutterStep(diagnostics::StutterStep step) {
    auto& i = *impl_;
    Impl::StutterChange change{step};
    const auto s = settings();
    switch (step) {
    case StutterStep::GpuPriority: case StutterStep::GpuEqual: {
        const auto priority = gfx::gpuPriorityStatus();
        const auto wanted = step == StutterStep::GpuPriority ? gfx::GpuPriority::High : gfx::GpuPriority::Normal;
        change.was = int(priority.requested); change.automatic = priority.automatic; change.set = int(wanted);
        i.stutterChanges.push_back(change);
        gfx::requestGpuPriority(wanted, false);
        return true;
    }
    case StutterStep::FasterFrames:
        change.was = int(s.vfgQuality); change.set = s.vfgQuality == 2 ? 1 : 0;
        i.stutterChanges.push_back(change); setVfgQuality(change.set);
        return true;
    case StutterStep::FewerFrames:
        change.was = int(s.multiplier); change.set = int(s.multiplier) - 1;
        i.stutterChanges.push_back(change); setFgMultiplier(change.set);
        return true;
    default: return false;
    }
}

// Newest first. A value the user changed meanwhile is theirs and stays.
void QmlPlayerBridge::undoStutterStep(bool all) {
    auto& i = *impl_;
    while (!i.stutterChanges.empty()) {
        const auto c = i.stutterChanges.back();
        i.stutterChanges.pop_back();
        switch (c.step) {
        case StutterStep::GpuPriority: case StutterStep::GpuEqual:
            if (int(gfx::gpuPriorityStatus().requested) != c.set) break;
            if (c.automatic) applyPreference(QStringLiteral("gpuPriority"));
            else gfx::requestGpuPriority(gfx::GpuPriority(c.was), false);
            break;
        case StutterStep::FasterFrames: if (int(settings().vfgQuality) == c.set) setVfgQuality(c.was); break;
        case StutterStep::FewerFrames: if (int(settings().multiplier) == c.set) setFgMultiplier(c.was); break;
        default: break;
        }
        if (!all) return;
    }
}

bool QmlPlayerBridge::startStutterTest() {
    auto& i = *impl_;
    if (!i.snapshot.running || i.snapshot.failed || !isCapture() || i.dayNightHold || i.stutterTest.running()) return false;
    const auto s = settings();
    const auto priority = gfx::gpuPriorityStatus();
    const bool samePc = sourceKind() == QLatin1String("screen"); // a console does not share this card
    std::vector<StutterStep> steps;
    // Letting the game go first costs nothing, so it comes first.
    if (samePc && priority.requested == gfx::GpuPriority::Realtime) steps.push_back(StutterStep::GpuPriority);
    if (samePc && int(priority.requested) > int(gfx::GpuPriority::Normal)) steps.push_back(StutterStep::GpuEqual);
    if (fgActive() && s.frameGenerationBackend == engine::FrameGenerationBackend::Vfg && s.vfgQuality != 0 && primaryGpuVendor() == 0x10deu) steps.push_back(StutterStep::FasterFrames);
    if (fgActive() && s.multiplier > 2) steps.push_back(StutterStep::FewerFrames);
    i.stutterApplied = false;
    i.stutterTest.begin(std::move(steps));
    studio::log::info("stutter-test", "start");
    emit stutterChanged();
    return true;
}

void QmlPlayerBridge::stopStutterTest() {
    undoStutterStep(true);
    impl_->stutterTest.reset();
    impl_->stutterApplied = false;
    studio::log::info("stutter-test", "stop: everything put back");
    emit stutterChanged();
}

bool QmlPlayerBridge::applyStutterTest() {
    auto& i = *impl_;
    const auto steps = i.stutterTest.recommended();
    if (steps.empty() || i.stutterApplied) return false;
    for (const auto step : steps) {
        const auto s = settings();
        switch (step) {
        case StutterStep::GpuPriority: case StutterStep::GpuEqual:
            setPreference(QStringLiteral("gpuPriority"), step == StutterStep::GpuPriority ? QStringLiteral("high") : QStringLiteral("normal"));
            break;
        case StutterStep::FasterFrames: if (s.vfgQuality != 0) setVfgQuality(s.vfgQuality == 2 ? 1 : 0); break;
        case StutterStep::FewerFrames: if (s.multiplier > 2) setFgMultiplier(int(s.multiplier) - 1); break;
        default: break;
        }
    }
    i.stutterApplied = true;
    studio::log::info("stutter-test", std::format("applied {} step(s)", steps.size()));
    emit stutterChanged();
    return true;
}

void QmlPlayerBridge::tickStutter() {
    auto& i = *impl_;
    const bool live = i.snapshot.running && !i.snapshot.failed && isCapture();
    if (!live) {
        if (!i.loadSampler.running() && i.stutterSession == 0) return;
        if (i.stutterTest.running()) stopStutterTest(); // nobody can judge it any more
        i.loadSampler.stop(); i.stutterSession = 0; emit stutterChanged();
        return; // the last analysis stays readable
    }
    if (i.stutterSession != i.snapshot.sessionId) {
        undoStutterStep(true); i.stutterTest.reset(); i.stutterApplied = false; i.stutterSession = i.snapshot.sessionId;
    }
    applyAutomaticGpuPriority();
    i.loadSampler.start();
    i.stutter = diagnostics::stutterMonitor().report(diagnostics::traceHostNow());
    const auto& r = i.stutter;
    if (++i.stutterTicks % 30 == 0 && r.ready)
        studio::log::info("stutter", std::format("active={} cause={} perMinute={:.1f} gameFps={:.2f} targetFps={:.2f} shownFps={:.1f} uneven={:.1f} workMs={:.2f} budgetMs={:.2f} gpu={:.0f} self={:.0f} game={:.0f} other={:.0f} cpu={:.0f} clock={:.0f} power={} thermal={} trying={}",
            r.active, causeId(r.cause).toStdString(), r.perMinute, r.gameFps, r.targetFps, r.shownFps, r.unevenPercent, r.workMs, r.budgetMs,
            r.system.gpu, r.system.gpuSelf, r.system.gpuGame, r.system.gpuOther, r.system.cpu, r.system.clockMhz, r.system.powerLimited, r.system.thermalLimited,
            stepId(i.stutterTest.trying()).toStdString()));
    if (i.stutterTest.running() && !applying()) {
        const bool moving = !paused() && !r.history.empty() && r.history.back().gameFps > 0;
        const auto d = i.stutterTest.update(r, moving, 1);
        using Act = diagnostics::StutterTest::Act;
        if (d.act == Act::Apply) applyStutterStep(d.step);
        else if (d.act == Act::Undo) undoStutterStep();
        else if (d.act == Act::Finish) undoStutterStep(true); // as it was; the user decides
        if (d.act != Act::Nothing)
            studio::log::info("stutter-test", std::format("{} step={} before={:.2f} after={:.2f}", d.act == Act::Apply ? "try" : d.act == Act::Keep ? "helps" : d.act == Act::Undo ? "undo" : "finish", stepId(d.step).toStdString(), d.before, d.after));
    }
    emit stutterChanged();
}
}
