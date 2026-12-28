// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

/// A temporary folder that holds HOME and each XDG folder of the test, so that
/// no test can reach the files or the session of the user. Make it first.
class TestHome
{
public:
    TestHome()
    {
        if (!m_folder.isValid()) {
            qFatal("no temporary folder");
        }
        for (const char* const variable :
             {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_RUNTIME_DIR"}) {
            const QString folder = path(QString::fromLatin1(variable));
            if (!QDir().mkpath(folder) || !qputenv(variable, QFile::encodeName(folder))) {
                qFatal("cannot make a folder of the test");
            }
        }
        const QByteArray bus = "unix:path=" + QFile::encodeName(path(QStringLiteral("no-bus")));
        qputenv("DBUS_SESSION_BUS_ADDRESS", bus);
        // No program listens here, so the look of the user does not change a size.
        for (const char* const variable : {"PHOSPHOR_APPEARANCE_SOCKET", "PHOSPHOR_PLACEMENT_SOCKET"}) {
            qputenv(variable, QFile::encodeName(path(QStringLiteral("no-socket"))));
        }
    }

    [[nodiscard]] QString path(const QString& name) const
    {
        return m_folder.filePath(name);
    }

private:
    QTemporaryDir m_folder;
};
