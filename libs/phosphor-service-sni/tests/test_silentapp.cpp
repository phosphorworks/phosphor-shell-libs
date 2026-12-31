// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A tray app can answer late or never. Its silence must not stop the thread of the shell.

#include <PhosphorServiceSni/DBusMenuModel.h>
#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QtTest/QtTest>

#include <memory>
#include <utility>
#include <vector>

using namespace PhosphorServiceSni;

namespace SilentApp {

struct WireImage
{
    int width = 0;
    int height = 0;
    QByteArray data;
};

struct WireToolTip
{
    QString iconName;
    QList<WireImage> images;
    QString title;
    QString body;
};

struct WireMenuItem
{
    int id = 0;
    QVariantMap properties;
    QVariantList children;
};

} // namespace SilentApp

Q_DECLARE_METATYPE(SilentApp::WireImage)
Q_DECLARE_METATYPE(SilentApp::WireToolTip)
Q_DECLARE_METATYPE(SilentApp::WireMenuItem)

namespace SilentApp {

QDBusArgument& operator<<(QDBusArgument& arg, const WireImage& image)
{
    arg.beginStructure();
    arg << image.width << image.height << image.data;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, WireImage& image)
{
    arg.beginStructure();
    arg >> image.width >> image.height >> image.data;
    arg.endStructure();
    return arg;
}

QDBusArgument& operator<<(QDBusArgument& arg, const WireToolTip& tip)
{
    arg.beginStructure();
    arg << tip.iconName << tip.images << tip.title << tip.body;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, WireToolTip& tip)
{
    arg.beginStructure();
    arg >> tip.iconName >> tip.images >> tip.title >> tip.body;
    arg.endStructure();
    return arg;
}

QDBusArgument& operator<<(QDBusArgument& arg, const WireMenuItem& item)
{
    arg.beginStructure();
    arg << item.id << item.properties;
    arg.beginArray(QMetaType::fromType<QDBusVariant>());
    for (const QVariant& child : item.children) {
        arg << QDBusVariant(child);
    }
    arg.endArray();
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, WireMenuItem&)
{
    return arg;
}

const QString watcherName = QStringLiteral("org.kde.StatusNotifierWatcher");
const QString watcherPath = QStringLiteral("/StatusNotifierWatcher");
const QString itemInterface = QStringLiteral("org.kde.StatusNotifierItem");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString itemPath = QStringLiteral("/Silent/Item");
const QString menuPath = QStringLiteral("/Silent/Menu");

// Answers the property reads of an item and of its menu. While it holds the answers, it makes each answer when the
// call comes, and sends it only in release().
class Peer : public QDBusVirtualObject
{
public:
    QString introspect(const QString&) const override
    {
        return {};
    }

    void set(const QString& name, const QVariant& value)
    {
        QMutexLocker lock(&m_mutex);
        m_values.insert(name, value);
    }

    void setThemePath(const QString& path)
    {
        QMutexLocker lock(&m_mutex);
        m_themePath = path;
    }

    void setHolds(bool holds)
    {
        QMutexLocker lock(&m_mutex);
        m_holds = holds;
    }

    void setFails(bool fails, const QString& error = QStringLiteral("org.freedesktop.DBus.Error.Failed"))
    {
        QMutexLocker lock(&m_mutex);
        m_fails = fails;
        m_error = error;
    }

    // The next read gets no answer at all.
    void loseNext()
    {
        QMutexLocker lock(&m_mutex);
        m_losesNext = true;
    }

    int reads() const
    {
        QMutexLocker lock(&m_mutex);
        return m_reads;
    }

    void release()
    {
        std::vector<std::pair<QDBusConnection, QDBusMessage>> held;
        {
            QMutexLocker lock(&m_mutex);
            m_holds = false;
            held.swap(m_held);
        }
        for (const auto& [bus, answer] : held) {
            bus.send(answer);
        }
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        if (message.member() == QLatin1String("GetLayout")) {
            WireMenuItem child;
            child.id = 1;
            child.properties = {{QStringLiteral("label"), QStringLiteral("Entry")},
                                {QStringLiteral("icon-name"), QStringLiteral("zz-silent-app-icon")}};
            WireMenuItem root;
            root.children.append(QVariant::fromValue(child));
            bus.send(message.createReply({QVariant::fromValue<uint>(1), QVariant::fromValue(root)}));
            return true;
        }
        if (message.interface() != propertiesInterface) {
            bus.send(message.createReply());
            return true;
        }
        QMutexLocker lock(&m_mutex);
        ++m_reads;
        const QDBusMessage answer = answerTo(message);
        if (std::exchange(m_losesNext, false)) {
            message.setDelayedReply(true);
        } else if (m_holds) {
            message.setDelayedReply(true);
            m_held.emplace_back(bus, answer);
        } else {
            bus.send(answer);
        }
        return true;
    }

private:
    QDBusMessage answerTo(const QDBusMessage& message) const
    {
        if (m_fails) {
            return message.createErrorReply(m_error, QStringLiteral("not now"));
        }
        if (message.member() == QLatin1String("GetAll")) {
            return message.createReply({QVariant(m_values)});
        }
        const QString name = message.arguments().value(1).toString();
        if (message.path() == menuPath) {
            return message.createReply({QVariant::fromValue(QDBusVariant(QStringList{m_themePath}))});
        }
        if (!m_values.contains(name)) {
            return message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty"),
                                            QStringLiteral("none"));
        }
        return message.createReply({QVariant::fromValue(QDBusVariant(m_values.value(name)))});
    }

    mutable QMutex m_mutex;
    QVariantMap m_values{
        {QStringLiteral("Id"), QStringLiteral("silent")},
        {QStringLiteral("Title"), QStringLiteral("First")},
        {QStringLiteral("Category"), QStringLiteral("ApplicationStatus")},
        {QStringLiteral("Status"), QStringLiteral("Active")},
        {QStringLiteral("Menu"), QVariant::fromValue(QDBusObjectPath(menuPath))},
        {QStringLiteral("ItemIsMenu"), true},
        {QStringLiteral("WindowId"), 7},
    };
    QString m_themePath;
    bool m_holds = false;
    bool m_fails = false;
    QString m_error;
    bool m_losesNext = false;
    int m_reads = 0;
    std::vector<std::pair<QDBusConnection, QDBusMessage>> m_held;
};

// The app has a connection and a thread of its own, as a different process has.
class App : public QThread
{
public:
    explicit App(bool ownsWatcher = false, const QString& connection = QStringLiteral("silent-app"))
        : m_connection(connection)
        , m_ownsWatcher(ownsWatcher)
    {
        peer.moveToThread(this);
        start();
        m_ready.acquire();
    }

    ~App() override
    {
        quit();
        wait();
    }

    Peer peer;
    QString service;

    void registerItem()
    {
        auto call = QDBusMessage::createMethodCall(watcherName, watcherPath, watcherName,
                                                   QStringLiteral("RegisterStatusNotifierItem"));
        call << itemPath;
        send(call);
    }

    void emitItemSignal(const QString& name)
    {
        send(QDBusMessage::createSignal(itemPath, itemInterface, name));
    }

    // For an app that has the name of the watcher.
    void emitWatcherSignal(const QString& name)
    {
        auto signal = QDBusMessage::createSignal(watcherPath, watcherName, name);
        signal << QString(service + itemPath);
        send(signal);
    }

protected:
    void run() override
    {
        {
            auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_connection);
            service = bus.baseService();
            bus.registerVirtualObject(QStringLiteral("/"), &peer, QDBusConnection::SubPath);
            if (m_ownsWatcher) {
                bus.registerService(watcherName);
            }
            m_ready.release();
            exec();
            // The bus sees the end of the connection only later, and the next host would find the name taken.
            if (m_ownsWatcher) {
                bus.unregisterService(watcherName);
            }
        }
        QDBusConnection::disconnectFromBus(m_connection);
    }

private:
    void send(const QDBusMessage& message) const
    {
        QDBusConnection(m_connection).send(message);
    }

    const QString m_connection;
    QSemaphore m_ready;
    bool m_ownsWatcher = false;
};

// The longest time in which the event loop of this thread did not run.
class LoopWatch
{
public:
    LoopWatch()
    {
        m_clock.start();
        QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] {
            m_longest = qMax(m_longest, m_clock.restart());
        });
        m_timer.start(10);
    }

    qint64 longest() const
    {
        return qMax(m_longest, m_clock.elapsed());
    }

private:
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_longest = 0;
};

constexpr qint64 kLongestStop = 700;

} // namespace SilentApp

using namespace SilentApp;

class TestSilentApp : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no session bus available");
        }
        qDBusRegisterMetaType<WireImage>();
        qDBusRegisterMetaType<QList<WireImage>>();
        qDBusRegisterMetaType<WireToolTip>();
        qDBusRegisterMetaType<WireMenuItem>();
    }

    void aSilentAppDoesNotStopTheThreadAndComesWhenItAnswers()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);
        App app;
        app.peer.setHolds(true);
        LoopWatch watch;
        app.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > 0, 5000);
        QTest::qWait(2500);
        QVERIFY2(watch.longest() < kLongestStop, qPrintable(QString::number(watch.longest())));
        // No view gets an item without a name and an icon.
        QCOMPARE(host.itemCount(), 0);
        QCOMPARE(model.rowCount(), 0);

        QString titleWhenAdded;
        QStringList later;
        connect(&host, &StatusNotifierHost::itemAdded, this, [&](StatusNotifierItem* item) {
            titleWhenAdded = item->title();
            QVERIFY(item->isValid());
            connect(item, &StatusNotifierItem::titleChanged, this, [&later] {
                later.append(QStringLiteral("title"));
            });
            connect(item, &StatusNotifierItem::validChanged, this, [&later] {
                later.append(QStringLiteral("valid"));
            });
        });
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        app.peer.release();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        QCOMPARE(titleWhenAdded, QStringLiteral("First"));
        QCOMPARE(inserted.count(), 1);
        StatusNotifierItem* const item = host.itemAt(0);
        QCOMPARE(item->id(), QStringLiteral("silent"));
        QCOMPARE(item->status(), StatusNotifierItem::Status::Active);
        QCOMPARE(item->menuPath(), menuPath);
        QCOMPARE(item->itemIsMenu(), true);
        QCOMPARE(item->windowId(), 7);
        QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::TitleRole).toString(), QStringLiteral("First"));
        QTest::qWait(50);
        QCOMPARE(later, QStringList());
    }

    void aSilentAppDoesNotStopTheThreadAtAChange()
    {
        StatusNotifierHost host;
        App app;
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        const int before = app.peer.reads();
        app.peer.setHolds(true);
        LoopWatch watch;
        for (const auto* name : {"NewTitle", "NewIcon", "NewStatus", "NewToolTip", "NewMenu"}) {
            app.emitItemSignal(QString::fromLatin1(name));
        }
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > before, 5000);
        QTest::qWait(1500);
        QVERIFY2(watch.longest() < kLongestStop, qPrintable(QString::number(watch.longest())));
        // The changes that come while a read is on its way need one read more, not one each.
        QCOMPARE(app.peer.reads(), before + 1);
        app.peer.release();
        QTRY_COMPARE_WITH_TIMEOUT(app.peer.reads(), before + 2, 5000);
    }

    void theNewestValueStays()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);
        App app;
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        StatusNotifierItem* const item = host.itemAt(0);
        QStringList titles;
        connect(item, &StatusNotifierItem::titleChanged, this, [&] {
            titles.append(item->title());
            // The model has the value before the signal of the item.
            QCOMPARE(model.data(model.index(0), StatusNotifierItemModel::TitleRole).toString(), item->title());
        });
        const int before = app.peer.reads();
        app.peer.setHolds(true);
        app.peer.set(QStringLiteral("Title"), QStringLiteral("Second"));
        app.emitItemSignal(QStringLiteral("NewTitle"));
        QTRY_COMPARE_WITH_TIMEOUT(app.peer.reads(), before + 1, 5000);
        app.peer.set(QStringLiteral("Title"), QStringLiteral("Third"));
        app.emitItemSignal(QStringLiteral("NewTitle"));
        QTest::qWait(100);
        app.peer.release();
        QTRY_COMPARE_WITH_TIMEOUT(item->title(), QStringLiteral("Third"), 5000);
        QTest::qWait(50);
        QCOMPARE(titles, (QStringList{QStringLiteral("Second"), QStringLiteral("Third")}));
    }

    void aLateAnswerOfAnItemThatWentAwayDoesNothing()
    {
        // The app has the name of the watcher, so that the item can go away while the app still runs.
        App app(true);
        app.peer.setHolds(true);
        StatusNotifierHost host;
        QSignalSpy added(&host, &StatusNotifierHost::itemAdded);
        QSignalSpy count(&host, &StatusNotifierHost::itemCountChanged);
        const int before = app.peer.reads();
        app.emitWatcherSignal(QStringLiteral("StatusNotifierItemRegistered"));
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > before, 5000);
        app.emitWatcherSignal(QStringLiteral("StatusNotifierItemUnregistered"));
        QTest::qWait(100);
        app.peer.release();
        QTest::qWait(200);
        QCOMPARE(host.itemCount(), 0);
        QCOMPARE(added.count(), 0);
        QCOMPARE(count.count(), 0);
        QVERIFY(host.findChildren<StatusNotifierItem*>().isEmpty());

        // The same item can come back, and a change that is on its way then gives no signal after the end.
        app.emitWatcherSignal(QStringLiteral("StatusNotifierItemRegistered"));
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        QCOMPARE(added.count(), 1);
        QStringList late;
        connect(host.itemAt(0), &StatusNotifierItem::titleChanged, this, [&late] {
            late.append(QStringLiteral("title"));
        });
        app.peer.setHolds(true);
        app.peer.set(QStringLiteral("Title"), QStringLiteral("Late"));
        const int reads = app.peer.reads();
        app.emitItemSignal(QStringLiteral("NewTitle"));
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > reads, 5000);
        connect(&host, &StatusNotifierHost::itemRemoved, this, [&app] {
            app.peer.release();
        });
        app.emitWatcherSignal(QStringLiteral("StatusNotifierItemUnregistered"));
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 0, 5000);
        QTest::qWait(200);
        QCOMPARE(late, QStringList());
    }

    void deletingTheItemOrTheHostWithAReadOnItsWayIsSafe()
    {
        App app;
        app.peer.setHolds(true);
        auto item = std::make_unique<StatusNotifierItem>(app.service, itemPath);
        QCOMPARE(item->isValid(), false);
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > 0, 5000);
        item.reset();
        auto host = std::make_unique<StatusNotifierHost>();
        const int before = app.peer.reads();
        app.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > before, 5000);
        host.reset();
        app.peer.release();
        QTest::qWait(100);
    }

    // A signal can delete the object that sends it.
    void deletingTheItemOrTheHostInASignalOfAnAnswerIsSafe()
    {
        App app;
        for (const auto signal : {&StatusNotifierItem::titleChanged, &StatusNotifierItem::validChanged}) {
            auto* const item = new StatusNotifierItem(app.service, itemPath);
            const QPointer<StatusNotifierItem> guard(item);
            connect(item, signal, this, [item] {
                delete item;
            });
            QTRY_VERIFY_WITH_TIMEOUT(!guard, 5000);
        }

        auto host = std::make_unique<StatusNotifierHost>();
        StatusNotifierItemModel model;
        model.setHost(host.get());
        connect(host.get(), &StatusNotifierHost::itemAdded, this, [&host] {
            host.reset();
        });
        app.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(!host, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 0, 5000);
    }

    void deletingTheHostInAChangeOfTheModelIsSafe()
    {
        App app;
        auto host = std::make_unique<StatusNotifierHost>();
        StatusNotifierItemModel model;
        model.setHost(host.get());
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 1, 5000);
        connect(&model, &QAbstractItemModel::dataChanged, this, [&host] {
            host.reset();
        });
        app.peer.set(QStringLiteral("Title"), QStringLiteral("Second"));
        app.emitItemSignal(QStringLiteral("NewTitle"));
        QTRY_VERIFY_WITH_TIMEOUT(!host, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(model.rowCount(), 0, 5000);
    }

    // The host can take the item away while a handler of the item runs an event loop, such as the one of a menu.
    void anItemThatGoesAwayInItsOwnSignalGivesNoMoreSignals()
    {
        App app(true);
        StatusNotifierHost host;
        app.emitWatcherSignal(QStringLiteral("StatusNotifierItemRegistered"));
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        StatusNotifierItem* const item = host.itemAt(0);
        int late = 0;
        bool wentAway = false;
        connect(item, &StatusNotifierItem::titleChanged, this, [&] {
            app.emitWatcherSignal(QStringLiteral("StatusNotifierItemUnregistered"));
            wentAway = QTest::qWaitFor(
                [&host] {
                    return host.itemCount() == 0;
                },
                5000);
        });
        connect(item, &StatusNotifierItem::statusChanged, this, [&late] {
            ++late;
        });
        app.peer.set(QStringLiteral("Title"), QStringLiteral("Second"));
        app.peer.set(QStringLiteral("Status"), QStringLiteral("Passive"));
        app.emitItemSignal(QStringLiteral("NewTitle"));
        QTRY_VERIFY_WITH_TIMEOUT(wentAway, 6000);
        QTest::qWait(50);
        QCOMPARE(late, 0);
    }

    // The next host must not find the name of the watcher taken: an item that registers then is lost. The copy of the
    // connection keeps it open, so the bus frees the name only when the app gives it back.
    void anAppGivesTheNameOfTheWatcherBackAtItsEnd()
    {
        const auto name = QStringLiteral("owner-app");
        auto owner = std::make_unique<App>(true, name);
        const QDBusConnection open(name);
        QVERIFY(open.isConnected());
        owner.reset();
        StatusNotifierHost host;
        App app;
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
    }

    // The place of an item in the bar does not depend on how fast its app answers.
    void theItemsHaveTheOrderOfTheirRegistrations()
    {
        StatusNotifierHost host;
        StatusNotifierItemModel model;
        model.setHost(&host);
        App slow;
        App fast(false, QStringLiteral("fast-app"));
        fast.peer.set(QStringLiteral("Title"), QStringLiteral("Fast"));
        slow.peer.setHolds(true);
        slow.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(slow.peer.reads() > 0, 5000);
        fast.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        slow.peer.release();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 2, 5000);
        const auto title = [&model](int row) {
            return model.data(model.index(row), StatusNotifierItemModel::TitleRole).toString();
        };
        QCOMPARE(title(0), QStringLiteral("First"));
        QCOMPARE(title(1), QStringLiteral("Fast"));
        QCOMPARE(host.itemAt(0)->title(), QStringLiteral("First"));
        StatusNotifierItemModel other;
        other.setHost(&host);
        QCOMPARE(other.data(other.index(0), StatusNotifierItemModel::TitleRole).toString(), QStringLiteral("First"));
        // Each row still follows its own app.
        fast.peer.set(QStringLiteral("Title"), QStringLiteral("Faster"));
        fast.emitItemSignal(QStringLiteral("NewTitle"));
        QTRY_COMPARE_WITH_TIMEOUT(title(1), QStringLiteral("Faster"), 5000);
        QCOMPARE(title(0), QStringLiteral("First"));
    }

    // The next read comes by itself, because the app can have no more changes.
    void anAppThatLosesAReadIsReadAgain()
    {
        StatusNotifierHost host;
        App app;
        app.peer.loseNext();
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(app.peer.reads(), 1, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 15000);
        QCOMPARE(app.peer.reads(), 2);
    }

    // The error of a read without an answer can also come from the app, at once.
    void anAppThatSendsTheErrorOfALostReadGetsNoFlood()
    {
        StatusNotifierHost host;
        App app;
        app.peer.setFails(true, QStringLiteral("org.freedesktop.DBus.Error.NoReply"));
        app.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > 0, 5000);
        QTest::qWait(1000);
        QVERIFY2(app.peer.reads() <= 6, qPrintable(QString::number(app.peer.reads())));
        app.peer.setFails(false);
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
    }

    // An app can register before its object is there.
    void anAppWhoseFirstAnswerIsAnErrorIsReadAgain()
    {
        StatusNotifierHost host;
        App app;
        app.peer.setFails(true);
        app.registerItem();
        QTRY_VERIFY_WITH_TIMEOUT(app.peer.reads() > 0, 5000);
        app.peer.setFails(false);
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        QCOMPARE(host.itemAt(0)->title(), QStringLiteral("First"));
    }

    void anAppThatStillGivesErrorsComesAtItsNextChange()
    {
        StatusNotifierHost host;
        App app;
        app.peer.setFails(true);
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(app.peer.reads(), 6, 15000);
        QTest::qWait(300);
        QCOMPARE(host.itemCount(), 0);
        app.peer.setFails(false);
        app.emitItemSignal(QStringLiteral("NewIcon"));
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        QCOMPARE(host.itemAt(0)->title(), QStringLiteral("First"));
    }

    void imagesAndToolTipsArriveWhole()
    {
        App app;
        WireImage image{1, 1, QByteArray::fromHex("ff102030")};
        app.peer.set(QStringLiteral("IconPixmap"), QVariant::fromValue(QList<WireImage>{image}));
        app.peer.set(
            QStringLiteral("ToolTip"),
            QVariant::fromValue(WireToolTip{QString(), {image}, QStringLiteral("Tip"), QStringLiteral("Body")}));
        StatusNotifierHost host;
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        StatusNotifierItem* const item = host.itemAt(0);
        QCOMPARE(item->iconImage().size(), QSize(1, 1));
        QCOMPARE(item->iconImage().pixel(0, 0), qRgba(0x10, 0x20, 0x30, 0xff));
        QCOMPARE(item->toolTipTitle(), QStringLiteral("Tip"));
        QCOMPARE(item->toolTipBody(), QStringLiteral("Body"));
    }

    void valuesOfAWrongTypeCountAsEmpty()
    {
        App app;
        app.peer.set(QStringLiteral("Title"), 5);
        app.peer.set(QStringLiteral("IconPixmap"), QStringLiteral("no image"));
        app.peer.set(QStringLiteral("AttentionIconPixmap"), QVariant::fromValue(QList<int>{1, 2}));
        app.peer.set(QStringLiteral("ToolTip"), QVariant::fromValue(WireImage{1, 1, QByteArray(4, '\0')}));
        app.peer.set(QStringLiteral("Menu"), 3);
        app.peer.set(QStringLiteral("ItemIsMenu"), QStringLiteral("yes"));
        StatusNotifierHost host;
        app.registerItem();
        QTRY_COMPARE_WITH_TIMEOUT(host.itemCount(), 1, 5000);
        StatusNotifierItem* const item = host.itemAt(0);
        QCOMPARE(item->id(), QStringLiteral("silent"));
        QCOMPARE(item->title(), QString());
        QVERIFY(item->iconImage().isNull());
        QVERIFY(item->attentionIconImage().isNull());
        QCOMPARE(item->toolTipTitle(), QString());
        QCOMPARE(item->menuPath(), QString());
        QCOMPARE(item->itemIsMenu(), false);
    }

    void aSilentAppDoesNotStopTheThreadForItsMenu()
    {
        QTemporaryDir theme;
        QImage icon(16, 16, QImage::Format_ARGB32);
        icon.fill(Qt::red);
        QVERIFY(icon.save(theme.filePath(QStringLiteral("zz-silent-app-icon.png"))));
        App app;
        app.peer.setThemePath(theme.path());
        app.peer.setHolds(true);
        LoopWatch watch;
        DBusMenuModel menu;
        menu.setService(app.service);
        menu.setPath(menuPath);
        QTRY_COMPARE_WITH_TIMEOUT(menu.rowCount(), 1, 5000);
        QTest::qWait(1000);
        QVERIFY2(watch.longest() < kLongestStop, qPrintable(QString::number(watch.longest())));
        const QModelIndex row = menu.index(0);
        QVERIFY(menu.data(row, DBusMenuModel::IconImageRole).value<QImage>().isNull());

        // The folder of the icons comes after the entries, and the icon then shows.
        QSignalSpy changed(&menu, &QAbstractItemModel::dataChanged);
        app.peer.release();
        QTRY_VERIFY_WITH_TIMEOUT(!menu.data(row, DBusMenuModel::IconImageRole).value<QImage>().isNull(), 5000);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.first().at(2).value<QList<int>>(),
                 (QList<int>{DBusMenuModel::IconUrlRole, DBusMenuModel::IconImageRole, DBusMenuModel::IconIsMaskRole}));
    }
};

QTEST_MAIN(TestSilentApp)

#include "test_silentapp.moc"
