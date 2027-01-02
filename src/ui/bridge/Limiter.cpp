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
    out["active"] = i.limitActive;
    out["global"] = std::max(0, i.limitGlobal);
    const auto choice = i.prefString("limiterMethod");
    out["choice"] = choice.isEmpty() ? QStringLiteral("auto") : choice;
    out["next"] = limitMethod();
    out["rivaRunning"] = limiter::rivaTunerRunning();
    out["rivaInstalled"] = !limiter::rivaTunerDirectory().empty();
    out["remembered"] = i.prefs.value("gameLimits").toMap().value(i.limitProgram).toInt();
    out["understood"] = i.prefs.value("limiterUnderstood").toStringList().contains(i.limitProgram);
    return out;
}
// Installed: started (Windows asks, it runs as administrator). Not installed: the official page
// of MSI Afterburner, whose installer includes it; what gets installed is the user's decision.
void QmlPlayerBridge::openRivaTuner() {
    const auto directory = QString::fromStdWString(limiter::rivaTunerDirectory());
    if (directory.isEmpty()) { QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.msi.com/Landing/afterburner/graphics-cards"))); return; }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory + QStringLiteral("/RTSS.exe")))) emit notice(tr("无法启动 RivaTuner"), true);
    for (int ms : {1500, 4000, 9000}) QTimer::singleShot(ms, this, &QmlPlayerBridge::gameLimitChanged);
}
void QmlPlayerBridge::setGameLimitMethod(const QString& method) {
    if (method != QLatin1String("auto") && method != QLatin1String("riva") && method != QLatin1String("own")) return;
    impl_->prefs["limiterMethod"] = method; impl_->savePrefs();
    impl_->limitRenew = impl_->limit.value("fps").toInt() > 0; impl_->limitTried = false;
    emit gameLimitChanged(); followGameLimit();
}

// Remembered for this game. In force only while it is captured.
void QmlPlayerBridge::setGameLimit(int fps, bool understood) {
    auto& i = *impl_;
    if (i.limitProgram.isEmpty() || (fps != 0 && (fps < 15 || fps > 480))) return;
    if (fps > 0 && limitMethod() == QLatin1String("own")) {
        auto known = i.prefs.value("limiterUnderstood").toStringList();
        if (!known.contains(i.limitProgram)) {
            if (!understood) return; // the warning comes first
            known.append(i.limitProgram); i.prefs["limiterUnderstood"] = known;
        }
    }
    auto remembered = i.prefs.value("gameLimits").toMap();
    remembered[i.limitProgram] = fps; i.prefs["gameLimits"] = remembered; i.savePrefs();
    i.limitTried = false; if (!i.limitBusy) i.limit.remove("error");
    emit gameLimitChanged(); followGameLimit();
}

void QmlPlayerBridge::followGameLimit() {
    auto& i = *impl_;
    if (i.limitBusy) return; // comes back when it is done
    const int now = i.limit.value("fps").toInt();
    int want = i.limitActive && !i.limitLeaving ? i.prefs.value("gameLimits").toMap().value(i.limitProgram).toInt() : 0;
    if (now > 0 && i.limit.value("program").toString() != i.limitProgram) want = 0; // let go of the other game first
    if (want > 0 && limitMethod() == QLatin1String("own")
        && (!i.limitAntiCheat.isEmpty() || !i.prefs.value("limiterUnderstood").toStringList().contains(i.limitProgram))) want = 0;
    if (want == now && !(i.limitRenew && want > 0)) { i.limitRenew = false; return; }
    if (want > 0 && i.limitTried) return;
    if (want == 0) studio::log::info("game-limit", std::format("letting go: captured={} otherProgram={} method={} antiCheat={} program={} remembered={}", i.limitActive, i.limitLeaving, limitMethod().toStdString(), i.limitAntiCheat.toStdString(), i.limit.value("program").toString().toStdString(), i.prefs.value("gameLimits").toMap().value(i.limitProgram).toInt()));
    driveGameLimit(want);
}

void QmlPlayerBridge::driveGameLimit(int fps) {
    auto& i = *impl_;
    const auto was = i.limit.value("method").toString();
    const auto program = fps == 0 && !was.isEmpty() ? i.limit.value("program").toString() : i.limitProgram;
    const auto method = fps == 0 && !was.isEmpty() ? was : limitMethod();
    i.limitRenew = false; i.limitTried = fps > 0;
    i.limitBusy = true; emit gameLimitChanged();
    const DWORD pid = i.limitPid;
    // Windows may ask the user first, and the game takes a moment.
    std::thread([self = QPointer<QmlPlayerBridge>(this), service = i.limiter, program, method, fps, pid] {
        limiter::Result r; bool mended = false;
        {
            std::lock_guard lock(service->mutex);
            if (method == QLatin1String("riva")) { service->own.set(pid, 0); r = service->riva.set({program.toStdWString(), unsigned(fps)}); }
            else { service->riva.set({program.toStdWString(), 0}); r = service->own.set(pid, unsigned(fps)); }
            mended = service->riva.globalMended();
        }
        QMetaObject::invokeMethod(qApp, [self, program, method, fps, r, mended] {
            if (!self) return;
            using limiter::Result;
            const bool ok = r == Result::Done;
            static constexpr const char* reasons[] = {"", "declined", "failed", "elevated", "antiCheat", "noHook"};
            auto& i = *self->impl_;
            i.limitBusy = false;
            i.limit = {{"fps", ok ? fps : 0}, {"program", program}, {"method", ok && fps ? method : QString()}, {"error", QLatin1String(reasons[size_t(r)])}};
            studio::log::info("game-limit", std::format("program={} method={} fps={} result={} globalPutBack={}", program.toStdString(), method.toStdString(), fps, int(r), mended));
            emit self->gameLimitChanged();
            if (ok) self->followGameLimit(); // changed or stopped meanwhile
        });
    }).detach();
}

void QmlPlayerBridge::startGameLimit(unsigned long pid) {
    auto& i = *impl_;
    i.limitActive = true; i.limitIdle = 0; i.limitTried = false;
    if (pid && pid != i.limitPid && i.limit.value("fps").toInt() == 0 && !i.limitBusy) aimGameLimit(pid);
    if (pid && pid == i.limitPid) followGameLimit(); // otherwise the tick, once the other game is free
}
void QmlPlayerBridge::endGameLimit() {
    impl_->limitActive = false; impl_->limitTried = false; impl_->limitIdle = 0;
    emit gameLimitChanged(); followGameLimit();
}
void QmlPlayerBridge::aimGameLimit(unsigned long pid) {
    auto& i = *impl_;
    i.limitPid = pid; i.limitProgram = pid ? programOf(pid) : QString(); i.limit.clear(); i.limitTried = i.limitLeaving = false;
    // The Windows desktop is not a game: a limit there would only slow the desktop down.
    if (i.limitProgram.compare(QLatin1String("explorer.exe"), Qt::CaseInsensitive) == 0) i.limitProgram.clear();
    i.limitAntiCheat = pid ? QString::fromStdWString(limiter::antiCheat(pid)) : QString();
    emit gameLimitChanged();
}

void QmlPlayerBridge::tickGameLimit() {
    auto& i = *impl_;
    // The game waits for a sign of life; a worker that holds the lock renews it itself.
    if (std::unique_lock lock(i.limiter->mutex, std::try_to_lock); lock) i.limiter->own.beat();
    // Read only: a limit there holds every program back, this one's picture included.
    if (const int global = int(limiter::rivaTunerGlobalLimit(limiter::rivaTunerDirectory())); global != i.limitGlobal) {
        studio::log::info("game-limit", std::format("RivaTuner Global profile: {} -> {} FPS", i.limitGlobal, global));
        i.limitGlobal = global; emit gameLimitChanged();
    }
    const bool running = i.snapshot.running && !i.snapshot.failed, screen = sourceKind() == QLatin1String("screen");
    DWORD pid = running && screen ? diagnostics::stutterMonitor().gameProcess.load() : 0;
    if (pid) { i.limitActive = true; i.limitIdle = 0; }
    else if (i.limitActive) {
        // Opening the capture or a rebuild takes a moment.
        if (!(running && !screen) && ++i.limitIdle < 10) return;
        endGameLimit();
    }
    // Before a capture: the window chosen in the picker.
    if (!i.limitActive && i.screenPreviewer)
        for (const auto& t : i.screenList)
            if (t.kind == source::ScreenTargetKind::Window && QString::number(t.handle) == i.screenTarget) pid = t.processId;
    i.limitLeaving = pid != i.limitPid; // the limit must not come back on the program that is left
    if (i.limitBusy) return;
    if (pid != i.limitPid) {
        if (i.limit.value("fps").toInt() > 0) {
            studio::log::info("game-limit", std::format("another program is captured: {} -> {}", i.limitPid, pid));
            driveGameLimit(0); return;
        } // let go of the other game first
        aimGameLimit(pid);
    }
    followGameLimit();
}
}
