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
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("tiling")), QStringLiteral("tiling"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("autotile")), QStringLiteral("tiling"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("scrolling")), QStringLiteral("scrolling"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("snapping")), QStringLiteral("snapping"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("monocle")), QStringLiteral("monocle"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("general")), QStringLiteral("general"));
        QCOMPARE(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("shell")), QStringLiteral("shell"));
        QVERIFY(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("all")).isEmpty());
        QVERIFY(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("layouts")).isEmpty());
        QVERIFY(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("managed")).isEmpty());
        QVERIFY(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("-invalid")).isEmpty());
        QVERIFY(ShortcutReferenceStore::canonicalScopeId(QStringLiteral("bad_id")).isEmpty());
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
        store.filterIndices(QStringLiteral("tiling"), emptyQuery, false, true, indices);
        QCOMPARE(indices.size(), std::size_t{5});
        store.filterIndices(QStringLiteral("autotile"), emptyQuery, false, false, indices);
        QCOMPARE(indices.size(), std::size_t{4});

        // Scrolling scope includes scroll_center_column. assignedOnly drops it.
        store.filterIndices(QStringLiteral("scrolling"), emptyQuery, false, true, indices);
        QCOMPARE(indices.size(), std::size_t{6});
        store.filterIndices(QStringLiteral("scrolling"), emptyQuery, true, true, indices);
        QCOMPARE(indices.size(), std::size_t{5});

        // Complete directional family compresses into one summary row with arrow keyParts.
        QVariantList groups;
        const int count = store.buildGroups(QStringLiteral("tiling"), QString(), false, false, groups);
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
        QCOMPARE(store.buildGroups(QStringLiteral("tiling"), QStringLiteral("+\t+"), false, false, expandedGroups), 4);
        QCOMPARE(expandedGroups[0].toMap().value(QLatin1String("rows")).toList().size(), qsizetype{4});

        // Incomplete family drops compressed keyParts.
        rows.removeAt(0);
        store.setSourceRows(rows);
        QVariantList incompleteGroups;
        QCOMPARE(store.buildGroups(QStringLiteral("tiling"), QString(), false, false, incompleteGroups), 3);
        const QVariantMap incompleteSummary =
            incompleteGroups[0].toMap().value(QLatin1String("rows")).toList()[0].toMap();
        QVERIFY(incompleteSummary.value(QLatin1String("keyParts")).toStringList().isEmpty());

        // Move construction preserves indexed entries and buildGroups behavior.
        ShortcutReferenceStore moved(std::move(store));
        QVariantList movedGroups;
        QCOMPARE(moved.buildGroups(QStringLiteral("tiling"), QString(), false, false, movedGroups), 3);
        QCOMPARE(movedGroups, incompleteGroups);
    }

    void dynamicAvailableModesAddRemoveAndSupportModeless()
    {
        ShortcutReferenceStore store;
        store.setSourceRows({
            makeRow(QStringLiteral("focus_zone_left"), QStringLiteral("all"), {QStringLiteral("Meta+H")},
                    QStringLiteral("Focus left")),
            makeRow(QStringLiteral("layout_picker"), QStringLiteral("layouts"), {QStringLiteral("Meta+L")},
                    QStringLiteral("Layout picker")),
            makeRow(QStringLiteral("scroll_center_column"), QStringLiteral("scrolling"), {QStringLiteral("Meta+C")},
                    QStringLiteral("Center column")),
            makeRow(QStringLiteral("monocle_cycle"), QStringLiteral("monocle"), {QStringLiteral("Meta+Space")},
                    QStringLiteral("Cycle monocle")),
            makeRow(QStringLiteral("open_settings"), QStringLiteral("all"), {QStringLiteral("Meta+,")},
                    QStringLiteral("Open settings")),
        });

        // 4th mode ("monocle") adds a section and matches monocle + all + layouts rows.
        store.setAvailableModes({QVariantMap{{QStringLiteral("id"), QStringLiteral("snapping")},
                                             {QStringLiteral("name"), QStringLiteral("Snapping")},
                                             {QStringLiteral("icon"), QStringLiteral("view-grid-symbolic")},
                                             {QStringLiteral("shortcutScope"), QStringLiteral("snapping")}},
                                 QVariantMap{{QStringLiteral("id"), QStringLiteral("monocle")},
                                             {QStringLiteral("name"), QStringLiteral("Monocle")},
                                             {QStringLiteral("icon"), QStringLiteral("view-fullscreen")},
                                             {QStringLiteral("shortcutScope"), QStringLiteral("monocle")}}},
                                true);

        QStringList sectionIds;
        for (const QVariant& entry : store.sections()) {
            sectionIds.append(entry.toMap().value(QLatin1String("id")).toString());
        }
        QCOMPARE(sectionIds,
                 (QStringList{QStringLiteral("snapping"), QStringLiteral("monocle"), QStringLiteral("general"),
                              QStringLiteral("shell")}));
        QCOMPARE(store.sections().at(1).toMap().value(QLatin1String("icon")).toString(), QStringLiteral("fullscreen"));

        QVariantList groups;
        // monocle includes monocle_cycle + focus_zone_left + layout_picker (3).
        QCOMPARE(store.buildGroups(QStringLiteral("monocle"), QString(), false, true, groups), 3);
        // Removed scrolling mode has no scope and does not leak into general or everywhere search.
        QVERIFY(!store.hasScope(QStringLiteral("scrolling")));
        QCOMPARE(store.buildGroups(QStringLiteral("general"), QString(), false, true, groups), 1);
        QCOMPARE(
            store.buildGroups(QStringLiteral("general"), QStringLiteral("Center column"), false, true, groups, true),
            0);

        // 0 loaded modes (modeless): only General and Shell sections stay.
        store.setAvailableModes({}, true);
        sectionIds.clear();
        for (const QVariant& entry : store.sections()) {
            sectionIds.append(entry.toMap().value(QLatin1String("id")).toString());
        }
        QCOMPARE(sectionIds, (QStringList{QStringLiteral("general"), QStringLiteral("shell")}));
        QCOMPARE(store.buildGroups(QStringLiteral("general"), QString(), false, true, groups), 1);
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), false, true, groups), 8);
    }

    void moreThanSixtyFourDynamicModesReserveGeneralAndShellScopes()
    {
        ShortcutReferenceStore store;
        store.setSourceRows({
            makeRow(QStringLiteral("open_settings"), QStringLiteral("all"), {QStringLiteral("Meta+,")},
                    QStringLiteral("Open general preferences")),
            makeRow(QStringLiteral("mode_0_action"), QStringLiteral("mode-0"), {QStringLiteral("Meta+0")},
                    QStringLiteral("Mode zero action")),
        });
        store.setShellBindings({
            {QStringLiteral("launcher.toggle"), QStringList{QStringLiteral("Meta")}},
        });

        QVariantList modes;
        for (int i = 0; i < 70; ++i) {
            const QString id = QStringLiteral("mode-%1").arg(i);
            const QString name = QStringLiteral("Mode %1").arg(i);
            modes.append(QVariantMap{{QStringLiteral("id"), id},
                                     {QStringLiteral("name"), name},
                                     {QStringLiteral("shortcutScope"), id}});
        }
        store.setAvailableModes(modes, true);

        QCOMPARE(store.sections().size(), qsizetype{ShortcutReferenceStore::kMaxScopes});
        QCOMPARE(
            store.sections().at(ShortcutReferenceStore::kMaxScopes - 2).toMap().value(QLatin1String("id")).toString(),
            QStringLiteral("general"));
        QCOMPARE(
            store.sections().at(ShortcutReferenceStore::kMaxScopes - 1).toMap().value(QLatin1String("id")).toString(),
            QStringLiteral("shell"));
        const auto generalIdx = store.resolveScope(QStringLiteral("general"));
        const auto shellIdx = store.resolveScope(QStringLiteral("shell"));
        QVERIFY(generalIdx != ShortcutReferenceStore::kInvalidScope && generalIdx < ShortcutReferenceStore::kMaxScopes);
        QVERIFY(shellIdx != ShortcutReferenceStore::kInvalidScope && shellIdx < ShortcutReferenceStore::kMaxScopes);
        QVERIFY(store.hasScope(QStringLiteral("mode-61")));
        QVERIFY(!store.hasScope(QStringLiteral("mode-62")));

        QVariantList groups;
        QCOMPARE(store.buildGroups(QStringLiteral("general"), QString(), false, true, groups), 1);
        QCOMPARE(
            store.buildGroups(QStringLiteral("general"), QStringLiteral("general preferences"), false, true, groups),
            1);
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), true, true, groups), 1);
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QStringLiteral("launcher"), true, true, groups), 1);
        QCOMPARE(store.buildGroups(QStringLiteral("mode-0"), QStringLiteral("general preferences"), false, true, groups,
                                   true),
                 1);
        QCOMPARE(store.buildGroups(QStringLiteral("mode-0"), QStringLiteral("launcher"), true, true, groups, true), 1);
    }

    void sharedShortcutScopeAliasesAndPrimaryPrecedence()
    {
        ShortcutReferenceStore store;
        store.setSourceRows({
            makeRow(QStringLiteral("paper_action"), QStringLiteral("paper-stack"), {QStringLiteral("Meta+P")},
                    QStringLiteral("Paper stack action")),
            makeRow(QStringLiteral("managed_action"), QStringLiteral("managed"), {QStringLiteral("Meta+M")},
                    QStringLiteral("Managed window action")),
            makeRow(QStringLiteral("alpha_action"), QStringLiteral("alpha"), {QStringLiteral("Meta+A")},
                    QStringLiteral("Alpha action")),
            makeRow(QStringLiteral("beta_action"), QStringLiteral("beta"), {QStringLiteral("Meta+B")},
                    QStringLiteral("Beta action")),
        });
        store.setAvailableModes(
            {
                QVariantMap{{QStringLiteral("id"), QStringLiteral("scrolling")},
                            {QStringLiteral("name"), QStringLiteral("Scrolling")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("scrolling")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("paper-stack")},
                            {QStringLiteral("name"), QStringLiteral("Paper Stack")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("scrolling")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("alpha")},
                            {QStringLiteral("name"), QStringLiteral("Beta")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("beta")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("alpha")},
                            {QStringLiteral("name"), QStringLiteral("Alpha")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("alpha")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("grid")},
                            {QStringLiteral("name"), QStringLiteral("Grid")},
                            {QStringLiteral("dragModel"), QStringLiteral("zoneOverlay")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("grid")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("managed-grid")},
                            {QStringLiteral("name"), QStringLiteral("Managed Grid")},
                            {QStringLiteral("shortcutScope"), QStringLiteral("grid")}},
            },
            true);

        const auto scrollingIdx = store.resolveScope(QStringLiteral("scrolling"));
        const auto paperIdx = store.resolveScope(QStringLiteral("paper-stack"));
        QVERIFY(scrollingIdx != ShortcutReferenceStore::kInvalidScope);
        QCOMPARE(paperIdx, scrollingIdx);
        QCOMPARE(store.scopeIdAt(paperIdx), QStringLiteral("scrolling"));

        QVariantList groups;
        // Row with mode "paper-stack" computes a valid mask matching "scrolling" and "paper-stack".
        QCOMPARE(store.buildGroups(QStringLiteral("scrolling"), QStringLiteral("paper stack"), false, true, groups), 1);
        QCOMPARE(store.buildGroups(QStringLiteral("paper-stack"), QStringLiteral("paper stack"), false, true, groups),
                 1);

        // Primary "alpha" scope is never shadowed by the earlier alias from "beta".
        const auto alphaIdx = store.resolveScope(QStringLiteral("alpha"));
        const auto betaIdx = store.resolveScope(QStringLiteral("beta"));
        QVERIFY(alphaIdx != ShortcutReferenceStore::kInvalidScope);
        QVERIFY(betaIdx != ShortcutReferenceStore::kInvalidScope);
        QVERIFY(alphaIdx != betaIdx);
        QCOMPARE(store.scopeIdAt(alphaIdx), QStringLiteral("alpha"));
        QCOMPARE(store.scopeIdAt(betaIdx), QStringLiteral("beta"));
        QCOMPARE(store.buildGroups(QStringLiteral("alpha"), QStringLiteral("alpha action"), false, true, groups), 1);
        QCOMPARE(store.buildGroups(QStringLiteral("beta"), QStringLiteral("alpha action"), false, true, groups), 0);

        // A managed mode sharing "grid" ORs the managed bit into the existing "grid" scope.
        QCOMPARE(store.buildGroups(QStringLiteral("grid"), QStringLiteral("managed window"), false, true, groups), 1);
    }

    void shellBindingsTrimDeduplicateAndPreserveExternalContract()
    {
        ShortcutReferenceStore store;
        QVariantList groups;
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), true, true, groups), 0);

        store.setShellBindings({
            {QStringLiteral("launcher.toggle"),
             QStringList{QStringLiteral(" Meta "), QStringLiteral("Meta"), QStringLiteral("   ")}},
            {QStringLiteral("lock.lock"), QVariantList{QStringLiteral("Meta+L"), QStringLiteral("Ctrl+Alt+L")}},
        });

        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), true, true, groups), 2);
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

        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QStringLiteral("ctrl alt l"), true, true, groups), 1);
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
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), true, true, groups), 2);
        const QVariantList shellAfterNative = groups[0].toMap().value(QLatin1String("rows")).toList();
        QCOMPARE(shellAfterNative.size(), qsizetype{2});
        QCOMPARE(shellAfterNative[0].toMap().value(QLatin1String("triggers")).toStringList(),
                 QStringList{QStringLiteral("Meta")});
        QCOMPARE(store.buildGroups(QStringLiteral("tiling"), QString(), false, true, groups, true), 9);

        store.setShellBindings({});
        QCOMPARE(store.buildGroups(QStringLiteral("shell"), QString(), true, true, groups), 0);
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

        const QString tilingScope = QStringLiteral("tiling");
        const QString scrollingScope = QStringLiteral("scrolling");
        const auto tilingIdx = store.resolveScope(tilingScope);
        const auto scrollingIdx = store.resolveScope(scrollingScope);

        std::vector<uint32_t> out;
        out.reserve(store.entryCount());

        // Warm up.
        store.filterIndices(tilingIdx, keyOnly, true, true, out, true);
        QCOMPARE(out.size(), std::size_t{1});
        store.filterIndices(tilingScope, wordsOnly, true, true, out);
        QCOMPARE(out.size(), std::size_t{1});
        store.filterIndices(scrollingScope, mixed, true, true, out);
        QCOMPARE(out.size(), std::size_t{1});

        std::size_t steadyAllocs = 0;
        std::size_t totalMatched = 0;
        {
            AllocCounter steady;
            for (int i = 0; i < 300; ++i) {
                store.filterIndices(tilingIdx, keyOnly, true, true, out);
                totalMatched += out.size();
                store.filterIndices(tilingScope, wordsOnly, true, true, out);
                totalMatched += out.size();
                store.filterIndices(scrollingIdx, mixed, true, true, out);
                totalMatched += out.size();
                store.filterIndices(tilingScope, keyOnly, false, true, out, true);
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
