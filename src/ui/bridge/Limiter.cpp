// SPDX-License-Identifier: GPL-3.0-only
// The captured game's frame rate limit (GameLimiter.h), for games without one of their own.
#include "../QmlPlayerBridge_p.h"
#include "studio/diagnostics/StutterMonitor.h"
#include <QDesktopServices>
#include <QFileInfo>
#include <QTimer>
#include <QUrl>
#include <QPointer>
#include <thread>

namespace studio::ui {
namespace {
QString programOf(DWORD pid) {
    QString name;
    if (const HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr) {
        wchar_t text[1024]{}; DWORD size = 1024;
        if (QueryFullProcessImageNameW(p, 0, text, &size)) name = QFileInfo(QString::fromWCharArray(text)).fileName();
        CloseHandle(p);
    }
    return name;
}
}

QString QmlPlayerBridge::limitMethod() const {
    const auto wanted = impl_->prefString("limiterMethod");
    if (wanted == QLatin1String("riva") || wanted == QLatin1String("own")) return wanted;
    return limiter::rivaTunerRunning() && !limiter::rivaTunerDirectory().empty() ? QStringLiteral("riva") : QStringLiteral("own");
}
QVariantMap QmlPlayerBridge::gameLimit() const {
    const auto& i = *impl_;
    auto out = i.limit;
    out["target"] = i.limitProgram;
    out["antiCheat"] = i.limitAntiCheat;
    out["busy"] = i.limitBusy;
    const auto choice = i.prefString("limiterMethod");
    out["choice"] = choice.isEmpty() ? QStringLiteral("auto") : choice;
    out["next"] = limitMethod();
    out["rivaRunning"] = limiter::rivaTunerRunning();
    out["rivaInstalled"] = !limiter::rivaTunerDirectory().empty();
    out["remembered"] = i.prefs.value("gameLimits").toMap().value(i.limitProgram).toInt();
    out["understood"] = i.prefs.value("limiterUnderstood").toStringList().contains(i.limitProgram);
    return out;
}
// Installed: started (Windows asks, it runs as administrator). Not installed: its author's page;
// what gets installed is the user's decision.
void QmlPlayerBridge::openRivaTuner() {
    const auto directory = QString::fromStdWString(limiter::rivaTunerDirectory());
    if (directory.isEmpty()) { QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.guru3d.com/download/rtss-rivatuner-statistics-server-download/"))); return; }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory + QStringLiteral("/RTSS.exe")))) emit notice(tr("无法启动 RivaTuner"), true);
    for (int ms : {1500, 4000, 9000}) QTimer::singleShot(ms, this, &QmlPlayerBridge::gameLimitChanged);
}
void QmlPlayerBridge::setGameLimitMethod(const QString& method) {
    if (method != QLatin1String("auto") && method != QLatin1String("riva") && method != QLatin1String("own")) return;
    if (impl_->limitBusy) return;
    if (impl_->limit.value("fps").toInt() > 0) setGameLimit(0);
    impl_->prefs["limiterMethod"] = method; impl_->savePrefs(); emit gameLimitChanged();
}

void QmlPlayerBridge::setGameLimit(int fps, bool understood) {
    auto& i = *impl_;
    if (i.limitBusy || i.limitProgram.isEmpty() || (fps != 0 && (fps < 15 || fps > 480))) return;
    const auto program = i.limitProgram;
    const auto was = i.limit.value("method").toString();
    const auto method = fps == 0 && !was.isEmpty() ? was : limitMethod();
    if (fps > 0 && method == QLatin1String("own")) {
        auto known = i.prefs.value("limiterUnderstood").toStringList();
        if (!known.contains(program)) {
            if (!understood) return; // the warning comes first
            known.append(program); i.prefs["limiterUnderstood"] = known;
        }
    }
    auto remembered = i.prefs.value("gameLimits").toMap();
    remembered[program] = fps; i.prefs["gameLimits"] = remembered; i.savePrefs();
    i.limitBusy = true; emit gameLimitChanged();
    const DWORD pid = i.limitPid;
    // Windows may ask the user first, and the game takes a moment.
    std::thread([self = QPointer<QmlPlayerBridge>(this), service = i.limiter, program, method, fps, pid] {
        limiter::Result r;
        {
            std::lock_guard lock(service->mutex);
            if (method == QLatin1String("riva")) { service->own.set(pid, 0); r = service->riva.set({program.toStdWString(), unsigned(fps)}); }
            else { service->riva.set({program.toStdWString(), 0}); r = service->own.set(pid, unsigned(fps)); }
        }
        QMetaObject::invokeMethod(qApp, [self, program, method, fps, r] {
            if (!self) return;
            using limiter::Result;
            const bool ok = r == Result::Done;
            static constexpr const char* reasons[] = {"", "declined", "failed", "elevated", "antiCheat", "noHook"};
            auto& i = *self->impl_;
            i.limitBusy = false;
            i.limit = {{"fps", ok ? fps : 0}, {"program", program}, {"method", ok && fps ? method : QString()}, {"error", QLatin1String(reasons[size_t(r)])}};
            studio::log::info("game-limit", std::format("method={} fps={} result={}", method.toStdString(), fps, int(r)));
            emit self->gameLimitChanged();
        });
    }).detach();
}

void QmlPlayerBridge::tickGameLimit() {
    auto& i = *impl_;
    // The game waits for a sign of life; a worker that holds the lock renews it itself.
    if (std::unique_lock lock(i.limiter->mutex, std::try_to_lock); lock) i.limiter->own.beat();
    const bool live = i.snapshot.running && !i.snapshot.failed && sourceKind() == QLatin1String("screen");
    DWORD pid = live ? diagnostics::stutterMonitor().gameProcess.load() : 0;
    // Before a capture: the window chosen in the picker.
    if (!live && i.screenPreviewer)
        for (const auto& t : i.screenList)
            if (t.kind == source::ScreenTargetKind::Window && QString::number(t.handle) == i.screenTarget) pid = t.processId;
    if (pid == 0) {
        if (i.limitProgram.isEmpty() || ++i.limitIdle < 10 || i.limitBusy) return; // opening the capture or a rebuild takes a moment
        const auto remembered = i.prefs.value("gameLimits");
        if (i.limit.value("fps").toInt() > 0) { setGameLimit(0); i.prefs["gameLimits"] = remembered; i.savePrefs(); return; }
        i.limitProgram.clear(); i.limitAntiCheat.clear(); i.limitPid = 0; i.limit.clear(); emit gameLimitChanged();
        return;
    }
    i.limitIdle = 0;
    if (i.limitBusy) return;
    if (pid != i.limitPid) {
        if (i.limit.value("fps").toInt() > 0) { // let go of the other game first
            const auto remembered = i.prefs.value("gameLimits");
            setGameLimit(0); i.prefs["gameLimits"] = remembered; i.savePrefs(); return;
        }
        i.limitPid = pid; i.limitProgram = programOf(pid); i.limit.clear(); i.limitRestored = false;
        i.limitAntiCheat = QString::fromStdWString(limiter::antiCheat(pid));
        emit gameLimitChanged();
    }
    // As last time for this game once it is captured, unless Windows would have to ask first.
    if (!live || i.limitRestored) return;
    i.limitRestored = true;
    const int fps = i.prefs.value("gameLimits").toMap().value(i.limitProgram).toInt();
    if (fps <= 0 || i.limit.value("fps").toInt() > 0) return;
    if (limitMethod() == QLatin1String("own") ? i.limitAntiCheat.isEmpty() && i.prefs.value("limiterUnderstood").toStringList().contains(i.limitProgram)
                                              : i.limiter->riva.ready()) setGameLimit(fps);
}
}
