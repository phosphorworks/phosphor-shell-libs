// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QFuture>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPromise>
#include <QSemaphore>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVariant>
#include <QtTest/QtTest>

#include <chrono>
#include <limits>
#include <memory>
#include <vector>

using namespace PhosphorServiceSni;

namespace SniProtocolTest {

class MockSniPeer : public QDBusVirtualObject
{
public:
    QString introspect(const QString&) const override
    {
        return {};
    }

    void setMenuState(const QString& path, bool itemIsMenu)
    {
        QMutexLocker lock(&m_mutex);
        m_menuPath = path;
        m_itemIsMenu = itemIsMenu;
    }

    void setFailMenuReads(bool fail)
    {
        QMutexLocker lock(&m_mutex);
        m_failMenuReads = fail;
    }

    int menuReadCount() const
    {
        QMutexLocker lock(&m_mutex);
        return m_menuReadCount;
    }

    void setWindowIdVariant(const QVariant& value)
    {
        QMutexLocker lock(&m_mutex);
        m_windowId = value;
    }

    QStringList takeCalls()
    {
        QMutexLocker lock(&m_mutex);
        QStringList out = m_calls;
        m_calls.clear();
        return out;
    }

    QStringList callsSnapshot() const
    {
        QMutexLocker lock(&m_mutex);
        return m_calls;
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")
            && message.member() == QLatin1String("Get")) {
            const QString prop = message.arguments().value(1).toString();
            QVariant value;
            if (prop == QLatin1String("Id")) {
                value = QStringLiteral("org.example.TrayApp");
            } else if (prop == QLatin1String("Title")) {
                value = QStringLiteral("Tray App");
            } else if (prop == QLatin1String("Category")) {
                value = QStringLiteral("ApplicationStatus");
            } else if (prop == QLatin1String("Status")) {
                value = QStringLiteral("Active");
            } else if (prop == QLatin1String("WindowId")) {
                QMutexLocker lock(&m_mutex);
                value = m_windowId;
            } else if (prop == QLatin1String("ItemIsMenu")) {
                QMutexLocker lock(&m_mutex);
                if (m_failMenuReads) {
                    bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                                                      QStringLiteral("menu unavailable")));
                    return true;
                }
                value = m_itemIsMenu;
            } else if (prop == QLatin1String("Menu")) {
                QMutexLocker lock(&m_mutex);
                ++m_menuReadCount;
                if (m_failMenuReads) {
                    bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"),
                                                      QStringLiteral("menu unavailable")));
                    return true;
                }
                value = QVariant::fromValue(QDBusObjectPath(m_menuPath));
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

        if (message.interface() == QLatin1String("org.kde.StatusNotifierItem")) {
            const QString member = message.member();
            QString entry = member;
            if (member == QLatin1String("ProvideXdgActivationToken")) {
                entry += QLatin1Char(':') + message.arguments().value(0).toString();
            } else if (member == QLatin1String("Activate") || member == QLatin1String("SecondaryActivate")
                       || member == QLatin1String("ContextMenu")) {
                entry += QStringLiteral(":%1,%2")
                             .arg(message.arguments().value(0).toInt())
                             .arg(message.arguments().value(1).toInt());
            }
            {
                QMutexLocker lock(&m_mutex);
                m_calls.append(entry);
            }
            bus.send(message.createReply());
            return true;
        }

        if (message.interface() == QLatin1String("com.canonical.dbusmenu")) {
            QMutexLocker lock(&m_mutex);
            m_calls.append(QStringLiteral("%1 %2:%3")
                               .arg(message.path(), message.arguments().value(1).toString())
                               .arg(message.arguments().value(0).toInt()));
        }

        bus.send(message.createReply());
        return true;
    }

private:
    mutable QMutex m_mutex;
    QString m_menuPath = QStringLiteral("/Menu/Initial");
    bool m_itemIsMenu = false;
    bool m_failMenuReads = false;
    int m_menuReadCount = 0;
    QVariant m_windowId = QVariant::fromValue<qint32>(0);
    QStringList m_calls;
};

class MockPeerThread : public QThread
{
public:
    ~MockPeerThread() override
    {
        if (isRunning()) {
            quit();
            wait();
        }
    }

    QString sessionAddr;
    QString connName;
    QString baseService;
    bool registered = false;
    QSemaphore ready;

    MockSniPeer* peer() const
    {
        return m_peer.get();
    }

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

    void emitNewMenu(const QString& path)
    {
        QMetaObject::invokeMethod(
            m_peer.get(),
            [name = connName, path]() {
                QDBusConnection bus(name);
                QDBusMessage sig = QDBusMessage::createSignal(path, QStringLiteral("org.kde.StatusNotifierItem"),
                                                              QStringLiteral("NewMenu"));
                bus.send(sig);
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
        baseService = bus.baseService();
        m_peer = std::make_unique<MockSniPeer>();
        registered = bus.registerVirtualObject(QStringLiteral("/SniProto"), m_peer.get(), QDBusConnection::SubPath);
        ready.release();
        if (registered) {
            exec();
            bus.unregisterObject(QStringLiteral("/SniProto"));
        }
        m_peer.reset();
        QDBusConnection::disconnectFromBus(connName);
    }

private:
    std::unique_ptr<MockSniPeer> m_peer;
};

} // namespace SniProtocolTest

using SniProtocolTest::MockPeerThread;
using SniProtocolTest::MockSniPeer;

class TestSniProtocol : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_sessionAddr = QString::fromUtf8(qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        if (m_sessionAddr.isEmpty()) {
            QSKIP("no session bus available");
        }
    }

    void provideXdgActivationTokenPrecedesActionsAndSkipsWhenEmpty()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);

        MockPeerThread peerThread;
        peerThread.sessionAddr = m_sessionAddr;
        peerThread.connName = QStringLiteral("sni-proto-activation");
        peerThread.start();
        peerThread.ready.acquire();
        QVERIFY(peerThread.registered);

        const QString itemPath = QStringLiteral("/SniProto/ItemAct");
        peerThread.registerItem(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, 5000);
        StatusNotifierItem* const item = model.itemAt(0);
        QVERIFY(item != nullptr);

        // 1. Async token provider supplies a token -> ProvideXdgActivationToken sent strictly before
        //    Activate, SecondaryActivate, and ContextMenu.
        QString capturedAppId;
        int tokenIndex = 0;
        host.setActivationTokenSource([&](QWindow*, const QString& appId) {
            capturedAppId = appId;
            QPromise<QString> promise;
            auto future = promise.future();
            promise.start();
            const QString token = QStringLiteral("xdg-tok-%1").arg(++tokenIndex);
            QTimer::singleShot(10, this, [p = std::move(promise), token]() mutable {
                p.addResult(token);
                p.finish();
            });
            return future;
        });

        model.activate(0, 10, 20);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(capturedAppId, QStringLiteral("org.example.TrayApp"));
        QCOMPARE(
            peerThread.peer()->takeCalls(),
            (QStringList{QStringLiteral("ProvideXdgActivationToken:xdg-tok-1"), QStringLiteral("Activate:10,20")}));

        model.secondaryActivate(0, 30, 40);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(),
                 (QStringList{QStringLiteral("ProvideXdgActivationToken:xdg-tok-2"),
                              QStringLiteral("SecondaryActivate:30,40")}));

        model.contextMenu(0, 50, 60);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(
            peerThread.peer()->takeCalls(),
            (QStringList{QStringLiteral("ProvideXdgActivationToken:xdg-tok-3"), QStringLiteral("ContextMenu:50,60")}));

        // The path of the menu comes from the item.
        peerThread.peer()->setMenuState(QStringLiteral("/SniProto/Menu"), false);
        peerThread.emitNewMenu(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(item->menuPath(), QStringLiteral("/SniProto/Menu"), 3000);
        item->clickMenuEntry(42);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(),
                 (QStringList{QStringLiteral("ProvideXdgActivationToken:xdg-tok-4"),
                              QStringLiteral("/SniProto/Menu clicked:42")}));

        // 2. Explicit *WithToken sends the token before the action. An empty token skips ProvideXdgActivationToken.
        item->activateWithToken(7, 8, QStringLiteral("explicit-tok"));
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(
            peerThread.peer()->takeCalls(),
            (QStringList{QStringLiteral("ProvideXdgActivationToken:explicit-tok"), QStringLiteral("Activate:7,8")}));

        item->secondaryActivateWithToken(9, 10, QString());
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("SecondaryActivate:9,10")}));

        // 3. Empty token from async provider skips ProvideXdgActivationToken cleanly.
        host.setActivationTokenSource([](QWindow*, const QString&) {
            return QtFuture::makeReadyValueFuture(QString());
        });
        item->activate(11, 12);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("Activate:11,12")}));

        // 4a. Future finished with no result falls back cleanly without ProvideXdgActivationToken.
        host.setActivationTokenSource([](QWindow*, const QString&) {
            QPromise<QString> promise;
            auto future = promise.future();
            promise.start();
            promise.finish();
            return future;
        });
        item->contextMenu(13, 14);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("ContextMenu:13,14")}));

        // 4b. Explicitly canceled future falls back immediately without ProvideXdgActivationToken.
        host.setActivationTokenSource([](QWindow*, const QString&) {
            QPromise<QString> promise;
            auto future = promise.future();
            promise.start();
            future.cancel();
            promise.finish();
            return future;
        });
        item->secondaryActivate(21, 22);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("SecondaryActivate:21,22")}));

        // 4c. The app gives another menu while the token is on its way. The click goes to the menu of the click.
        auto latePromise = std::make_shared<QPromise<QString>>();
        latePromise->start();
        host.setActivationTokenSource([latePromise](QWindow*, const QString&) {
            return latePromise->future();
        });
        item->setActivationTimeout(std::chrono::seconds(20));
        item->clickMenuEntry(43);
        peerThread.peer()->setMenuState(QStringLiteral("/SniProto/OtherMenu"), false);
        peerThread.emitNewMenu(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(item->menuPath(), QStringLiteral("/SniProto/OtherMenu"), 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), QStringList());
        latePromise->addResult(QStringLiteral("late"));
        latePromise->finish();
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 2, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(),
                 (QStringList{QStringLiteral("ProvideXdgActivationToken:late"),
                              QStringLiteral("/SniProto/Menu clicked:43")}));

        // 5. Stalled future times out and falls back without ProvideXdgActivationToken.
        item->setActivationTimeout(std::chrono::milliseconds(40));
        std::shared_ptr<QPromise<QString>> stalledPromise;
        host.setActivationTokenSource([&stalledPromise](QWindow*, const QString&) {
            stalledPromise = std::make_shared<QPromise<QString>>();
            stalledPromise->start();
            return stalledPromise->future();
        });
        item->activate(15, 16);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("Activate:15,16")}));
        stalledPromise->finish();

        // 5b. Negative timeout clamps safely to 0 ms and falls back without ProvideXdgActivationToken.
        item->setActivationTimeout(std::chrono::milliseconds(-50));
        std::shared_ptr<QPromise<QString>> clampedPromise;
        host.setActivationTokenSource([&clampedPromise](QWindow*, const QString&) {
            clampedPromise = std::make_shared<QPromise<QString>>();
            clampedPromise->start();
            return clampedPromise->future();
        });
        item->activate(19, 20);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("Activate:19,20")}));
        clampedPromise->finish();

        // 6. Without custom source on offscreen platform (no Wayland), actions dispatch directly with no token.
        host.setActivationTokenSource({});
        item->activate(17, 18);
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 1, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(), (QStringList{QStringLiteral("Activate:17,18")}));

        peerThread.quit();
        QVERIFY(peerThread.wait(5000));
    }

    void concurrentActionsPreserveOrderingAndCapPendingRequests()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);

        MockPeerThread peerThread;
        peerThread.sessionAddr = m_sessionAddr;
        peerThread.connName = QStringLiteral("sni-proto-concurrent");
        peerThread.start();
        peerThread.ready.acquire();
        QVERIFY(peerThread.registered);

        const QString itemPath = QStringLiteral("/SniProto/ItemConc");
        peerThread.registerItem(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, 5000);
        StatusNotifierItem* const item = model.itemAt(0);
        QVERIFY(item != nullptr);
        item->setActivationTimeout(std::chrono::milliseconds(5000));

        // 1. Two concurrent actions resolve in reverse order. Each dispatches a non-interleaved
        //    [ProvideXdgActivationToken, Action] pair.
        std::vector<std::shared_ptr<QPromise<QString>>> promises;
        host.setActivationTokenSource([&promises](QWindow*, const QString&) {
            auto p = std::make_shared<QPromise<QString>>();
            p->start();
            promises.push_back(p);
            return p->future();
        });

        item->activate(1, 2);
        item->secondaryActivate(3, 4);
        QCOMPARE(promises.size(), std::size_t{2});

        promises[1]->addResult(QStringLiteral("tok-second"));
        promises[1]->finish();
        promises[0]->addResult(QStringLiteral("tok-first"));
        promises[0]->finish();

        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 4, 3000);
        QCOMPARE(peerThread.peer()->takeCalls(),
                 (QStringList{QStringLiteral("ProvideXdgActivationToken:tok-second"),
                              QStringLiteral("SecondaryActivate:3,4"),
                              QStringLiteral("ProvideXdgActivationToken:tok-first"), QStringLiteral("Activate:1,2")}));

        // 2. Exceeding kMaxPendingActivations (8) evicts and cancels the oldest pending future so it
        //    never dispatches even if resolved later.
        promises.clear();
        for (int i = 0; i < 10; ++i) {
            item->activate(100 + i, 200 + i);
        }
        QCOMPARE(promises.size(), std::size_t{10});
        QVERIFY(promises[0]->isCanceled());
        QVERIFY(promises[1]->isCanceled());
        QVERIFY(!promises[2]->isCanceled());

        for (std::size_t i = 0; i < promises.size(); ++i) {
            promises[i]->addResult(QStringLiteral("cap-tok-%1").arg(i));
            promises[i]->finish();
        }
        QTRY_COMPARE_WITH_TIMEOUT(peerThread.peer()->callsSnapshot().size(), 16, 3000);
        QTest::qWait(50);
        const QStringList capCalls = peerThread.peer()->takeCalls();
        QCOMPARE(capCalls.size(), 16);
        QVERIFY(!capCalls.contains(QStringLiteral("Activate:100,200")));
        QVERIFY(!capCalls.contains(QStringLiteral("Activate:101,201")));
        QVERIFY(capCalls.contains(QStringLiteral("Activate:102,202")));
        QVERIFY(capCalls.contains(QStringLiteral("Activate:109,209")));

        peerThread.quit();
        QVERIFY(peerThread.wait(5000));
    }

    void unregisteringItemCancelsInFlightActivationWithoutStaleDispatch()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);

        MockPeerThread peerThread;
        peerThread.sessionAddr = m_sessionAddr;
        peerThread.connName = QStringLiteral("sni-proto-cancel-unbind");
        peerThread.start();
        peerThread.ready.acquire();
        QVERIFY(peerThread.registered);

        const QString itemPath = QStringLiteral("/SniProto/ItemUnbind");
        peerThread.registerItem(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, 5000);
        StatusNotifierItem* const item = model.itemAt(0);
        QVERIFY(item != nullptr);
        item->setActivationTimeout(std::chrono::milliseconds(5000));

        auto inFlight = std::make_shared<QPromise<QString>>();
        inFlight->start();
        host.setActivationTokenSource([inFlight](QWindow*, const QString&) {
            return inFlight->future();
        });

        item->activate(55, 66);
        QVERIFY(!inFlight->isCanceled());

        // Disconnect the peer so StatusNotifierHost unregisters and unbinds the item while the token is in flight.
        peerThread.quit();
        QVERIFY(peerThread.wait(5000));
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 0, 5000);

        // unbindHost() must have canceled the in-flight activation future immediately.
        QVERIFY(inFlight->isCanceled());
        inFlight->addResult(QStringLiteral("late-token"));
        inFlight->finish();
        QTest::qWait(50);
    }

    void newMenuSignalRefetchesMenuPropertyAndNotifiesModel()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);

        MockPeerThread peerThread;
        peerThread.sessionAddr = m_sessionAddr;
        peerThread.connName = QStringLiteral("sni-proto-newmenu");
        peerThread.start();
        peerThread.ready.acquire();
        QVERIFY(peerThread.registered);

        const QString itemPath = QStringLiteral("/SniProto/ItemMenu");
        peerThread.registerItem(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, 5000);

        StatusNotifierItem* const item = model.itemAt(0);
        QVERIFY(item != nullptr);
        QCOMPARE(item->menuPath(), QStringLiteral("/Menu/Initial"));
        QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::MenuPathRole).toString(),
                 QStringLiteral("/Menu/Initial"));
        QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::ItemIsMenuRole).toBool(), false);

        QSignalSpy menuSpy(item, &StatusNotifierItem::menuPathChanged);
        QSignalSpy dataChangedSpy(&model, &QAbstractItemModel::dataChanged);

        peerThread.peer()->setMenuState(QStringLiteral("/Menu/Updated"), true);
        peerThread.emitNewMenu(itemPath);

        QTRY_COMPARE_WITH_TIMEOUT(item->menuPath(), QStringLiteral("/Menu/Updated"), 3000);
        QCOMPARE(item->itemIsMenu(), true);
        QCOMPARE(menuSpy.count(), 1);
        QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::MenuPathRole).toString(),
                 QStringLiteral("/Menu/Updated"));
        QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::ItemIsMenuRole).toBool(), true);
        QVERIFY(dataChangedSpy.count() >= 1);
        const QList<int> lastRoles = dataChangedSpy.last().at(2).value<QList<int>>();
        QVERIFY(lastRoles.contains(StatusNotifierItemModel::MenuPathRole));
        QVERIFY(lastRoles.contains(StatusNotifierItemModel::ItemIsMenuRole));

        // Transient D-Bus errors during async NewMenu refresh preserve the last known good menuPath and itemIsMenu.
        const int readsBeforeError = peerThread.peer()->menuReadCount();
        peerThread.peer()->setFailMenuReads(true);
        peerThread.emitNewMenu(itemPath);
        QTRY_VERIFY_WITH_TIMEOUT(peerThread.peer()->menuReadCount() > readsBeforeError, 3000);
        QTest::qWait(50);
        QCOMPARE(item->menuPath(), QStringLiteral("/Menu/Updated"));
        QCOMPARE(item->itemIsMenu(), true);
        QCOMPARE(menuSpy.count(), 1);

        // Once the peer recovers, a subsequent NewMenu updates cleanly.
        peerThread.peer()->setFailMenuReads(false);
        peerThread.peer()->setMenuState(QStringLiteral("/Menu/Recovered"), false);
        peerThread.emitNewMenu(itemPath);
        QTRY_COMPARE_WITH_TIMEOUT(item->menuPath(), QStringLiteral("/Menu/Recovered"), 3000);
        QCOMPARE(item->itemIsMenu(), false);
        QCOMPARE(menuSpy.count(), 2);

        peerThread.quit();
        QVERIFY(peerThread.wait(5000));
    }

    void windowIdReadsSignedInt32AndToleratesLegacyUint32()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);

        MockPeerThread peerThread;
        peerThread.sessionAddr = m_sessionAddr;
        peerThread.connName = QStringLiteral("sni-proto-winid");
        peerThread.start();
        peerThread.ready.acquire();
        QVERIFY(peerThread.registered);

        const auto checkWindowId = [&](const QString& itemPath, const QVariant& wireValue, qint32 expected) {
            peerThread.peer()->setWindowIdVariant(wireValue);
            const int prevCount = model.rowCount();
            peerThread.registerItem(itemPath);
            QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), prevCount + 1, 5000);
            const int row = model.rowCount() - 1;
            StatusNotifierItem* const item = model.itemAt(row);
            QVERIFY(item != nullptr);
            QCOMPARE(item->windowId(), expected);
            const QVariant roleVal = model.data(model.index(row), StatusNotifierItemModel::WindowIdRole);
            QCOMPARE(roleVal.typeId(), QMetaType::Int);
            QCOMPARE(roleVal.toInt(), expected);
        };

        // Spec-compliant signed int32 (`i`): positive, zero, negative, and extremes.
        checkWindowId(QStringLiteral("/SniProto/WinPos"), QVariant::fromValue<qint32>(0x123456), 0x123456);
        checkWindowId(QStringLiteral("/SniProto/WinZero"), QVariant::fromValue<qint32>(0), 0);
        checkWindowId(QStringLiteral("/SniProto/WinNeg"), QVariant::fromValue<qint32>(-42), -42);
        checkWindowId(QStringLiteral("/SniProto/WinMin"),
                      QVariant::fromValue<qint32>(std::numeric_limits<qint32>::min()),
                      std::numeric_limits<qint32>::min());
        checkWindowId(QStringLiteral("/SniProto/WinMax"),
                      QVariant::fromValue<qint32>(std::numeric_limits<qint32>::max()),
                      std::numeric_limits<qint32>::max());

        // Legacy non-compliant uint32 (`u`): in-range tolerated, > INT32_MAX safely returns 0 without overflow.
        checkWindowId(QStringLiteral("/SniProto/WinLegacyOk"), QVariant::fromValue<quint32>(12345u), 12345);
        checkWindowId(QStringLiteral("/SniProto/WinLegacyOverflow"), QVariant::fromValue<quint32>(0x80000001u), 0);

        peerThread.quit();
        QVERIFY(peerThread.wait(5000));
    }

private:
    QString m_sessionAddr;
};

QTEST_MAIN(TestSniProtocol)

#include "test_sni_protocol.moc"
