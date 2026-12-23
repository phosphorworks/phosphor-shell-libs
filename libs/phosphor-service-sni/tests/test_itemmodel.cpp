// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>

#include <QAbstractItemModelTester>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QMetaObject>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>
#include <QtTest/QtTest>

#include <memory>

using namespace PhosphorServiceSni;

namespace {

class TestSniPeer : public QDBusVirtualObject
{
public:
    QString introspect(const QString&) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")
            && message.member() == QLatin1String("Get")) {
            const QString prop = message.arguments().value(1).toString();
            QVariant value;
            if (prop == QLatin1String("Id") || prop == QLatin1String("Title")) {
                value = message.path();
            } else if (prop == QLatin1String("Category")) {
                value = QStringLiteral("ApplicationStatus");
            } else if (prop == QLatin1String("Status")) {
                value = QStringLiteral("Active");
            } else if (prop == QLatin1String("ItemIsMenu")) {
                value = false;
            } else if (prop == QLatin1String("Menu")) {
                value = QVariant::fromValue(QDBusObjectPath(QStringLiteral("/Menu")));
            } else if (prop.endsWith(QLatin1String("Name")) || prop == QLatin1String("IconThemePath")) {
                value = QString();
            } else {
                bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty"),
                                                  QStringLiteral("none")));
                return true;
            }
            bus.send(message.createReply({QVariant::fromValue(QDBusVariant(value))}));
            return true;
        }
        bus.send(message.createReply());
        return true;
    }
};

class TestPeerThread : public QThread
{
public:
    ~TestPeerThread() override
    {
        if (isRunning()) {
            quit();
            wait();
        }
    }

    QString sessionAddr;
    QString connName;
    bool registered = false;
    QSemaphore ready;

    void registerItem(const QString& path)
    {
        QMetaObject::invokeMethod(
            m_peer.get(),
            [name = connName, path]() {
                QDBusConnection bus(name);
                QDBusMessage call = QDBusMessage::createMethodCall(
                    QStringLiteral("org.kde.StatusNotifierWatcher"), QStringLiteral("/StatusNotifierWatcher"),
                    QStringLiteral("org.kde.StatusNotifierWatcher"), QStringLiteral("RegisterStatusNotifierItem"));
                call << path;
                bus.send(call);
            },
            Qt::QueuedConnection);
    }

protected:
    void run() override
    {
        auto bus = QDBusConnection::connectToBus(sessionAddr, connName);
        if (!bus.isConnected()) {
            ready.release();
            return;
        }
        m_peer = std::make_unique<TestSniPeer>();
        registered =
            bus.registerVirtualObject(QStringLiteral("/ItemModelTest"), m_peer.get(), QDBusConnection::SubPath);
        ready.release();
        if (registered) {
            exec();
            bus.unregisterObject(QStringLiteral("/ItemModelTest"));
        }
        m_peer.reset();
        QDBusConnection::disconnectFromBus(connName);
    }

private:
    std::unique_ptr<TestSniPeer> m_peer;
};

} // namespace

class TestItemModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void emptyWithoutHost()
    {
        StatusNotifierItemModel m;
        QCOMPARE(m.rowCount(), 0);
        QVERIFY(!m.host());
    }

    void rolesCoverEverythingWeNeed()
    {
        StatusNotifierItemModel m;
        const auto roles = m.roleNames();
        QCOMPARE(roles[StatusNotifierItemModel::IdRole], QByteArrayLiteral("itemId"));
        QCOMPARE(roles[StatusNotifierItemModel::TitleRole], QByteArrayLiteral("title"));
        QCOMPARE(roles[StatusNotifierItemModel::CategoryRole], QByteArrayLiteral("category"));
        QCOMPARE(roles[StatusNotifierItemModel::StatusRole], QByteArrayLiteral("status"));
        QCOMPARE(roles[StatusNotifierItemModel::IconUrlRole], QByteArrayLiteral("iconUrl"));
        QCOMPARE(roles[StatusNotifierItemModel::OverlayIconUrlRole], QByteArrayLiteral("overlayIconUrl"));
        QCOMPARE(roles[StatusNotifierItemModel::AttentionIconUrlRole], QByteArrayLiteral("attentionIconUrl"));
        QCOMPARE(roles[StatusNotifierItemModel::IconImageRole], QByteArrayLiteral("iconImage"));
        QCOMPARE(roles[StatusNotifierItemModel::OverlayIconImageRole], QByteArrayLiteral("overlayIconImage"));
        QCOMPARE(roles[StatusNotifierItemModel::AttentionIconImageRole], QByteArrayLiteral("attentionIconImage"));
        QCOMPARE(roles[StatusNotifierItemModel::ToolTipTitleRole], QByteArrayLiteral("toolTipTitle"));
        QCOMPARE(roles[StatusNotifierItemModel::ToolTipBodyRole], QByteArrayLiteral("toolTipBody"));
        QCOMPARE(roles[StatusNotifierItemModel::MenuPathRole], QByteArrayLiteral("menuPath"));
        QCOMPARE(roles[StatusNotifierItemModel::ItemIsMenuRole], QByteArrayLiteral("itemIsMenu"));
        QCOMPARE(roles[StatusNotifierItemModel::DBusServiceRole], QByteArrayLiteral("dbusService"));
        QCOMPARE(roles[StatusNotifierItemModel::DBusPathRole], QByteArrayLiteral("dbusPath"));
        QCOMPARE(roles[StatusNotifierItemModel::ItemObjectRole], QByteArrayLiteral("item"));
        QCOMPARE(roles[StatusNotifierItemModel::WindowIdRole], QByteArrayLiteral("windowId"));
        QCOMPARE(roles[StatusNotifierItemModel::IconIsMaskRole], QByteArrayLiteral("iconIsMask"));
        QCOMPARE(roles[StatusNotifierItemModel::OverlayIconIsMaskRole], QByteArrayLiteral("overlayIconIsMask"));
        QCOMPARE(roles[StatusNotifierItemModel::AttentionIconIsMaskRole], QByteArrayLiteral("attentionIconIsMask"));
    }

    void hostChangeFiresSignal()
    {
        StatusNotifierItemModel m;
        QSignalSpy spy(&m, &StatusNotifierItemModel::hostChanged);

        StatusNotifierHost host;
        m.setHost(&host);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(m.host(), &host);

        // Re-assigning the same host is a no-op.
        m.setHost(&host);
        QCOMPARE(spy.count(), 1);
    }

    void detachingHostClearsCount()
    {
        StatusNotifierItemModel m;
        StatusNotifierHost host;
        m.setHost(&host);
        m.setHost(nullptr);
        QCOMPARE(m.rowCount(), 0);
        QVERIFY(!m.host());
    }

    void invalidRowActionsAreSafe()
    {
        StatusNotifierItemModel m;
        m.activate(-1, 0, 0);
        m.activate(0, 0, 0);
        m.activate(1000, 0, 0);
        m.contextMenu(-1, 0, 0);
        m.secondaryActivate(0, 0, 0);
        m.scroll(0, 1, QStringLiteral("vertical"));
        QVERIFY(true);
    }

    void modelTesterReentrantHostSwapAndHostDestroyDuringTransaction()
    {
        const QByteArray sessionAddr = qgetenv("DBUS_SESSION_BUS_ADDRESS");
        if (sessionAddr.isEmpty()) {
            QSKIP("no session bus available");
        }

        // 1. Populated host swap during modelAboutToBeReset stays balanced.
        {
            StatusNotifierHost firstHost;
            TestPeerThread peer;
            peer.sessionAddr = QString::fromUtf8(sessionAddr);
            peer.connName = QStringLiteral("itemmodel-peer-1");
            peer.start();
            peer.ready.acquire();
            QVERIFY(peer.registered);
            peer.registerItem(QStringLiteral("/ItemModelTest/Item1"));
            QTRY_COMPARE_WITH_TIMEOUT(firstHost.itemCount(), 1, 5000);

            StatusNotifierHost secondHost;
            StatusNotifierItemModel model;
            QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
            QSignalSpy resetAboutSpy(&model, &QAbstractItemModel::modelAboutToBeReset);
            QSignalSpy resetEndSpy(&model, &QAbstractItemModel::modelReset);

            bool swapped = false;
            connect(&model, &QAbstractItemModel::modelAboutToBeReset, &model, [&]() {
                if (!swapped) {
                    swapped = true;
                    model.setHost(&secondHost);
                }
            });

            model.setHost(&firstHost);
            QVERIFY(swapped);
            QVERIFY(resetAboutSpy.count() > 0);
            QCOMPARE(resetAboutSpy.count(), resetEndSpy.count());
            QCOMPARE(model.host(), &secondHost);

            peer.quit();
            QVERIFY(peer.wait(5000));
        }

        // 2. Destroying the attached host during rowsAboutToBeInserted clears rows and emits signals.
        {
            auto host = std::make_unique<StatusNotifierHost>();
            StatusNotifierItemModel model;
            QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
            model.setHost(host.get());
            QSignalSpy hostChangedSpy(&model, &StatusNotifierItemModel::hostChanged);
            QSignalSpy countChangedSpy(&model, &StatusNotifierItemModel::countChanged);

            bool destroyedHost = false;
            connect(&model, &QAbstractItemModel::rowsAboutToBeInserted, &model, [&]() {
                if (!destroyedHost) {
                    destroyedHost = true;
                    host.reset();
                }
            });

            TestPeerThread peer;
            peer.sessionAddr = QString::fromUtf8(sessionAddr);
            peer.connName = QStringLiteral("itemmodel-peer-2");
            peer.start();
            peer.ready.acquire();
            QVERIFY(peer.registered);
            peer.registerItem(QStringLiteral("/ItemModelTest/Item2"));
            QTRY_VERIFY_WITH_TIMEOUT(destroyedHost, 5000);

            QCOMPARE(model.host(), nullptr);
            QCOMPARE(model.rowCount(), 0);
            QVERIFY(hostChangedSpy.count() >= 1);
            QVERIFY(countChangedSpy.count() >= 1);

            peer.quit();
            QVERIFY(peer.wait(5000));
        }
    }
};

QTEST_MAIN(TestItemModel)
#include "test_itemmodel.moc"
