// SPDX-License-Identifier: GPL-3.0-only
// The user's own picture behind every theme (设置 → 外观). A reduced copy is kept in the data
// directory: the original may move, and a huge photo would cost memory for nothing.
#include "../QmlPlayerBridge_p.h"
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>

namespace studio::ui {
namespace {
constexpr QSize kLargest{2560, 1440};
constexpr qint64 kMaxPixels = 200'000'000; // refused before decoding
}

QString QmlPlayerBridge::backgroundPath() const { return QDir(dataDirectory()).filePath(QStringLiteral("background.jpg")); }

QString QmlPlayerBridge::backgroundImage() const {
    const QFileInfo file(backgroundPath());
    if (!file.isFile()) return {};
    QUrl url = QUrl::fromLocalFile(file.absoluteFilePath());
    url.setQuery(QString::number(file.lastModified().toMSecsSinceEpoch())); // a new picture is a new address
    return url.toString();
}

void QmlPlayerBridge::chooseBackgroundDialog() {
    const QString path = QFileDialog::getOpenFileName(nullptr, tr("选择背景图片"), QString(),
                                                      tr("图片 (*.jpg *.jpeg *.png *.webp *.bmp)"));
    if (!path.isEmpty()) setBackground(path);
}

bool QmlPlayerBridge::setBackground(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setDecideFormatFromContent(true);
    const QSize size = reader.size();
    QImage image;
    if (size.isValid() && qint64(size.width()) * size.height() <= kMaxPixels) {
        QImageReader::setAllocationLimit(1024);
        image = reader.read();
        QImageReader::setAllocationLimit(256);
    }
    if (image.isNull()) { emit notice(tr("无法读取这张图片"), true); return false; }
    if (image.width() > kLargest.width() || image.height() > kLargest.height())
        image = image.scaled(kLargest, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QImage flat(image.size(), QImage::Format_RGB32); // transparent parts turn black
    flat.fill(Qt::black);
    { QPainter painter(&flat); painter.drawImage(0, 0, image); }
    QSaveFile file(backgroundPath());
    if (!file.open(QIODevice::WriteOnly) || !flat.save(&file, "JPG", 90) || !file.commit()) {
        emit notice(tr("无法保存背景图片"), true);
        return false;
    }
    emit preferencesChanged();
    return true;
}

bool QmlPlayerBridge::clearBackground() {
    const QString path = backgroundPath();
    if (QFileInfo::exists(path) && !QFile::remove(path)) { emit notice(tr("无法删除背景图片"), true); return false; }
    emit preferencesChanged();
    return true;
}

}
