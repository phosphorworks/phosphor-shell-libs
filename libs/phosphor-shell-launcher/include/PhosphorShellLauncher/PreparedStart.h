// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QString>

#include <expected>
#include <memory>

namespace PhosphorShellLauncher {

/// An app that can start: its program, its command and its working folder were
/// found. `AppsProvider::prepare()` makes it. It is a value, and each copy can
/// start the app.
class PHOSPHORSHELLLAUNCHER_EXPORT PreparedStart
{
public:
    // A move copies, so that no value is without its data.
    PreparedStart(const PreparedStart& other);
    PreparedStart& operator=(const PreparedStart& other);
    ~PreparedStart();

    /// Starts it, with no second look-up. The error is an English reason for a
    /// log, also when the program is gone since the look-up. Call it only in the
    /// thread of the application object. It still waits for the disk when the
    /// system opens the program and the working folder.
    [[nodiscard]] std::expected<void, QString> start(const QString& activationToken) const;

private:
    friend class AppsProvider;
    struct Data;
    explicit PreparedStart(std::shared_ptr<const Data> data);

    std::shared_ptr<const Data> m_data;
};

} // namespace PhosphorShellLauncher
