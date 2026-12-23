// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceSni/SniStore.h>

#include <QtTest/QtTest>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory_resource>
#include <new>
#include <vector>

using namespace PhosphorServiceSni;

namespace {

thread_local bool g_countAllocs = false;
thread_local quint64 g_allocCount = 0;

struct AllocCounterScope
{
    AllocCounterScope()
    {
        g_allocCount = 0;
        g_countAllocs = true;
    }
    ~AllocCounterScope()
    {
        g_countAllocs = false;
    }
    [[nodiscard]] quint64 count() const noexcept
    {
        return g_allocCount;
    }
};

#if defined(__SANITIZE_ADDRESS__)
#define SNISTORE_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SNISTORE_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define TEST_NOINLINE __attribute__((noinline))
#else
#define TEST_NOINLINE
#endif

} // namespace

#if !defined(SNISTORE_UNDER_ASAN)
TEST_NOINLINE void* operator new(std::size_t size)
{
    if (g_countAllocs) {
        ++g_allocCount;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_countAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

TEST_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestSniStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void itemStoreLifecycleAndGenerationalHandles();
    void itemStoreServiceAndZombieQueries();
    void dbusMenuStoreParsingAndInPlacePatches();
    void trayPolicyTableOrderingAndPartition();
    void steadyStateHotPathsAllocateZeroHeapMemory();
};

void TestSniStore::itemStoreLifecycleAndGenerationalHandles()
{
    QString service;
    QString path;
    QVERIFY(SniItemStore::splitCanonical(QStringLiteral(":1.42/StatusNotifierItem"), service, path));
    QCOMPARE(service, QStringLiteral(":1.42"));
    QCOMPARE(path, QStringLiteral("/StatusNotifierItem"));
    QVERIFY(!SniItemStore::splitCanonical(QStringLiteral("/StatusNotifierItem"), service, path));
    QVERIFY(!SniItemStore::splitCanonical(QStringLiteral(":1.42"), service, path));
    QVERIFY(!SniItemStore::splitCanonical(QStringLiteral(":1.42/bad path"), service, path));

    QCOMPARE(SniItemStore::statusFromString(QStringLiteral("Active")), StatusNotifierItem::Status::Active);
    QCOMPARE(SniItemStore::statusFromString(QStringLiteral("NeedsAttention")),
             StatusNotifierItem::Status::NeedsAttention);
    QCOMPARE(SniItemStore::statusFromString(QStringLiteral("Passive")), StatusNotifierItem::Status::Passive);
    QCOMPARE(SniItemStore::statusFromString(QStringLiteral("Unknown")), StatusNotifierItem::Status::Passive);

    SniItemStore store;
    bool created = false;
    const SniItemHandle h1 =
        store.insertItem(QStringLiteral(":1.1/Item"), QStringLiteral(":1.1"), QStringLiteral("/Item"), 1, &created);
    QVERIFY(created);
    QVERIFY(h1.isValid());
    QVERIFY(store.isValid(h1));
    QCOMPARE(store.count(), std::size_t{1});

    // Duplicate insert returns the existing handle.
    const SniItemHandle h1Dup =
        store.insertItem(QStringLiteral(":1.1/Item"), QStringLiteral(":1.1"), QStringLiteral("/Item"), 2, &created);
    QVERIFY(!created);
    QCOMPARE(h1Dup, h1);

    const SniItemChangeMask mask =
        store.setMetadata(h1, QStringLiteral("mail"), QStringLiteral("Mail"), QStringLiteral("Communications"),
                          StatusNotifierItem::Status::Active, QStringLiteral("Inbox"), QStringLiteral("3 unread"),
                          QStringLiteral("/Menu"), false, true, -42);
    QVERIFY(mask.has(SniItemChangeMask::Id));
    QVERIFY(mask.has(SniItemChangeMask::Title));
    QVERIFY(mask.has(SniItemChangeMask::Category));
    QVERIFY(mask.has(SniItemChangeMask::Status));
    QVERIFY(mask.has(SniItemChangeMask::ToolTip));
    QVERIFY(mask.has(SniItemChangeMask::MenuPath));
    QVERIFY(mask.has(SniItemChangeMask::Valid));
    QVERIFY(mask.has(SniItemChangeMask::WindowId));
    QCOMPARE(store.hot(h1)->windowId, int32_t{-42});

    // Repeating identical metadata reports no change.
    const SniItemChangeMask repeat =
        store.setMetadata(h1, QStringLiteral("mail"), QStringLiteral("Mail"), QStringLiteral("Communications"),
                          StatusNotifierItem::Status::Active, QStringLiteral("Inbox"), QStringLiteral("3 unread"),
                          QStringLiteral("/Menu"), false, true, -42);
    QVERIFY(!repeat.any());

    // setMenu updates menuPath / itemIsMenu and deduplicates identical values.
    const SniItemChangeMask menuMask = store.setMenu(h1, QStringLiteral("/Menu2"), true);
    QVERIFY(menuMask.has(SniItemChangeMask::MenuPath));
    QCOMPARE(store.cold(h1)->menuPath, QStringLiteral("/Menu2"));
    QCOMPARE(store.hot(h1)->itemIsMenu, true);
    QVERIFY(!store.setMenu(h1, QStringLiteral("/Menu2"), true).any());

    // windowIdFromVariant handles signed int32 natively and legacy uint32 safely without overflow.
    bool ok = false;
    QCOMPARE(SniItemStore::windowIdFromVariant(QVariant::fromValue<qint32>(-123), &ok), int32_t{-123});
    QVERIFY(ok);
    QCOMPARE(SniItemStore::windowIdFromVariant(QVariant::fromValue<qint32>(0), &ok), int32_t{0});
    QVERIFY(ok);
    QCOMPARE(SniItemStore::windowIdFromVariant(QVariant::fromValue<qint32>(987654), &ok), int32_t{987654});
    QVERIFY(ok);
    QCOMPARE(SniItemStore::windowIdFromVariant(QVariant::fromValue<quint32>(42u), &ok), int32_t{42});
    QVERIFY(ok);
    QCOMPARE(SniItemStore::windowIdFromVariant(QVariant::fromValue<quint32>(0x80000000u), &ok), int32_t{0});
    QVERIFY(!ok);

    QVERIFY(store.removeItem(h1));
    QVERIFY(!store.isValid(h1));
    QCOMPARE(store.hot(h1), nullptr);
    QCOMPARE(store.cold(h1), nullptr);

    // Slot reuse bumps generation so old handles stay invalid.
    const SniItemHandle h2 =
        store.insertItem(QStringLiteral(":1.2/Item"), QStringLiteral(":1.2"), QStringLiteral("/Item"), 3, &created);
    QVERIFY(created);
    QCOMPARE(h2.index, h1.index);
    QVERIFY(h2.generation != h1.generation);
    QVERIFY(!store.isValid(h1));
    QVERIFY(store.isValid(h2));

    SniItemStore moved(std::move(store));
    QCOMPARE(moved.count(), std::size_t{1});
    QVERIFY(moved.isValid(h2));
}

void TestSniStore::itemStoreServiceAndZombieQueries()
{
    SniItemStore store;
    const SniItemHandle a =
        store.insertItem(QStringLiteral(":1.10/A"), QStringLiteral(":1.10"), QStringLiteral("/A"), 1);
    const SniItemHandle b =
        store.insertItem(QStringLiteral(":1.10/B"), QStringLiteral(":1.10"), QStringLiteral("/B"), 2);
    const SniItemHandle c =
        store.insertItem(QStringLiteral(":1.20/C"), QStringLiteral(":1.20"), QStringLiteral("/C"), 5);

    std::array<std::byte, 256> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<SniItemHandle> found(&arena);

    store.collectHandlesByService(QStringLiteral(":1.10"), found);
    QCOMPARE(found.size(), std::size_t{2});
    QCOMPARE(found[0], a);
    QCOMPARE(found[1], b);

    QSet<QString> incoming{QStringLiteral(":1.10/A")};
    store.collectZombies(3, incoming, found);
    // Only `b` has seq <= 3 and is absent from incoming. `c` arrived after cutoff (seq=5).
    QCOMPARE(found.size(), std::size_t{1});
    QCOMPARE(found[0], b);
    QVERIFY(store.isValid(c));
}

void TestSniStore::dbusMenuStoreParsingAndInPlacePatches()
{
    QCOMPARE(DBusMenuStore::stripMnemonic(QStringLiteral("_File")), QStringLiteral("File"));
    QCOMPARE(DBusMenuStore::stripMnemonic(QStringLiteral("Save && Exit")), QStringLiteral("Save & Exit"));
    QCOMPARE(DBusMenuStore::stripMnemonic(QStringLiteral("Trailing&")), QStringLiteral("Trailing&"));
    QCOMPARE(DBusMenuStore::stripMnemonic(QStringLiteral("Plain Label")), QStringLiteral("Plain Label"));

    const QList<QStringList> chords{{QStringLiteral("Control"), QStringLiteral("Shift"), QStringLiteral("Q")}};
    QCOMPARE(DBusMenuStore::formatShortcutVariant(QVariant::fromValue(chords)), QStringLiteral("Ctrl+Shift+Q"));

    DBusMenuStore store;
    std::vector<DBusMenuRawRow> rows;
    rows.push_back({10,
                    {{QStringLiteral("type"), QStringLiteral("standard")},
                     {QStringLiteral("label"), QStringLiteral("_Open")},
                     {QStringLiteral("enabled"), true},
                     {QStringLiteral("toggle-type"), QStringLiteral("checkmark")},
                     {QStringLiteral("toggle-state"), 1},
                     {QStringLiteral("icon-name"), QStringLiteral("document-open")}}});
    rows.push_back({20, {{QStringLiteral("type"), QStringLiteral("separator")}}});
    rows.push_back({30,
                    {{QStringLiteral("label"), QStringLiteral("More")},
                     {QStringLiteral("children-display"), QStringLiteral("submenu")}}});

    QVERIFY(store.replaceLevel(rows));
    QCOMPARE(store.rowCount(), std::size_t{3});
    const DBusMenuRowHandle h10 = store.findByMenuId(10);
    QVERIFY(store.isValid(h10));
    QCOMPARE(store.coldAt(0)->label, QStringLiteral("Open"));
    QCOMPARE(store.hotAt(0)->toggleType, MenuToggleType::Checkmark);
    QCOMPARE(store.hotAt(0)->toggleState, int8_t{1});
    QCOMPARE(store.hotAt(1)->type, MenuRowType::Separator);
    QVERIFY(store.hotAt(2)->hasChildren);

    // Seed an icon cache on row 0 and verify same-shape replace preserves it when icon props are unchanged.
    QImage dummy(4, 4, QImage::Format_ARGB32);
    dummy.fill(Qt::red);
    store.setIconCacheAt(0, dummy, QStringLiteral("data:image/png;base64,AAA"), true);
    QVERIFY(store.coldAt(0)->iconCacheValid);

    rows[0].properties.insert(QStringLiteral("label"), QStringLiteral("_Open Recent"));
    QVERIFY(!store.replaceLevel(rows));
    QCOMPARE(store.coldAt(0)->label, QStringLiteral("Open Recent"));
    QVERIFY(store.coldAt(0)->iconCacheValid);
    QCOMPARE(store.coldAt(0)->cachedIconUrl, QStringLiteral("data:image/png;base64,AAA"));
    QVERIFY(store.coldAt(0)->cachedIconIsMask);

    // Property patch updates only touched fields and invalidates icon cache when icon-name changes.
    const DBusMenuRowPatchResult patch = store.applyPropertyUpdate(
        10, {{QStringLiteral("toggle-state"), 0}, {QStringLiteral("icon-name"), QStringLiteral("folder")}});
    QCOMPARE(patch.rowIndex, 0);
    QVERIFY(patch.mask.has(DBusMenuRowChangeMask::ToggleState));
    QVERIFY(patch.mask.has(DBusMenuRowChangeMask::Icon));
    QVERIFY(!patch.mask.has(DBusMenuRowChangeMask::Label));
    QCOMPARE(store.hotAt(0)->toggleState, int8_t{0});
    QVERIFY(!store.coldAt(0)->iconCacheValid);

    // Out-of-range toggle-state values normalize to -1 (indeterminate), not 1 (checked).
    const DBusMenuRowPatchResult indet = store.applyPropertyUpdate(10, {{QStringLiteral("toggle-state"), 2}});
    QCOMPARE(indet.rowIndex, 0);
    QVERIFY(indet.mask.has(DBusMenuRowChangeMask::ToggleState));
    QCOMPARE(store.hotAt(0)->toggleState, int8_t{-1});

    // Property removal restores defaults.
    const DBusMenuRowPatchResult rem =
        store.applyPropertyRemovals(10, {QStringLiteral("toggle-type"), QStringLiteral("toggle-state")});
    QCOMPARE(rem.rowIndex, 0);
    QVERIFY(rem.mask.has(DBusMenuRowChangeMask::ToggleType));
    QCOMPARE(store.hotAt(0)->toggleType, MenuToggleType::None);
    QCOMPARE(store.hotAt(0)->toggleState, int8_t{-1});

    // Shape change invalidates prior handles.
    rows.pop_back();
    QVERIFY(store.replaceLevel(rows));
    QVERIFY(!store.isValid(h10));
    QCOMPARE(store.rowCount(), std::size_t{2});
}

void TestSniStore::trayPolicyTableOrderingAndPartition()
{
    TrayPolicyTable table;
    QVERIFY(table.setOrder({QStringLiteral("id:b"), QStringLiteral("id:a"), QStringLiteral("id:b"), QString()}));
    QCOMPARE(table.order(), QStringList({QStringLiteral("id:b"), QStringLiteral("id:a")}));
    QVERIFY(table.setVisibility({{QStringLiteral("id:a"), QStringLiteral("pinned")},
                                 {QStringLiteral("id:b"), QStringLiteral("hidden")},
                                 {QStringLiteral("id:c"), QStringLiteral("overflow")},
                                 {QStringLiteral("id:bad"), QStringLiteral("bogus")}}));

    const auto add = [&](uint32_t src, const QString& id, bool attn) {
        const QString pref = TrayPolicyTable::makePreferenceKey(id, id, QStringLiteral("/Item"));
        const QString inst =
            TrayPolicyTable::makeInstanceKey(QStringLiteral(":1.%1").arg(src), QStringLiteral("/Item"));
        TrayEntryHot hot;
        hot.orderRank = table.rankForPreference(pref);
        hot.sourceOrder = src;
        hot.visibility = table.policyForPreference(pref);
        hot.attention = attn;
        TrayEntryCold cold;
        cold.preferenceKey = pref;
        cold.instanceKey = inst;
        table.appendEntry(hot, std::move(cold));
    };

    add(0, QStringLiteral("a"), false); // pinned, rank 1
    add(1, QStringLiteral("b"), true); // hidden, rank 0
    add(2, QStringLiteral("c"), true); // overflow, unranked
    add(3, QStringLiteral("d"), true); // auto + attention, unranked

    std::array<std::byte, 512> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<uint32_t> sorted(&arena);
    std::pmr::vector<uint32_t> bar(&arena);
    std::pmr::vector<uint32_t> overflow(&arena);

    table.computeLayout(2, true, sorted, bar, overflow);
    QCOMPARE(sorted.size(), std::size_t{4});
    QCOMPARE(sorted[0], uint32_t{1}); // b (rank 0)
    QCOMPARE(sorted[1], uint32_t{0}); // a (rank 1)
    QCOMPARE(sorted[2], uint32_t{2}); // c (sourceOrder 2)
    QCOMPARE(sorted[3], uint32_t{3}); // d (sourceOrder 3)

    // Attention promotes `d` before pinned `a`. `b` is hidden. `c` stays in overflow.
    QCOMPARE(bar.size(), std::size_t{2});
    QCOMPARE(bar[0], uint32_t{3});
    QCOMPARE(bar[1], uint32_t{0});
    QCOMPARE(overflow.size(), std::size_t{1});
    QCOMPARE(overflow[0], uint32_t{2});

    const auto found = table.findByInstanceKey(QStringLiteral(":1.2|/Item"));
    QVERIFY(found.has_value());
    QCOMPARE(*found, std::size_t{2});
}

void TestSniStore::steadyStateHotPathsAllocateZeroHeapMemory()
{
    SniItemStore itemStore;
    itemStore.reserve(8);
    const SniItemHandle itemH =
        itemStore.insertItem(QStringLiteral(":1.1/Item"), QStringLiteral(":1.1"), QStringLiteral("/Item"), 1);

    DBusMenuStore menuStore;
    std::vector<DBusMenuRawRow> menuRows;
    for (int i = 1; i <= 16; ++i) {
        menuRows.push_back({i,
                            {{QStringLiteral("type"), QStringLiteral("standard")},
                             {QStringLiteral("label"), QStringLiteral("Action %1").arg(i)},
                             {QStringLiteral("enabled"), true},
                             {QStringLiteral("toggle-type"), QStringLiteral("checkmark")},
                             {QStringLiteral("toggle-state"), 0}}});
    }
    QVERIFY(menuStore.replaceLevel(menuRows));

    TrayPolicyTable policy;
    policy.reserveEntries(16);
    for (uint32_t i = 0; i < 16; ++i) {
        TrayEntryHot hot;
        hot.orderRank = 16 - i;
        hot.sourceOrder = i;
        hot.visibility = (i % 4 == 0) ? TrayVisibilityPolicy::Pinned : TrayVisibilityPolicy::Auto;
        hot.attention = (i == 5);
        TrayEntryCold cold;
        cold.preferenceKey = QStringLiteral("id:app%1").arg(i);
        cold.instanceKey = QStringLiteral(":1.%1|/Item").arg(i);
        policy.appendEntry(hot, std::move(cold));
    }

    const QVariantMap togglePatch{{QStringLiteral("toggle-state"), 1}, {QStringLiteral("enabled"), false}};
    const QString lookupKey = QStringLiteral(":1.7|/Item");

#if !defined(SNISTORE_UNDER_ASAN)
    // Positive cross-DSO baseline proving our operator new hook intercepts allocations
    // inside libPhosphorServiceSni.so and is not elided under Clang -O2.
    {
        SniItemStore probeStore;
        AllocCounterScope probeScope;
        for (int i = 0; i < 32; ++i) {
            (void)probeStore.insertItem(QStringLiteral(":1.%1/Probe").arg(i), QStringLiteral(":1.%1").arg(i),
                                        QStringLiteral("/Probe"), static_cast<uint64_t>(i));
        }
        QVERIFY(probeScope.count() > 0);
    }
#endif

    std::array<std::byte, 1024> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<uint32_t> sorted(&arena);
    std::pmr::vector<uint32_t> bar(&arena);
    std::pmr::vector<uint32_t> overflow(&arena);

    // Warm once.
    policy.computeLayout(2, true, sorted, bar, overflow);

    {
        AllocCounterScope scope;
        for (int i = 0; i < 50; ++i) {
            const auto st =
                (i % 2 == 0) ? StatusNotifierItem::Status::NeedsAttention : StatusNotifierItem::Status::Active;
            QVERIFY(itemStore.setStatus(itemH, st).has(SniItemChangeMask::Status));
            QVERIFY(itemStore.hot(itemH) != nullptr);
            QVERIFY(itemStore.cold(itemH) != nullptr);

            const auto patch = menuStore.applyPropertyUpdate(4, togglePatch);
            QCOMPARE(patch.rowIndex, 3);
            QVERIFY(!DBusMenuStore::rowTypeLabel(menuStore.hotAt(3)->type).isEmpty());
            QVERIFY(!DBusMenuStore::toggleTypeLabel(menuStore.hotAt(3)->toggleType).isEmpty());

            policy.computeLayout(2, true, sorted, bar, overflow);
            QVERIFY(policy.findByInstanceKey(lookupKey).has_value());
        }
#if !defined(SNISTORE_UNDER_ASAN)
        QCOMPARE(scope.count(), quint64{0});
#endif
    }
}

QTEST_GUILESS_MAIN(TestSniStore)
#include "test_snistore.moc"
