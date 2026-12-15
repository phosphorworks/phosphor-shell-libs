// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dbusmenuhelpers.h"

#include <PhosphorServiceIconTheme/IconThemeResolver.h>

#include "dbustypes.h"

#include <QBuffer>
#include <QByteArray>
#include <QDBusArgument>
#include <QDBusVariant>
#include <QDateTime>
#include <QImageReader>
#include <QIODevice>
#include <QStringLiteral>

namespace PhosphorServiceSni {

uint dbusmenuTimestamp()
{
    return uint(QDateTime::currentMSecsSinceEpoch() & 0xFFFFFFFFu);
}

DBusMenuLayoutItem unpackLayoutVariant(const QVariant& v)
{
    DBusMenuLayoutItem out;
    auto arg = v.value<QDBusArgument>();
    if (arg.currentType() == QDBusArgument::StructureType) {
        arg >> out;
        return out;
    }
    // Some apps send the layout as a Variant<(ia{sv}av)> instead of a straight
    // struct. Verify the unwrapped argument is a struct before demarshalling.
    if (!v.canConvert<QDBusVariant>()) {
        return out;
    }
    const QDBusVariant dv = v.value<QDBusVariant>();
    auto inner = dv.variant().value<QDBusArgument>();
    if (inner.currentType() != QDBusArgument::StructureType) {
        return out;
    }
    inner >> out;
    return out;
}

QString iconToDataUrl(const QImage& img)
{
    if (img.isNull()) {
        return {};
    }
    QByteArray buf;
    QBuffer dev(&buf);
    dev.open(QIODevice::WriteOnly);
    img.save(&dev, "PNG");
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(buf.toBase64());
}

QImage resolveMenuIcon(const QString& iconName, const QByteArray& iconData, int size, const QStringList& themePaths)
{
    if (!iconName.isEmpty()) {
        for (const auto& path : themePaths) {
            auto img = PhosphorServiceIconTheme::IconThemeResolver::instance()->iconForName(iconName, size, 1, path);
            if (!img.isNull()) {
                return img;
            }
        }
        return PhosphorServiceIconTheme::IconThemeResolver::instance()->iconForName(iconName, size, 1, {});
    }
    if (!iconData.isEmpty()) {
        QBuffer buf;
        buf.setData(iconData);
        buf.open(QIODevice::ReadOnly);
        QImageReader reader(&buf);
        reader.setAllocationLimit(4); // MiB
        constexpr int kMaxIconDim = 4096;
        const QSize wireSize = reader.size();
        if (wireSize.isValid() && (wireSize.width() > kMaxIconDim || wireSize.height() > kMaxIconDim)) {
            return {};
        }
        QImage img;
        if (!reader.read(&img)) {
            return {};
        }
        return img;
    }
    return {};
}

} // namespace PhosphorServiceSni
