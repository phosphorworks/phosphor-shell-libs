// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "appcatalog.h"
#include "applinkworker.h"
#include "mimeappsfile.h"

#include <PhosphorServiceFiles/FileOpener.h>

#include <QByteArrayList>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

namespace PhosphorServiceFiles {

/// One call of the program. It holds all that the worker needs.
struct FileOpenRequest
{
    quint64 id = 0;
    FileOpener::Operation operation = FileOpener::Operation::NoOperation;
    /// The folder, the store and the environment, also for the start of an app
    /// link.
    AppLinkRequest link;
    MimeAppsPlaces mimeApps;
    QByteArrayList fileNames;
    QString appId;
    /// For `SetDefaultApp`. For `OpenAddress`, the type whose app opens an address that has no app for its scheme.
    QString mimeType;
    /// For `OpenAddress`.
    QString address;
};

/// Runs the calls in a thread of its own, in their order. It keeps the apps
/// that it read.
class FileOpenWorker : public QObject
{
    Q_OBJECT

public:
    explicit FileOpenWorker(std::shared_ptr<const std::atomic<bool>> canceled);

    /// Does nothing when the worker is canceled. A call that runs looks at the
    /// flag between the entries, and before the first start.
    void run(const FileOpenRequest& request);

Q_SIGNALS:
    void finished(const PhosphorServiceFiles::FileOpenResult& result);

private:
    const std::shared_ptr<const std::atomic<bool>> m_canceled;
    AppCatalog m_catalog;
};

} // namespace PhosphorServiceFiles
