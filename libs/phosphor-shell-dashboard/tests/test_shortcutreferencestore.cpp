// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit tests for the QObject-free ShortcutReferenceStore. Covers word-boundary
// alias normalization, scope filtering, family compression, and zero
// steady-state heap allocations during filterIndices().

#include "../src/shortcutreferencestore.h"

#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <utility>
#include <vector>

using PhosphorShellDashboard::ShortcutParsedQuery;
using PhosphorShellDashboard::ShortcutReferenceStore;
using PhosphorShellDashboard::ShortcutScope;

#if defined(__SANITIZE_ADDRESS__)
#define PHOSPHOR_DASHBOARD_STORE_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PHOSPHOR_DASHBOARD_STORE_ASAN 1
#else
#define PHOSPHOR_DASHBOARD_STORE_ASAN 0
#endif
#else
#define PHOSPHOR_DASHBOARD_STORE_ASAN 0
#endif

namespace {

#if !PHOSPHOR_DASHBOARD_STORE_ASAN
thread_local bool t_countAllocs = false;
thread_local std::size_t t_allocCount = 0;
#endif

struct AllocCounter
{
    AllocCounter()
    {
#if !PHOSPHOR_DASHBOARD_STORE_ASAN
        t_allocCount = 0;
        t_countAllocs = true;
#endif
    }
    ~AllocCounter()
    {
#if !PHOSPHOR_DASHBOARD_STORE_ASAN
        t_countAllocs = false;
#endif
    }
    [[nodiscard]] std::size_t count() const noexcept
    {
#if !PHOSPHOR_DASHBOARD_STORE_ASAN
        return t_allocCount;
#else
        return 0;
#endif
    }
};

QVariantMap makeRow(const QString& id, const QString& mode, const QStringList& triggers, const QString& label)
{
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("mode"), mode},
        {QStringLiteral("label"), label},
        {QStringLiteral("triggers"), triggers},
    };
}

} // namespace

#if !PHOSPHOR_DASHBOARD_STORE_ASAN
[[gnu::noinline]] void* operator new(std::size_t size)
{
    if (t_countAllocs)
        ++t_allocCount;
    if (size == 0)
        size = 1;
    void* ptr = std::malloc(size);
    if (!ptr)
        std::abort();
    return ptr;
}

[[gnu::noinline]] void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (t_countAllocs)
        ++t_allocCount;
    const std::size_t align = static_cast<std::size_t>(alignment);
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr)
        std::abort();
    return ptr;
}

[[gnu::noinline]] void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

[[gnu::noinline]] void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

class TestShortcutReferenceStore : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void normalizesWordBoundaryAliasesWithoutTouchingSubstrings_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");

        QTest::newRow("windows key") << QStringLiteral("Windows Key+H") << QStringLiteral("meta+h");
        QTest::newRow("super and win") << QStringLiteral("Super Win Control") << QStringLiteral("meta meta ctrl");
        QTest::newRow("page up and down")
            << QStringLiteral("Page Up / Page Down / PgDn") << QStringLiteral("pgup / pgdown / pgdown");
        QTest::newRow("option return escape")
            << QStringLiteral("Option+Return Escape") << QStringLiteral("alt+enter esc");
        QTest::newRow("del ins plus autotile")
            << QStringLiteral("Del Ins Plus Autotile") << QStringLiteral("delete insert + tiling");
        QTest::newRow("arrows") << QStringLiteral("← → ↑ ↓") << QStringLiteral("left right up down");
        QTest::newRow("substrings preserved") << QStringLiteral("window delivery insert_mode autopilot")
                                              << QStringLiteral("window delivery insert_mode autopilot");
    }

    void normalizesWordBoundaryAliasesWithoutTouchingSubstrings()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(ShortcutReferenceStore::normalizeText(input), expected);
    }

    void parsesValidAndInvalidScopes()
    {
        QCOMPARE(ShortcutReferenceStore::parseScope(QStringLiteral("tiling")), ShortcutScope::Tiling);
        QCOMPARE(ShortcutReferenceStore::parseScope(QStringLiteral("scrolling")), ShortcutScope::Scrolling);
        QCOMPARE(ShortcutReferenceStore::parseScope(QStringLiteral("snapping")), ShortcutScope::Snapping);
        QCOMPARE(ShortcutReferenceStore::parseScope(QStringLiteral("general")), ShortcutScope::General);
        QCOMPARE(ShortcutReferenceStore::parseScope(QStringLiteral("shell")), ShortcutScope::Shell);
        QVERIFY(!ShortcutReferenceStore::parseScope(QStringLiteral("all")).has_value());
        QVERIFY(!ShortcutReferenceStore::parseScope(QStringLiteral("unknown")).has_value());
    }

    void filtersScopesLayoutsAssignedAndCompressesFamilies()
    {
        ShortcutReferenceStore store;
        QVariantList rows;
        for (const auto& dir :
             {QStringLiteral("Left"), QStringLiteral("Right"), QStringLiteral("Up"), QStringLiteral("Down")}) {
            rows.append(makeRow(QStringLiteral("focus_zone_") + dir.toLower(), QStringLiteral("all"),
                                {QStringLiteral("Alt+Shift+") + dir}, QStringLiteral("Focus ") + dir));
        }
        rows.append(makeRow(QStringLiteral("layout_picker"), QStringLiteral("layouts"), {QStringLiteral("Meta+L")},
                            QStringLiteral("Layout picker")));
        rows.append(makeRow(QStringLiteral("scroll_center_column"), QStringLiteral("scrolling"), {},
                            QStringLiteral("Center column")));
        store.setSourceRows(rows);

        ShortcutParsedQuery emptyQuery;
        std::vector<uint32_t> indices;

        // Tiling scope excludes scrolling-only entries. layoutsAvailable=false drops layouts mode.
        store.filterIndices(ShortcutScope::Tiling, emptyQuery, false, true, indices);
        QCOMPARE(indices.size(), std::size_t{5});
        store.filterIndices(ShortcutScope::Tiling, emptyQuery, false, false, indices);
        QCOMPARE(indices.size(), std::size_t{4});

        // Scrolling scope includes scroll_center_column. assignedOnly drops it.
        store.filterIndices(ShortcutScope::Scrolling, emptyQuery, false, true, indices);
        QCOMPARE(indices.size(), std::size_t{6});
        store.filterIndices(ShortcutScope::Scrolling, emptyQuery, true, true, indices);
        QCOMPARE(indices.size(), std::size_t{5});

        // Complete directional family compresses into one summary row with arrow keyParts.
        QVariantList groups;
        const int count = store.buildGroups(ShortcutScope::Tiling, QString(), false, false, groups);
        QCOMPARE(count, 4);
        QCOMPARE(groups.size(), qsizetype{1});
        const QVariantList focusRows = groups[0].toMap().value(QLatin1String("rows")).toList();
        QCOMPARE(focusRows.size(), qsizetype{1});
        const QVariantMap summary = focusRows[0].toMap();
        QVERIFY(summary.value(QLatin1String("family")).toBool());
        QCOMPARE(summary.value(QLatin1String("id")).toString(), QStringLiteral("family:focus_zone"));
        QCOMPARE(summary.value(QLatin1String("keyParts")).toStringList(),
                 (QStringList{QStringLiteral("Alt"), QStringLiteral("Shift"), QStringLiteral("←→↑↓")}));

        // Non-empty tokenless query ("+\t+") expands families just like any non-empty query.
        QVariantList expandedGroups;
        QCOMPARE(store.buildGroups(ShortcutScope::Tiling, QStringLiteral("+\t+"), false, false, expandedGroups), 4);
        QCOMPARE(expandedGroups[0].toMap().value(QLatin1String("rows")).toList().size(), qsizetype{4});

        // Incomplete family drops compressed keyParts.
        rows.removeAt(0);
        store.setSourceRows(rows);
        QVariantList incompleteGroups;
        QCOMPARE(store.buildGroups(ShortcutScope::Tiling, QString(), false, false, incompleteGroups), 3);
        const QVariantMap incompleteSummary =
            incompleteGroups[0].toMap().value(QLatin1String("rows")).toList()[0].toMap();
        QVERIFY(incompleteSummary.value(QLatin1String("keyParts")).toStringList().isEmpty());

        // Move construction preserves indexed entries and buildGroups behavior.
        ShortcutReferenceStore moved(std::move(store));
        QVariantList movedGroups;
        QCOMPARE(moved.buildGroups(ShortcutScope::Tiling, QString(), false, false, movedGroups), 3);
        QCOMPARE(movedGroups, incompleteGroups);
    }

    void shellBindingsTrimDeduplicateAndPreserveExternalContract()
    {
        ShortcutReferenceStore store;
        QVariantList groups;
        QCOMPARE(store.buildGroups(ShortcutScope::Shell, QString(), true, true, groups), 0);

        store.setShellBindings({
            {QStringLiteral("launcher.toggle"),
             QStringList{QStringLiteral(" Meta "), QStringLiteral("Meta"), QStringLiteral("   ")}},
            {QStringLiteral("lock.lock"), QVariantList{QStringLiteral("Meta+L"), QStringLiteral("Ctrl+Alt+L")}},
        });

        QCOMPARE(store.buildGroups(ShortcutScope::Shell, QString(), true, true, groups), 2);
        QCOMPARE(groups.size(), qsizetype{1});
        const QVariantList rows = groups[0].toMap().value(QLatin1String("rows")).toList();
        QCOMPARE(rows.size(), qsizetype{2});
        const QVariantMap launcher = rows[0].toMap();
        QCOMPARE(launcher.value(QLatin1String("id")).toString(), QStringLiteral("launcher.toggle"));
        QVERIFY(launcher.value(QLatin1String("external")).toBool());
        QVERIFY(launcher.value(QLatin1String("assigned")).toBool());
        QCOMPARE(launcher.value(QLatin1String("triggers")).toStringList(), QStringList{QStringLiteral("Meta")});

        const QVariantMap lock = rows[1].toMap();
        QCOMPARE(lock.value(QLatin1String("id")).toString(), QStringLiteral("lock.lock"));
        QVERIFY(lock.value(QLatin1String("external")).toBool());
        QVERIFY(lock.value(QLatin1String("assigned")).toBool());
        QCOMPARE(lock.value(QLatin1String("triggers")).toStringList(),
                 (QStringList{QStringLiteral("Meta+L"), QStringLiteral("Ctrl+Alt+L")}));

        QCOMPARE(store.buildGroups(ShortcutScope::Shell, QStringLiteral("ctrl alt l"), true, true, groups), 1);
        QCOMPARE(groups.size(), qsizetype{1});
        const QVariantList matchedRows = groups[0].toMap().value(QLatin1String("rows")).toList();
        QCOMPARE(matchedRows.size(), qsizetype{1});
        QCOMPARE(matchedRows[0].toMap().value(QLatin1String("id")).toString(), QStringLiteral("lock.lock"));

        // Combining native rows (including a colliding shell ID) with shellBindings keeps shell rows authoritative.
        store.setSourceRows({
            makeRow(QStringLiteral("focus_master"), QStringLiteral("autotile"), {QStringLiteral("Meta+Shift+M")},
                    QStringLiteral("Focus master")),
            makeRow(QStringLiteral("launcher.toggle"), QStringLiteral("all"), {QStringLiteral("Meta+Space")},
                    QStringLiteral("Colliding native launcher")),
        });
        QCOMPARE(store.buildGroups(ShortcutScope::Shell, QString(), true, true, groups), 2);
        const QVariantList shellAfterNative = groups[0].toMap().value(QLatin1String("rows")).toList();
        QCOMPARE(shellAfterNative.size(), qsizetype{2});
        QCOMPARE(shellAfterNative[0].toMap().value(QLatin1String("triggers")).toStringList(),
                 QStringList{QStringLiteral("Meta")});
        QCOMPARE(store.buildGroups(ShortcutScope::Tiling, QString(), false, true, groups, true), 9);

        store.setShellBindings({});
        QCOMPARE(store.buildGroups(ShortcutScope::Shell, QString(), true, true, groups), 0);
    }

    void filterIndicesPerformsZeroSteadyStateHeapAllocations()
    {
        ShortcutReferenceStore store;
        QVariantList rows;
        for (int i = 1; i <= 9; ++i) {
            rows.append(makeRow(QStringLiteral("snap_to_zone_") + QString::number(i), QStringLiteral("all"),
                                {QStringLiteral("Meta+Ctrl+") + QString::number(i)},
                                QStringLiteral("Snap to zone ") + QString::number(i)));
        }
        rows.append(makeRow(QStringLiteral("focus_master"), QStringLiteral("autotile"),
                            {QStringLiteral("Meta+Shift+M")}, QStringLiteral("Focus master")));
        rows.append(makeRow(QStringLiteral("scroll_center_column"), QStringLiteral("scrolling"),
                            {QStringLiteral("Meta+C")}, QStringLiteral("Center column")));

        std::size_t ingestAllocs = 0;
        {
            AllocCounter baseline;
            store.setSourceRows(rows);
            ingestAllocs = baseline.count();
        }
        QVERIFY(store.entryCount() >= std::size_t{19});
#if !PHOSPHOR_DASHBOARD_STORE_ASAN
        QVERIFY(ingestAllocs >= std::size_t{1});
#else
        Q_UNUSED(ingestAllocs)
#endif

        ShortcutParsedQuery keyOnly;
        ShortcutReferenceStore::parseQuery(QStringLiteral("meta ctrl 3"), keyOnly);
        QVERIFY(!keyOnly.empty);

        ShortcutParsedQuery wordsOnly;
        ShortcutReferenceStore::parseQuery(QStringLiteral("focus master"), wordsOnly);
        QVERIFY(!wordsOnly.empty && wordsOnly.keys.empty());

        ShortcutParsedQuery mixed;
        ShortcutReferenceStore::parseQuery(QStringLiteral("meta ctrl zone 3"), mixed);
        QVERIFY(!mixed.empty && !mixed.keys.empty() && !mixed.words.empty());

        std::vector<uint32_t> out;
        out.reserve(store.entryCount());

        // Warm up.
        store.filterIndices(ShortcutScope::Tiling, keyOnly, true, true, out, true);
        QCOMPARE(out.size(), std::size_t{1});
        store.filterIndices(ShortcutScope::Tiling, wordsOnly, true, true, out);
        QCOMPARE(out.size(), std::size_t{1});
        store.filterIndices(ShortcutScope::Scrolling, mixed, true, true, out);
        QCOMPARE(out.size(), std::size_t{1});

        std::size_t steadyAllocs = 0;
        std::size_t totalMatched = 0;
        {
            AllocCounter steady;
            for (int i = 0; i < 300; ++i) {
                store.filterIndices(ShortcutScope::Tiling, keyOnly, true, true, out);
                totalMatched += out.size();
                store.filterIndices(ShortcutScope::Tiling, wordsOnly, true, true, out);
                totalMatched += out.size();
                store.filterIndices(ShortcutScope::Scrolling, mixed, true, true, out);
                totalMatched += out.size();
                store.filterIndices(ShortcutScope::Tiling, keyOnly, false, true, out, true);
                totalMatched += out.size();
            }
            steadyAllocs = steady.count();
        }
        QCOMPARE(totalMatched, std::size_t{1200});
#if !PHOSPHOR_DASHBOARD_STORE_ASAN
        QCOMPARE(steadyAllocs, std::size_t{0});
#else
        Q_UNUSED(steadyAllocs)
#endif
    }
};

QTEST_GUILESS_MAIN(TestShortcutReferenceStore)
#include "test_shortcutreferencestore.moc"
