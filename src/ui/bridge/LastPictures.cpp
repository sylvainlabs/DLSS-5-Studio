// SPDX-License-Identifier: GPL-3.0-only
// The last picture of every recent source (engine/LastPicture.h) and the windows captured lately.
// Both stay in the data directory and go away with "clear" on the home page.
#include "../QmlPlayerBridge_p.h"
#include "studio/ui/NetworkHistory.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace studio::ui {
namespace {
constexpr int kLiveLimit = 5;
QString liveKey(const QVariantMap& source) {
    return source.value(QStringLiteral("kind")).toString() + QLatin1Char('|') + source.value(QStringLiteral("label")).toString();
}
}

QString QmlPlayerBridge::lastPicturePath(const QString& key) const {
    const auto name = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
    return QDir(dataDirectory()).filePath(QStringLiteral("last-pictures/%1.jpg").arg(QString::fromLatin1(name)));
}

QString QmlPlayerBridge::lastPictureUrl(const QString& key) const {
    const QFileInfo file(lastPicturePath(key));
    if (!file.isFile()) return {};
    QUrl url = QUrl::fromLocalFile(file.absoluteFilePath());
    url.setQuery(QString::number(file.lastModified().toMSecsSinceEpoch())); // a new picture is a new address
    return url.toString();
}

// When a source was last in use, in ms: noted as it opens and again as it ends. The picture
// is written as a session ends, also when the program closes, so its time counts too.
qint64 QmlPlayerBridge::lastEnded(const QString& key) const {
    const QFileInfo file(lastPicturePath(key));
    const qint64 noted = impl_->prefs.value(QStringLiteral("recentEnds")).toMap().value(file.completeBaseName()).toLongLong();
    return std::max(noted, file.isFile() ? file.lastModified().toMSecsSinceEpoch() : 0);
}

void QmlPlayerBridge::noteEnded(const QString& key) {
    if (key.isEmpty()) return;
    auto ends = impl_->prefs.value(QStringLiteral("recentEnds")).toMap();
    ends[QFileInfo(lastPicturePath(key)).completeBaseName()] = QDateTime::currentMSecsSinceEpoch();
    impl_->prefs[QStringLiteral("recentEnds")] = ends;
    impl_->savePrefs();
}

QString QmlPlayerBridge::lastSourceKey(const QVariantMap& saved) const {
    if (saved.value(QStringLiteral("kind")).toString() != QLatin1String("network")) return liveKey(saved);
    const auto address = ProtectedNetworkAddress::restore(saved.value(QStringLiteral("protectedAddress")).toString().toStdString());
    return address ? QStringLiteral("network|") + utf8Of(address->address()) : QString();
}

void QmlPlayerBridge::noteLiveSource(const QVariantMap& source) {
    const auto before = impl_->prefs.value(QStringLiteral("recentLive")).toList();
    QVariantList list{source};
    for (const auto& item : before)
        if (liveKey(item.toMap()) != liveKey(source) && list.size() < kLiveLimit) list << item;
    if (list == before) return;
    impl_->prefs[QStringLiteral("recentLive")] = list;
    if (!impl_->savePrefs()) impl_->prefs[QStringLiteral("recentLive")] = before;
}

QVariantList QmlPlayerBridge::recentLive() const {
    QVariantList out;
    const QString last = liveKey(impl_->prefs.value(QStringLiteral("lastSource")).toMap()); // has a tile of its own
    for (const auto& item : impl_->prefs.value(QStringLiteral("recentLive")).toList()) {
        auto source = item.toMap();
        if (liveKey(source) == last) continue;
        source[QStringLiteral("picture")] = lastPictureUrl(liveKey(source));
        source[QStringLiteral("ended")] = lastEnded(liveKey(source));
        out << source;
    }
    return out;
}

void QmlPlayerBridge::resumeRecentLive(const QString& kind, const QString& label) {
    for (const auto& item : impl_->prefs.value(QStringLiteral("recentLive")).toList()) {
        const auto source = item.toMap();
        if (source.value(QStringLiteral("kind")).toString() != kind || source.value(QStringLiteral("label")).toString() != label) continue;
        impl_->startupFullscreen.cancel();
        resumeSource(source, false);
        return;
    }
}

void QmlPlayerBridge::pruneLastPictures(bool keepLastSource) {
    QDir directory(QFileInfo(lastPicturePath({})).path());
    QSet<QString> wanted;
    const auto want = [&](const QString& key) { wanted.insert(QFileInfo(lastPicturePath(key)).fileName()); };
    for (const auto& entry : impl_->facade.recentFiles())
        want((entry.isNetwork() ? QStringLiteral("network|") : QStringLiteral("file|")) + utf8Of(entry.path));
    for (const auto& item : impl_->prefs.value(QStringLiteral("recentLive")).toList()) want(liveKey(item.toMap()));
    if (keepLastSource) want(lastSourceKey(impl_->prefs.value(QStringLiteral("lastSource")).toMap()));
    const auto before = impl_->prefs.value(QStringLiteral("recentEnds")).toMap();
    auto ends = before;
    ends.removeIf([&](const auto& end) { return !wanted.contains(end.key() + QStringLiteral(".jpg")); });
    if (ends != before) { impl_->prefs[QStringLiteral("recentEnds")] = ends; impl_->savePrefs(); }
    if (!directory.exists()) return;
    for (const auto& name : directory.entryList({QStringLiteral("*.jpg")}, QDir::Files))
        if (!wanted.contains(name)) directory.remove(name);
}

void QmlPlayerBridge::tickLastPictures() {
    auto& i = *impl_;
    const auto& s = i.snapshot;
    const auto sourceKey = [&]() -> QString {
        if (i.screenCropPreview) return {};
        const QString kind = i.liveKind.isEmpty() ? QStringLiteral("file") : i.liveKind == QLatin1String("url") ? QStringLiteral("network") : i.liveKind;
        const QString label = kind == QLatin1String("file") || kind == QLatin1String("network") ? utf8Of(i.sourceLabel) : i.liveLabel;
        return label.isEmpty() ? QString() : kind + QLatin1Char('|') + label;
    };
    const uint64_t current = s.running ? s.sessionId : 0;
    if (current != i.endSession) {
        noteEnded(i.endKey);
        i.endKey = current ? sourceKey() : QString();
        i.endSession = current;
        noteEnded(i.endKey);
        emit recentFilesChanged();
        emit preferencesChanged();
    }
    if (s.running && !s.image && s.sessionId != i.pictureSession) {
        i.pictureSession = s.sessionId;
        const QString key = sourceKey();
        const QString path = key.isEmpty() ? QString() : lastPicturePath(key);
        i.engine.keepLastPicture(s.sessionId, wideOf(QDir::toNativeSeparators(path)));
        if (!path.isEmpty()) i.pictureTimes[path] = QFileInfo(path).lastModified();
    }
    // The engine writes the file when a session ends.
    bool changed = false;
    for (auto it = i.pictureTimes.begin(); it != i.pictureTimes.end();) {
        const auto now = QFileInfo(it.key()).lastModified();
        if (now == it.value()) { ++it; continue; }
        changed = true;
        it = i.pictureTimes.erase(it);
    }
    if (!changed) return;
    pruneLastPictures();
    emit recentFilesChanged();
    emit preferencesChanged();
}
}
