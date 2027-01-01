// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace PhosphorShellDesktop {

/// Reads how many pixels a picture has, for `pictureWidth` and `pictureHeight` of `PropertiesDialog`.
///
/// It reads in a thread of its own, so no call waits for the disk of a picture. The first call loads the image plugins
/// of Qt, when the program has not done that. Most formats need only the header, and some need the whole file, such as
/// HEIF. Only the newest `read()` counts: after `stop()` or a new `read()`, no signal of an older one comes.
class PictureSize : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_DISABLE_COPY_MOVE(PictureSize)

public:
    explicit PictureSize(QObject* parent = nullptr);
    /// It does not wait for a disk that hangs. The exit of the program waits a short time for its threads.
    ~PictureSize() override;

    /// The most bytes that it reads of one file. Some formats have their size after a color profile of some megabytes.
    static constexpr qint64 maxBytes = 8 * 1024 * 1024;

    /// Reads the picture at this absolute path, and ends the read before it. It gives the `id` of the signal.
    Q_INVOKABLE quint64 read(const QString& path);
    /// Ends the read. Call it when the dialog closes.
    Q_INVOKABLE void stop();

Q_SIGNALS:
    /// The size as the picture shows, so a photo that is turned has its sides exchanged. It does not come for a link,
    /// for a drawing with no pixels such as an SVG or a PDF file, for a file that is no picture or is broken, and when
    /// the format needs more than `maxBytes` of the file. It can be missing for a raw photo of a camera that is a TIFF
    /// file, because its first picture can be a small preview.
    void sized(quint64 id, int width, int height);

private:
    struct Shared;

    void startWaiting();
    /// What one thread does.
    static void readIn(std::shared_ptr<Shared> shared, quint64 id, QString path);

    const std::shared_ptr<Shared> m_shared;
    quint64 m_lastId = 0;
    /// The path of the newest read, when there was no thread for it.
    QString m_waiting;
};

} // namespace PhosphorShellDesktop
