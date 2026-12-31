// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>
#include <QSemaphore>
#include <QStringList>
#include <QThread>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

/// One call that the portal got.
struct PortalCall
{
    QString method;
    QString key;
    QVariantMap options = {};
    /// The paths of the files, the flags of their descriptors, and their first bytes.
    QStringList paths = {};
    QList<int> flags = {};
    QByteArrayList starts = {};
    QString sender = {};
};

/// The answers of `FakePortal`. It lives in the thread of the portal.
class PortalObject : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileTransfer")

public:
    /// The names of the methods that wait for `gate`, and that give an error.
    void setAnswers(const QStringList& held, const QStringList& refused)
    {
        const QMutexLocker lock(&m_mutex);
        m_held = held;
        m_refused = refused;
    }
    [[nodiscard]] QList<PortalCall> calls() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_calls;
    }

    QSemaphore gate;
    /// This many characters more in each key.
    std::atomic<int> moreOfTheKey = 0;

public Q_SLOTS:
    QString StartTransfer(const QVariantMap& options)
    {
        const QString key = QStringLiteral("key %1").arg(++m_keys) + QString(moreOfTheKey, u'x');
        return take({.method = QStringLiteral("StartTransfer"), .key = key, .options = options}) ? key : QString();
    }
    void AddFiles(const QString& key, const QList<QDBusUnixFileDescriptor>& files, const QVariantMap& options)
    {
        PortalCall call{.method = QStringLiteral("AddFiles"), .key = key, .options = options};
        for (const QDBusUnixFileDescriptor& file : files) {
            call.paths.append(QFile::symLinkTarget(QStringLiteral("/proc/self/fd/%1").arg(file.fileDescriptor())));
            call.flags.append(::fcntl(file.fileDescriptor(), F_GETFL));
            std::array<char, 16> start{};
            const ssize_t size = ::pread(file.fileDescriptor(), start.data(), start.size(), 0);
            call.starts.append(QByteArray(start.data(), std::max<ssize_t>(size, 0)));
        }
        take(std::move(call));
    }
    void StopTransfer(const QString& key)
    {
        take({.method = QStringLiteral("StopTransfer"), .key = key});
    }

private:
    bool take(PortalCall call)
    {
        call.sender = message().service();
        bool isHeld = false;
        bool isRefused = false;
        {
            const QMutexLocker lock(&m_mutex);
            isHeld = m_held.contains(call.method);
            isRefused = m_refused.contains(call.method);
            m_calls.append(call);
        }
        if (isHeld) {
            gate.acquire();
        }
        if (isRefused) {
            sendErrorReply(QStringLiteral("org.freedesktop.portal.Error.NotAllowed"), QStringLiteral("refused"));
        }
        return !isRefused;
    }

    mutable QMutex m_mutex;
    QStringList m_held;
    QStringList m_refused;
    QList<PortalCall> m_calls;
    int m_keys = 0;
};

/// A files portal on the bus of the test, in a thread of its own, so that a test can hold it.
class FakePortal
{
public:
    /// An old portal has the service and not the interface.
    enum class Kind {
        Present,
        Old,
    };

    explicit FakePortal(Kind kind = Kind::Present)
    {
        qDBusRegisterMetaType<QList<QDBusUnixFileDescriptor>>();
        object->moveToThread(&m_thread);
        m_thread.start();
        QMetaObject::invokeMethod(
            object.get(),
            [this, kind] {
                QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name());
                const QString path = QStringLiteral("/org/freedesktop/portal/documents");
                isReady = (kind == Kind::Old || bus.registerObject(path, object.get(), QDBusConnection::ExportAllSlots))
                    && bus.registerService(QStringLiteral("org.freedesktop.portal.Documents"));
            },
            Qt::BlockingQueuedConnection);
    }
    ~FakePortal()
    {
        object->setAnswers({}, {});
        object->gate.release(1000);
        m_thread.quit();
        m_thread.wait();
        // Before the connection: a call that waits for the object needs its connection.
        object.reset();
        QDBusConnection::disconnectFromBus(name());
    }
    Q_DISABLE_COPY_MOVE(FakePortal)

    [[nodiscard]] QStringList methods() const
    {
        QStringList names;
        const QList<PortalCall> all = object->calls();
        for (const PortalCall& call : all) {
            names.append(call.method);
        }
        return names;
    }

    std::unique_ptr<PortalObject> object = std::make_unique<PortalObject>();
    bool isReady = false;

private:
    static QString name()
    {
        return QStringLiteral("fake-portal");
    }

    QThread m_thread;
};
