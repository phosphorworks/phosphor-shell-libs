// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/DBusMenuModel.h>
#include <PhosphorServiceSni/StatusNotifierHost.h>
#include <PhosphorServiceSni/StatusNotifierItem.h>
#include <PhosphorServiceSni/StatusNotifierItemModel.h>
#include <PhosphorServiceSni/TrayItems.h>

#include <QAbstractListModel>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDeadlineTimer>
#include <QMetaObject>
#include <QPointer>
#include <QSemaphore>
#include <QThread>
#include <QtTest/QtTest>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <new>

using namespace PhosphorServiceSni;

namespace {

thread_local bool g_countAllocs = false;
thread_local quint64 g_allocCount = 0;
thread_local quint64 g_allocBytes = 0;

struct AllocScope
{
    AllocScope()
    {
        g_allocCount = 0;
        g_allocBytes = 0;
        g_countAllocs = true;
    }
    ~AllocScope()
    {
        g_countAllocs = false;
    }
    [[nodiscard]] quint64 count() const noexcept
    {
        return g_allocCount;
    }
    [[nodiscard]] quint64 bytes() const noexcept
    {
        return g_allocBytes;
    }
};

#if defined(__SANITIZE_ADDRESS__)
#define SNI_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SNI_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define SNI_BENCH_NOINLINE __attribute__((noinline))
#else
#define SNI_BENCH_NOINLINE
#endif

void logAllocs(const char* name, quint64 count, quint64 bytes)
{
#if defined(SNI_UNDER_ASAN)
    Q_UNUSED(count);
    Q_UNUSED(bytes);
    qInfo() << name << "allocs: n/a (ASan)";
#else
    qInfo() << name << "allocs:" << count << "bytes:" << bytes;
#endif
}

template<typename Pred>
bool waitUntil(Pred&& pred, int timeoutMs = 5000)
{
    QDeadlineTimer deadline(timeoutMs);
    while (!pred()) {
        if (deadline.hasExpired()) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return true;
}

} // namespace

#if !defined(SNI_UNDER_ASAN)
SNI_BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

SNI_BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

SNI_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

SNI_BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

SNI_BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

SNI_BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

SNI_BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

SNI_BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

namespace SniBench {

struct WireLayoutItem
{
    int id = 0;
    QVariantMap properties;
    QList<QVariant> children;
};

struct WirePropUpdate
{
    int id = 0;
    QVariantMap properties;
};

struct WireRemovedKeys
{
    int id = 0;
    QStringList keys;
};

} // namespace SniBench

Q_DECLARE_METATYPE(SniBench::WireLayoutItem)
Q_DECLARE_METATYPE(SniBench::WirePropUpdate)
Q_DECLARE_METATYPE(QList<SniBench::WirePropUpdate>)
Q_DECLARE_METATYPE(SniBench::WireRemovedKeys)
Q_DECLARE_METATYPE(QList<SniBench::WireRemovedKeys>)

static QDBusArgument& operator<<(QDBusArgument& arg, const SniBench::WireLayoutItem& item)
{
    arg.beginStructure();
    arg << item.id << item.properties << item.children;
    arg.endStructure();
    return arg;
}

static const QDBusArgument& operator>>(const QDBusArgument& arg, SniBench::WireLayoutItem& item)
{
    arg.beginStructure();
    arg >> item.id >> item.properties >> item.children;
    arg.endStructure();
    return arg;
}

static QDBusArgument& operator<<(QDBusArgument& arg, const SniBench::WirePropUpdate& item)
{
    arg.beginStructure();
    arg << item.id << item.properties;
    arg.endStructure();
    return arg;
}

static const QDBusArgument& operator>>(const QDBusArgument& arg, SniBench::WirePropUpdate& item)
{
    arg.beginStructure();
    arg >> item.id >> item.properties;
    arg.endStructure();
    return arg;
}

static QDBusArgument& operator<<(QDBusArgument& arg, const SniBench::WireRemovedKeys& item)
{
    arg.beginStructure();
    arg << item.id << item.keys;
    arg.endStructure();
    return arg;
}

static const QDBusArgument& operator>>(const QDBusArgument& arg, SniBench::WireRemovedKeys& item)
{
    arg.beginStructure();
    arg >> item.id >> item.keys;
    arg.endStructure();
    return arg;
}

namespace SniBench {

constexpr int kTrayItemCount = 32;
constexpr int kMenuRowCount = 80;
constexpr int kSniItemCount = 16;

class BenchTraySource : public QAbstractListModel
{
public:
    struct Row
    {
        QString id;
        QString title;
        QString category = QStringLiteral("ApplicationStatus");
        StatusNotifierItem::Status status = StatusNotifierItem::Status::Active;
        QString iconUrl;
        QString toolTipTitle;
        QString toolTipBody;
        QString menuPath = QStringLiteral("/Menu");
        bool itemIsMenu = false;
        QString dbusService;
        QString dbusPath = QStringLiteral("/StatusNotifierItem");
        QPointer<QObject> object;
    };

    QList<Row> rows;

    BenchTraySource()
    {
        rows.reserve(kTrayItemCount);
        for (int i = 0; i < kTrayItemCount; ++i) {
            Row r;
            r.id = QStringLiteral("app-%1").arg(i);
            r.title = QStringLiteral("Tray App %1").arg(i);
            r.status = (i % 7 == 0) ? StatusNotifierItem::Status::NeedsAttention : StatusNotifierItem::Status::Active;
            r.iconUrl = QStringLiteral("image://fixture/app-%1").arg(i);
            r.toolTipTitle = r.title;
            r.toolTipBody = QStringLiteral("Running status %1").arg(i);
            r.dbusService = QStringLiteral(":1.%1").arg(100 + i);
            r.object = new QObject(this);
            rows.append(std::move(r));
        }
    }

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : rows.size();
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= rows.size()) {
            return {};
        }
        const Row& r = rows.at(index.row());
        switch (role) {
        case StatusNotifierItemModel::IdRole:
            return r.id;
        case StatusNotifierItemModel::TitleRole:
            return r.title;
        case StatusNotifierItemModel::CategoryRole:
            return r.category;
        case StatusNotifierItemModel::StatusRole:
            return QVariant::fromValue(r.status);
        case StatusNotifierItemModel::IconUrlRole:
            return r.iconUrl;
        case StatusNotifierItemModel::ToolTipTitleRole:
            return r.toolTipTitle;
        case StatusNotifierItemModel::ToolTipBodyRole:
            return r.toolTipBody;
        case StatusNotifierItemModel::MenuPathRole:
            return r.menuPath;
        case StatusNotifierItemModel::ItemIsMenuRole:
            return r.itemIsMenu;
        case StatusNotifierItemModel::DBusServiceRole:
            return r.dbusService;
        case StatusNotifierItemModel::DBusPathRole:
            return r.dbusPath;
        case StatusNotifierItemModel::ItemObjectRole:
            return QVariant::fromValue(r.object.data());
        default:
            return {};
        }
    }

    QHash<int, QByteArray> roleNames() const override
    {
        static const QHash<int, QByteArray> kRoles = StatusNotifierItemModel().roleNames();
        return kRoles;
    }

    void bumpRow(int row, int step)
    {
        rows[row].title = QStringLiteral("Tray App %1 (%2)").arg(row).arg(step);
        rows[row].status =
            ((row + step) % 5 == 0) ? StatusNotifierItem::Status::NeedsAttention : StatusNotifierItem::Status::Active;
        const QModelIndex idx = index(row, 0);
        Q_EMIT dataChanged(idx, idx, {StatusNotifierItemModel::TitleRole, StatusNotifierItemModel::StatusRole});
    }
};

class BenchMenuPeer : public QDBusVirtualObject
{
public:
    uint revision = 1;

    QString introspect(const QString&) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        if (message.member() == QLatin1String("GetLayout")) {
            WireLayoutItem root;
            root.id = 0;
            root.children.reserve(kMenuRowCount);
            for (int i = 1; i <= kMenuRowCount; ++i) {
                WireLayoutItem child;
                child.id = i;
                QVariantMap props;
                if (i % 10 == 0) {
                    props.insert(QStringLiteral("type"), QStringLiteral("separator"));
                } else {
                    props.insert(QStringLiteral("type"), QStringLiteral("standard"));
                    props.insert(QStringLiteral("label"), QStringLiteral("_Action && Item &%1").arg(i));
                    props.insert(QStringLiteral("enabled"), (i % 4) != 0);
                    props.insert(QStringLiteral("visible"), true);
                    if (i % 3 == 0) {
                        props.insert(QStringLiteral("toggle-type"), QStringLiteral("checkmark"));
                        props.insert(QStringLiteral("toggle-state"), (i % 2));
                    }
                    if (i % 5 == 0) {
                        props.insert(QStringLiteral("children-display"), QStringLiteral("submenu"));
                    }
                    if (i % 2 == 0) {
                        const QList<QStringList> chord{
                            {QStringLiteral("Control"), QStringLiteral("Shift"), QStringLiteral("K")}};
                        props.insert(QStringLiteral("shortcut"), QVariant::fromValue(chord));
                    }
                }
                child.properties = std::move(props);
                root.children.append(QVariant::fromValue(child));
            }
            QVariantList out;
            out << revision << QVariant::fromValue(root);
            bus.send(message.createReply(out));
            return true;
        }
        if (message.member() == QLatin1String("Get")
            && message.interface() == QLatin1String("org.freedesktop.DBus.Properties")) {
            bus.send(message.createReply({QVariant::fromValue(QDBusVariant(QStringList{}))}));
            return true;
        }
        bus.send(message.createReply());
        return true;
    }
};

class BenchSniPeer : public QDBusVirtualObject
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
            const QString path = message.path();
            QVariant value;
            if (prop == QLatin1String("Id") || prop == QLatin1String("Title")) {
                value = path;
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

class BenchPeerThread : public QThread
{
public:
    ~BenchPeerThread() override
    {
        if (isRunning()) {
            quit();
            wait();
        }
    }

    QString sessionAddr;
    QString peerService;
    QSemaphore ready;

    void emitPropUpdateBurst(int round)
    {
        QMetaObject::invokeMethod(
            m_menuPeer.get(),
            [round]() {
                QList<WirePropUpdate> updates;
                updates.reserve(40);
                for (int i = 1; i <= 40; ++i) {
                    WirePropUpdate u;
                    u.id = i * 2;
                    u.properties.insert(QStringLiteral("label"),
                                        QStringLiteral("_Updated &%1-%2").arg(u.id).arg(round));
                    u.properties.insert(QStringLiteral("toggle-state"), round % 2);
                    updates.append(std::move(u));
                }
                QDBusMessage sig =
                    QDBusMessage::createSignal(QStringLiteral("/BenchMenu"), QStringLiteral("com.canonical.dbusmenu"),
                                               QStringLiteral("ItemsPropertiesUpdated"));
                sig << QVariant::fromValue(updates) << QVariant::fromValue(QList<WireRemovedKeys>{});
                QDBusConnection(QStringLiteral("sni-bench-peer")).send(sig);
            },
            Qt::QueuedConnection);
    }

    void registerSniItems(int count)
    {
        QMetaObject::invokeMethod(
            m_sniPeer.get(),
            [count]() {
                QDBusConnection bus(QStringLiteral("sni-bench-peer"));
                for (int i = 0; i < count; ++i) {
                    QDBusMessage call = QDBusMessage::createMethodCall(
                        QStringLiteral("org.kde.StatusNotifierWatcher"), QStringLiteral("/StatusNotifierWatcher"),
                        QStringLiteral("org.kde.StatusNotifierWatcher"), QStringLiteral("RegisterStatusNotifierItem"));
                    call << QStringLiteral("/BenchSni/Item%1").arg(i);
                    bus.send(call);
                }
            },
            Qt::QueuedConnection);
    }

protected:
    void run() override
    {
        auto bus = QDBusConnection::connectToBus(sessionAddr, QStringLiteral("sni-bench-peer"));
        if (!bus.isConnected()) {
            ready.release();
            return;
        }
        m_menuPeer = std::make_unique<BenchMenuPeer>();
        m_sniPeer = std::make_unique<BenchSniPeer>();
        const bool menuOk = bus.registerVirtualObject(QStringLiteral("/BenchMenu"), m_menuPeer.get());
        const bool sniOk =
            bus.registerVirtualObject(QStringLiteral("/BenchSni"), m_sniPeer.get(), QDBusConnection::SubPath);
        if (menuOk && sniOk) {
            peerService = bus.baseService();
        }
        ready.release();
        if (menuOk && sniOk) {
            exec();
        }
        if (menuOk) {
            bus.unregisterObject(QStringLiteral("/BenchMenu"));
        }
        if (sniOk) {
            bus.unregisterObject(QStringLiteral("/BenchSni"));
        }
        m_menuPeer.reset();
        m_sniPeer.reset();
        QDBusConnection::disconnectFromBus(QStringLiteral("sni-bench-peer"));
    }

private:
    std::unique_ptr<BenchMenuPeer> m_menuPeer;
    std::unique_ptr<BenchSniPeer> m_sniPeer;
};

} // namespace SniBench

using namespace SniBench;

class TestSniBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void trayItemsPolicyChurn();
    void dbusMenuLoadUpdateAndReads();
    void itemModelRoleReads();

private:
    BenchPeerThread m_peerThread;
};

void TestSniBenchmark::initTestCase()
{
    const QByteArray sessionAddr = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    if (sessionAddr.isEmpty()) {
        QSKIP("no session bus available");
    }
    qDBusRegisterMetaType<WireLayoutItem>();
    qDBusRegisterMetaType<WirePropUpdate>();
    qDBusRegisterMetaType<QList<WirePropUpdate>>();
    qDBusRegisterMetaType<WireRemovedKeys>();
    qDBusRegisterMetaType<QList<WireRemovedKeys>>();
    qDBusRegisterMetaType<QList<QStringList>>();

    m_peerThread.sessionAddr = QString::fromUtf8(sessionAddr);
    m_peerThread.start();
    m_peerThread.ready.acquire();
    QVERIFY(!m_peerThread.peerService.isEmpty());
}

void TestSniBenchmark::cleanupTestCase()
{
    if (m_peerThread.isRunning()) {
        m_peerThread.quit();
        QVERIFY(m_peerThread.wait(5000));
    }
}

void TestSniBenchmark::trayItemsPolicyChurn()
{
    BenchTraySource source;
    TrayItems tray;
    QStringList order;
    QVariantMap vis;
    for (int i = 0; i < kTrayItemCount; ++i) {
        const QString key = QStringLiteral("id:app-%1").arg(kTrayItemCount - 1 - i);
        order.append(key);
        if (i % 6 == 0) {
            vis.insert(key, QStringLiteral("pinned"));
        } else if (i % 9 == 0) {
            vis.insert(key, QStringLiteral("hidden"));
        } else if (i % 5 == 0) {
            vis.insert(key, QStringLiteral("overflow"));
        }
    }
    tray.setOrder(order);
    tray.setVisibility(vis);
    tray.setSource(&source);
    QCOMPARE(tray.items().size(), kTrayItemCount);

    const auto runPolicyChurn = [&]() {
        int sum = 0;
        for (int step = 0; step < 30; ++step) {
            source.bumpRow(step % kTrayItemCount, step);
            sum += tray.barItems().size() + tray.overflowItems().size();
        }
        for (int i = 0; i < 10; ++i) {
            tray.setMaximumBarIcons((i % 4) + 1);
            tray.setAttentionPromotion((i % 2) == 0);
            sum += tray.barItems().size();
        }
        for (int i = 0; i < kTrayItemCount; ++i) {
            const auto found = tray.itemByInstanceKey(QStringLiteral(":1.%1|/StatusNotifierItem").arg(100 + i));
            if (!found.isEmpty()) {
                ++sum;
            }
        }
        return sum;
    };

    // Warm once, then capture allocations outside QBENCHMARK.
    QVERIFY(runPolicyChurn() > 0);
    {
        AllocScope scope;
        QVERIFY(runPolicyChurn() > 0);
        logAllocs("trayItemsPolicyChurn", scope.count(), scope.bytes());
    }
    {
        AllocScope scope;
        int foundCount = 0;
        for (int rep = 0; rep < 10; ++rep) {
            for (int i = 0; i < kTrayItemCount; ++i) {
                if (!tray.itemByInstanceKey(QStringLiteral(":1.%1|/StatusNotifierItem").arg(100 + i)).isEmpty()) {
                    ++foundCount;
                }
            }
        }
        QCOMPARE(foundCount, 10 * kTrayItemCount);
        logAllocs("trayItemsLookupSteadyState", scope.count(), scope.bytes());
    }

    int sink = 0;
    QBENCHMARK {
        sink = runPolicyChurn();
    }
    QVERIFY(sink > 0);
}

void TestSniBenchmark::dbusMenuLoadUpdateAndReads()
{
    DBusMenuModel model;
    model.setService(m_peerThread.peerService);
    model.setPath(QStringLiteral("/BenchMenu"));
    QVERIFY(waitUntil([&] {
        return model.valid() && model.rowCount() == kMenuRowCount;
    }));

    static constexpr int kRoles[] = {
        DBusMenuModel::IdRole,          DBusMenuModel::TypeRole,
        DBusMenuModel::LabelRole,       DBusMenuModel::EnabledRole,
        DBusMenuModel::VisibleRole,     DBusMenuModel::ToggleTypeRole,
        DBusMenuModel::ToggleStateRole, DBusMenuModel::ChildrenDisplayRole,
        DBusMenuModel::ShortcutRole,
    };

    const auto runRoleReads = [&]() {
        int sum = 0;
        for (int rep = 0; rep < 10; ++rep) {
            const auto roles = model.roleNames();
            sum += static_cast<int>(roles.size());
            for (int r = 0; r < kMenuRowCount; ++r) {
                const QModelIndex idx = model.index(r, 0);
                for (int role : kRoles) {
                    if (model.data(idx, role).isValid()) {
                        ++sum;
                    }
                }
            }
        }
        return sum;
    };

    const auto runPropStorm = [&](int round) {
        m_peerThread.emitPropUpdateBurst(round);
        const QString expected = QStringLiteral("Updated %1-%2").arg(80).arg(round);
        return waitUntil([&] {
            return model.data(model.index(kMenuRowCount - 1, 0), DBusMenuModel::LabelRole).toString() == expected;
        });
    };

    // Warm once.
    QVERIFY(runRoleReads() > 0);
    QVERIFY(runPropStorm(1));

    {
        AllocScope scope;
        QVERIFY(runRoleReads() > 0);
        logAllocs("dbusMenuSteadyStateRoleReads", scope.count(), scope.bytes());
    }
    {
        AllocScope scope;
        QVERIFY(runPropStorm(2));
        logAllocs("dbusMenuPropUpdateBurst", scope.count(), scope.bytes());
    }

    int sink = 0;
    QBENCHMARK {
        sink = runRoleReads();
    }
    QVERIFY(sink > 0);
}

void TestSniBenchmark::itemModelRoleReads()
{
    StatusNotifierHost host;
    StatusNotifierItemModel model;
    model.setHost(&host);

    m_peerThread.registerSniItems(kSniItemCount);
    QVERIFY(waitUntil([&] {
        return model.rowCount() == kSniItemCount;
    }));

    static constexpr int kRoles[] = {
        StatusNotifierItemModel::IdRole,
        StatusNotifierItemModel::TitleRole,
        StatusNotifierItemModel::CategoryRole,
        StatusNotifierItemModel::StatusRole,
        StatusNotifierItemModel::IconUrlRole,
        StatusNotifierItemModel::OverlayIconUrlRole,
        StatusNotifierItemModel::AttentionIconUrlRole,
        StatusNotifierItemModel::ToolTipTitleRole,
        StatusNotifierItemModel::ToolTipBodyRole,
        StatusNotifierItemModel::MenuPathRole,
        StatusNotifierItemModel::ItemIsMenuRole,
        StatusNotifierItemModel::DBusServiceRole,
        StatusNotifierItemModel::DBusPathRole,
        StatusNotifierItemModel::ItemObjectRole,
    };

    const auto runReads = [&]() {
        int sum = 0;
        for (int rep = 0; rep < 20; ++rep) {
            const auto roles = model.roleNames();
            sum += static_cast<int>(roles.size());
            for (int r = 0; r < kSniItemCount; ++r) {
                const QModelIndex idx = model.index(r, 0);
                for (int role : kRoles) {
                    if (model.data(idx, role).isValid()) {
                        ++sum;
                    }
                }
            }
        }
        return sum;
    };

    QVERIFY(runReads() > 0);
    {
        AllocScope scope;
        QVERIFY(runReads() > 0);
        logAllocs("itemModelSteadyStateRoleReads", scope.count(), scope.bytes());
    }

    int sink = 0;
    QBENCHMARK {
        sink = runReads();
    }
    QVERIFY(sink > 0);
}

QTEST_MAIN(TestSniBenchmark)
#include "test_sni_benchmark.moc"
