// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

class QJSEngine;
class QQmlEngine;

/// Gives the text of an SVG picture to an `Image`.
///
/// Qt loads a `data:` URL as a network request in a thread. When the `Image` changes
/// or goes at that time, Qt 6.12 does not delete the picture. An `Image` loads the URL
/// of this class at once, with no thread.
class SvgImages : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    static SvgImages* create(QQmlEngine* engine, QJSEngine* scriptEngine);

    /// The `source` of an `Image` that shows `svg`.
    Q_INVOKABLE QUrl url(const QString& svg) const;

private:
    SvgImages() = default;
};
