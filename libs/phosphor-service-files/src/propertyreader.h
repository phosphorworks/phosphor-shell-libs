// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileProperties.h>

#include <QByteArrayList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

namespace PhosphorServiceFiles {

/// What one read works on.
struct PropertyRequest
{
    quint64 id = 0;
    QString folder;
    QString home;
    QByteArrayList fileNames;
    QStringList fileIds;
};

/// Does one read of `FileProperties`, in a thread of its own.
class PropertyReader : public QObject
{
    Q_OBJECT

public:
    /// `canceled` ends the work at the next entry.
    explicit PropertyReader(std::shared_ptr<const std::atomic<bool>> canceled);

    void read(const PropertyRequest& request);

Q_SIGNALS:
    void found(const PhosphorServiceFiles::FilePropertiesResult& result);
    void sized(quint64 id, quint64 size);
    void unsized(quint64 id);
    /// Always the last one. No file is open then.
    void ended();

private:
    void readEntries(const PropertyRequest& request);

    const std::shared_ptr<const std::atomic<bool>> m_canceled;
};

} // namespace PhosphorServiceFiles
