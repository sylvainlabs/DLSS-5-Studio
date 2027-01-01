// SPDX-License-Identifier: GPL-3.0-only
// Render proposals of the auto setup dialog (AutoTuneDialog.qml): one picture per proposal,
// its measured differences from the unprocessed picture, and an optional external assistant
// (any command line program that reads a request on stdin and answers on stdout).
#include "../QmlPlayerBridge_p.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <vector>

namespace studio::ui {
namespace {
constexpr int assistantTimeoutMs = 180000;
constexpr qsizetype assistantReplyLimit = 256 * 1024;

struct PictureStats { double sharpness = 0, clipped = 0, brightness = 0; };
// Sharpness at full resolution in the centre: a scaled copy would hide exactly the detail
// the proposals differ in. Mean absolute Laplacian of luma; clipped = share at 0 or 255.
PictureStats measure(const QImage& picture) {
    const int w = std::min(picture.width(), 1920), h = std::min(picture.height(), 1080);
    const QImage grey = picture.copy((picture.width() - w) / 2, (picture.height() - h) / 2, w, h).convertToFormat(QImage::Format_Grayscale8);
    double sum = 0; int64_t clipped = 0, count = 0, light = 0;
    for (int y = 1; y + 1 < h; ++y) {
        const uchar *up = grey.constScanLine(y - 1), *row = grey.constScanLine(y), *down = grey.constScanLine(y + 1);
        for (int x = 1; x + 1 < w; ++x) {
            sum += std::abs(4 * row[x] - row[x - 1] - row[x + 1] - up[x] - down[x]);
            clipped += row[x] <= 1 || row[x] >= 254;
            light += row[x];
            ++count;
        }
    }
    return count ? PictureStats{sum / count, 100.0 * clipped / count, double(light) / count} : PictureStats{};
}
// What an improvement can aim at besides detail. contrast: how far each spot stands out from its
// surroundings, in percent of the mean light: relief, which brighter shadows do not take away.
// dark: the mean light of the dark tones, without the near black tenth that no shadow setting
// touches. 0 to 255, on a small copy.
struct PictureTone { double contrast = 0, chroma = 0, dark = 0; };
PictureTone tone(const QImage& picture) {
    const QImage view = picture.scaled(QSize(320, 180), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    const QImage around = view.scaled(QSize(40, 22), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .scaled(view.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    std::vector<double> light;
    light.reserve(size_t(view.width()) * size_t(view.height()));
    double sum = 0, chroma = 0, relief = 0;
    for (int y = 0; y < view.height(); ++y) {
        const uchar *c = view.constScanLine(y), *n = around.constScanLine(y);
        for (int x = 0; x < view.width(); ++x, c += 3, n += 3) {
            const double luma = .2126 * c[0] + .7152 * c[1] + .0722 * c[2];
            const double out = luma - (.2126 * n[0] + .7152 * n[1] + .0722 * n[2]);
            light.push_back(luma); sum += luma; relief += out * out;
            chroma += std::hypot(c[2] - luma, c[0] - luma);
        }
    }
    if (light.empty()) return {};
    const double count = double(light.size()), mean = sum / count;
    double dark = 0;
    std::sort(light.begin(), light.end());
    const size_t from = light.size() / 10, to = std::max(from + 1, light.size() * 6 / 10);
    for (size_t i = from; i < to; ++i) dark += light[i];
    return {100 * std::sqrt(relief / count) / std::max(1.0, mean), chroma / count, dark / double(to - from)};
}
// Mean colour and brightness difference per point, 0 to 255, on small copies.
struct PictureDrift { double colour = 0, light = 0; };
PictureDrift drift(const QImage& from, const QImage& to) {
    const QSize thumb(320, 180);
    const QImage a = from.scaled(thumb, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    const QImage b = to.scaled(thumb, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    double chroma = 0, luma = 0;
    for (int y = 0; y < thumb.height(); ++y) {
        const uchar *p = a.constScanLine(y), *q = b.constScanLine(y);
        for (int x = 0; x < thumb.width(); ++x, p += 3, q += 3) {
            const auto lumaOf = [](const uchar* c) { return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]; };
            const double ya = lumaOf(p), yb = lumaOf(q);
            chroma += std::hypot((q[2] - yb) - (p[2] - ya), (q[0] - yb) - (p[0] - ya));
            luma += std::abs(yb - ya);
        }
    }
    const double pixels = double(thumb.width()) * thumb.height();
    return {chroma / pixels, luma / pixels};
}
}

QVariantMap QmlPlayerBridge::renderTuneDrift(const QString& from, const QString& to) {
    const QString root = QDir(renderTuneDirectory()).absolutePath() + QLatin1Char('/');
    for (const auto& path : {from, to}) if (!QFileInfo(path).absoluteFilePath().startsWith(root)) return {};
    const QImage a(from), b(to);
    if (a.isNull() || b.isNull()) return {};
    const auto shift = drift(a, b);
    return {{"colour", shift.colour}, {"light", shift.light}};
}

QString QmlPlayerBridge::renderTuneDirectory() const { return QDir(dataDirectory()).filePath(QStringLiteral("render-tune")); }

void QmlPlayerBridge::renderTuneClear() {
    sink::dropMemoryImages();
    QDir dir(renderTuneDirectory());
    for (const auto& name : dir.entryList({QStringLiteral("shot-*.png"), QStringLiteral("shot-*.jpg"), QStringLiteral("shot-*.jxr")}, QDir::Files))
        dir.remove(name);
}

QString QmlPlayerBridge::renderTuneShot(int slot) {
    if (!hasSource() || slot < 0 || slot > 99 || !QDir().mkpath(renderTuneDirectory())) return {};
    uint64_t revision = 0;
    if (!restoreNrLabPreview(&revision)) return {};
    const QString path = QDir(renderTuneDirectory()).filePath(
        QStringLiteral("shot-%1-%2.mem").arg(QDateTime::currentMSecsSinceEpoch()).arg(slot));
    impl_->engine.saveFrame(wideOf(QDir::toNativeSeparators(path)), revision, sink::HdrScreenshotMode::AutoSdr);
    return path;
}

QVariantMap QmlPlayerBridge::renderTuneMeasure(const QString& path, const QString& reference) {
    // The dialog polls: a picture that is not there yet gives nothing.
    const QString root = QDir(renderTuneDirectory()).absolutePath() + QLatin1Char('/');
    if (!QFileInfo(path).absoluteFilePath().startsWith(root)) return {};
    sink::RgbaImage raw;
    if (!sink::takeMemoryImage(wideOf(QDir::toNativeSeparators(path)), raw)) return {};
    const QImage picture(raw.pixels.data(), int(raw.width), int(raw.height), qsizetype(raw.width) * 4, QImage::Format_RGBX8888);
    const auto stats = measure(picture);
    const auto tones = tone(picture);
    const QImage view = picture.width() > 1920 ? picture.scaledToWidth(1920, Qt::SmoothTransformation) : picture;
    const QString preview = QFileInfo(path).path() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".jpg");
    if (!view.convertToFormat(QImage::Format_RGB888).save(preview, "JPG", 93)) return {};
    double colour = -1, light = -1;
    if (QFileInfo(reference).absoluteFilePath().startsWith(root)) if (QImage original(reference); !original.isNull()) {
        const auto shift = drift(original, view);
        colour = shift.colour; light = shift.light;
    }
    return {{"preview", preview}, {"url", QUrl::fromLocalFile(preview)}, {"sharpness", stats.sharpness}, {"clipped", stats.clipped}, {"brightness", stats.brightness},
            {"contrast", tones.contrast}, {"chroma", tones.chroma}, {"dark", tones.dark},
            {"colourShift", colour}, {"lightShift", light}, {"width", picture.width()}, {"height", picture.height()}};
}

bool QmlPlayerBridge::askRenderAssistant(const QString& request) {
    if (impl_->renderAssistant) return false;
    auto parts = QProcess::splitCommand(impl_->prefString("renderAssistantCommand"));
    if (parts.isEmpty()) return false;
    auto* process = new QProcess(this);
    impl_->renderAssistant = process;
    // The pictures named in the request live here, so a program limited to its own
    // folder can open them and nothing else of the user's.
    QDir().mkpath(renderTuneDirectory());
    process->setWorkingDirectory(renderTuneDirectory());
    process->setStandardErrorFile(QProcess::nullDevice());
    const auto done = [this, process](bool ok, const QString& text) {
        if (impl_->renderAssistant != process) return;
        impl_->renderAssistant = nullptr;
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) process->kill();
        process->deleteLater();
        studio::log::info("render-assistant", std::format("finished ok={} characters={}", ok, text.size()));
        emit renderAssistantReply(ok, text);
    };
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(false, {});
    });
    connect(process, &QProcess::finished, this, [done, process](int code, QProcess::ExitStatus status) {
        const auto reply = process->readAllStandardOutput();
        const bool ok = status == QProcess::NormalExit && code == 0 && !reply.isEmpty() && reply.size() <= assistantReplyLimit;
        done(ok, ok ? QString::fromUtf8(reply) : QString{});
    });
    QTimer::singleShot(assistantTimeoutMs, process, [done] { done(false, {}); });
    const QString program = parts.takeFirst();
    // The program name only: arguments may hold a private key.
    studio::log::info("render-assistant", "start program=" + QFileInfo(program).fileName().toStdString());
    process->start(program, parts);
    process->write(request.toUtf8());
    process->closeWriteChannel();
    return true;
}
void QmlPlayerBridge::cancelRenderAssistant() {
    if (auto* process = std::exchange(impl_->renderAssistant, nullptr)) { process->disconnect(this); process->kill(); process->deleteLater(); }
}
}
