// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayList>
#include <QObject>
#include <QStringList>

/// The service of an app that shares the files of a drag. The test gives the keys.
class FakeShare : public QObject
{
    Q_OBJECT

public:
    Q_INVOKABLE quint64 prepare(const QByteArrayList& fileNames, const QStringList& fileIds)
    {
        names = fileNames;
        ids = fileIds;
        calls.append(QStringLiteral("prepare"));
        return refuses ? 0 : ++last;
    }
    Q_INVOKABLE void share(quint64 id)
    {
        calls.append(QStringLiteral("share %1").arg(id));
    }
    Q_INVOKABLE void end(quint64 id)
    {
        calls.append(QStringLiteral("end %1").arg(id));
    }

    Q_INVOKABLE QByteArray waitForKey(quint64 id, int limitMs)
    {
        calls.append(QStringLiteral("wait %1 for %2 ms").arg(id).arg(limitMs));
        return keyInTime;
    }

    /// What `waitForKey()` gives. Empty means that the time is over.
    QByteArray keyInTime;
    QStringList calls;
    QByteArrayList names;
    QStringList ids;
    bool refuses = false;
    /// More than 32 bits.
    quint64 last = 0x1'0000'0000;

Q_SIGNALS:
    void keyReady(quint64 id, const QByteArray& key);
};
