// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconImageProvider.h>

#include "transparentqstring_p.h"

#include <QLoggingCategory>
#include <QStringView>
#include <QUrl>

#include <cstddef>
#include <mutex>
#include <unordered_map>

Q_LOGGING_CATEGORY(lcImageProvider, "phosphor.service.icontheme.imageprovider")

namespace PhosphorServiceIconTheme {

namespace {

struct IconImageRegistry
{
    std::mutex mutex;
    std::unordered_map<QString, QImage, detail::TransparentQStringHash, detail::TransparentQStringEqual> entries;
};

IconImageRegistry& imageRegistry()
{
    static IconImageRegistry s_registry;
    return s_registry;
}

} // namespace

IconImageProvider::IconImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage IconImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    // Strip the ?v=<cacheKey> query string without copying `id`.
    QStringView stripped(id);
    if (const qsizetype q = stripped.indexOf(QLatin1Char('?')); q >= 0) {
        stripped = stripped.left(q);
    }

    // Fast path: when no percent-encoding is present, look up by QStringView directly
    // with zero heap allocations.
    QString decodedStorage;
    QStringView lookupKey = stripped;
    if (stripped.contains(QLatin1Char('%'))) {
        decodedStorage = QUrl::fromPercentEncoding(stripped.toUtf8());
        lookupKey = decodedStorage;
    }

    // Copy the implicitly shared QImage out under the lock, then release before any
    // scaling or logging.
    QImage img;
    bool hit = false;
    std::size_t registrySize = 0;
    {
        IconImageRegistry& reg = imageRegistry();
        std::scoped_lock lock(reg.mutex);
        registrySize = reg.entries.size();
        if (const auto it = reg.entries.find(lookupKey); it != reg.entries.end()) {
            img = it->second;
            hit = true;
        }
    }

    if (!hit) {
        qCWarning(lcImageProvider) << "no registered image for id" << id << "(stripped+decoded:" << lookupKey
                                   << ", registry size=" << registrySize << ", requestedSize=" << requestedSize << ")";
        if (size) {
            *size = QSize(0, 0);
        }
        return {};
    }

    if (size) {
        *size = img.size();
    }
    if (requestedSize.width() > 0 && requestedSize.height() > 0) {
        if (requestedSize != img.size()) {
            return img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
    } else if (requestedSize.width() > 0 && requestedSize.width() != img.width()) {
        return img.scaledToWidth(requestedSize.width(), Qt::SmoothTransformation);
    } else if (requestedSize.height() > 0 && requestedSize.height() != img.height()) {
        return img.scaledToHeight(requestedSize.height(), Qt::SmoothTransformation);
    }
    return img;
}

void IconImageProvider::setImage(const QString& id, const QImage& image)
{
    if (id.contains(QLatin1Char('?'))) {
        qCWarning(lcImageProvider) << "rejected setImage id containing '?'; ids must not collide with the cache-bust "
                                      "query string. id="
                                   << id;
        return;
    }
    IconImageRegistry& reg = imageRegistry();
    std::scoped_lock lock(reg.mutex);
    if (image.isNull()) {
        if (const auto it = reg.entries.find(QStringView(id)); it != reg.entries.end()) {
            reg.entries.erase(it);
        }
        return;
    }
    if (const auto it = reg.entries.find(QStringView(id)); it != reg.entries.end()) {
        it->second = image;
    } else {
        reg.entries.emplace(id, image);
    }
}

void IconImageProvider::clearImage(const QString& id)
{
    IconImageRegistry& reg = imageRegistry();
    std::scoped_lock lock(reg.mutex);
    if (const auto it = reg.entries.find(QStringView(id)); it != reg.entries.end()) {
        reg.entries.erase(it);
    }
}

} // namespace PhosphorServiceIconTheme
