// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "SvgImages.h"

#include <QBuffer>
#include <QImageReader>
#include <QQmlEngine>
#include <QQuickImageProvider>

namespace {

constexpr QLatin1String ProviderId("phosphor-svg");

class SvgImageProvider : public QQuickImageProvider
{
public:
    SvgImageProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override
    {
        QByteArray svg = QByteArray::fromPercentEncoding(id.toUtf8());
        QBuffer buffer(&svg);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, QByteArrayLiteral("svg"));
        if (size) {
            *size = reader.size();
        }
        if (!requestedSize.isEmpty()) {
            reader.setScaledSize(requestedSize);
        }
        return reader.read();
    }
};

} // namespace

SvgImages* SvgImages::create(QQmlEngine* engine, QJSEngine* /*scriptEngine*/)
{
    // The engine owns the provider.
    engine->addImageProvider(ProviderId, new SvgImageProvider);
    return new SvgImages;
}

QUrl SvgImages::url(const QString& svg) const
{
    return QUrl(QLatin1String("image://") + ProviderId + QLatin1Char('/')
                + QString::fromLatin1(QUrl::toPercentEncoding(svg)));
}
