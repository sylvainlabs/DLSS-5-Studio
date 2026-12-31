#pragma once
// image://studio-round/<width>x<height>x<radius>x<shade>/<base64url of the encoded url>
// A picture cropped to fill, with round corners cut in its pixels. No layer nor effect is needed,
// so it also shows in the software interface (RTSS running), where those draw nothing.
#include <QByteArray>
#include <QImage>
#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QQmlFile>
#include <QQuickImageProvider>
#include <QStringList>
#include <QUrl>
#include <algorithm>
namespace studio::ui {
class RoundPictureProvider final : public QQuickImageProvider {
public:
    RoundPictureProvider() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        const auto form = id.section(u'/', 0, 0).split(u'x');
        if (form.size() != 4) return {};
        const QSize wanted(std::clamp(form[0].toInt(), 1, 4096), std::clamp(form[1].toInt(), 1, 4096));
        const QUrl url(QUrl::fromPercentEncoding(QByteArray::fromBase64(id.section(u'/', 1).toLatin1(), QByteArray::Base64UrlEncoding)));
        QImageReader reader(QQmlFile::urlToLocalFileOrQrc(url));
        reader.setAutoTransform(true);
        const QImage read = reader.read();
        if (read.isNull()) return {};
        const QImage filled = read.convertToFormat(QImage::Format_ARGB32_Premultiplied).scaled(wanted, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        QImage out(wanted, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QPainter painter(&out);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        const double radius = std::clamp(form[2].toDouble(), 0., std::min(wanted.width(), wanted.height()) / 2.);
        painter.drawRoundedRect(QRectF(QPointF(), wanted), radius, radius);
        painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        painter.drawImage((wanted.width() - filled.width()) / 2, (wanted.height() - filled.height()) / 2, filled);
        if (form[3] == QStringLiteral("1")) { // darker towards the bottom, for a caption
            QLinearGradient shade(0, 0, 0, wanted.height());
            shade.setColorAt(.35, Qt::transparent);
            shade.setColorAt(1, QColor(0, 0, 0, 0xD0));
            painter.fillRect(out.rect(), shade);
        }
        painter.end();
        if (size) *size = wanted;
        return out;
    }
};
}
