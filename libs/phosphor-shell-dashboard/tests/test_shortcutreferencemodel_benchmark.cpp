// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Benchmark for phosphor-shell-dashboard shortcut reference filtering and
// catalog JSON parsing. Measures CPU time on representative cheatsheet
// workloads (query typing, scope switching, and JSON parsing).

#include "../src/shortcutcatalog.h"
#include "../src/shortcutreferencemodel.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <chrono>

using PhosphorShellDashboard::ShortcutCatalog;
using PhosphorShellDashboard::ShortcutReferenceModel;

namespace {

QVariantMap makeAction(const QString& id, const QString& mode, const QStringList& triggers, const QString& label,
                       const QString& description = {})
{
    QVariantMap row;
    row.insert(QStringLiteral("id"), id);
    row.insert(QStringLiteral("mode"), mode);
    row.insert(QStringLiteral("label"), label);
    row.insert(QStringLiteral("triggers"), triggers);
    if (!description.isEmpty()) {
        row.insert(QStringLiteral("description"), description);
    }
    return row;
}

QVariantList buildRealisticCatalog()
{
    QVariantList rows;
    rows.reserve(96);

    const std::array<QString, 4> dirs{QStringLiteral("Left"), QStringLiteral("Right"), QStringLiteral("Up"),
                                      QStringLiteral("Down")};
    for (const auto& dir : dirs) {
        const QString lower = dir.toLower();
        rows.append(makeAction(QStringLiteral("focus_zone_") + lower, QStringLiteral("all"),
                               {QStringLiteral("Meta+Shift+") + dir, QStringLiteral("Alt+") + dir},
                               QStringLiteral("Focus ") + lower));
        rows.append(makeAction(QStringLiteral("move_window_") + lower, QStringLiteral("all"),
                               {QStringLiteral("Meta+Ctrl+") + dir}, QStringLiteral("Move window ") + lower));
        rows.append(makeAction(QStringLiteral("swap_window_") + lower, QStringLiteral("all"),
                               {QStringLiteral("Meta+Alt+") + dir}, QStringLiteral("Swap window ") + lower));
        rows.append(makeAction(QStringLiteral("span_window_") + lower, QStringLiteral("snapping"),
                               {QStringLiteral("Ctrl+Alt+") + dir}, QStringLiteral("Span window ") + lower));
        rows.append(makeAction(QStringLiteral("swap_virtual_screen_") + lower, QStringLiteral("all"),
                               {QStringLiteral("Meta+Ctrl+Shift+") + dir},
                               QStringLiteral("Swap virtual screen ") + lower));
    }

    for (int i = 1; i <= 9; ++i) {
        const QString num = QString::number(i);
        rows.append(makeAction(QStringLiteral("snap_to_zone_") + num, QStringLiteral("all"),
                               {QStringLiteral("Meta+Ctrl+") + num}, QStringLiteral("Snap to zone ") + num));
        rows.append(makeAction(QStringLiteral("quick_layout_") + num, QStringLiteral("layouts"),
                               {QStringLiteral("Meta+Alt+") + num}, QStringLiteral("Quick layout ") + num));
        rows.append(makeAction(QStringLiteral("scroll_focus_tab_") + num, QStringLiteral("scrolling"),
                               {QStringLiteral("Alt+") + num}, QStringLiteral("Focus tab ") + num));
    }

    struct ExtraAction
    {
        const char* id;
        const char* mode;
        const char* trigger;
        const char* label;
    };
    constexpr std::array<ExtraAction, 26> extras{{
        {"focus_master", "autotile", "Meta+M", "Focus master window"},
        {"swap_master", "autotile", "Meta+Return", "Swap with master"},
        {"increase_master_ratio", "autotile", "Meta++", "Grow master area"},
        {"decrease_master_ratio", "autotile", "Meta+-", "Shrink master area"},
        {"increase_master_count", "autotile", "Meta+I", "Add master slot"},
        {"decrease_master_count", "autotile", "Meta+D", "Remove master slot"},
        {"toggle_window_float", "all", "Meta+F", "Toggle floating window"},
        {"restore_window_size", "all", "Meta+Escape", "Restore window size"},
        {"retile", "managed", "Meta+Ctrl+T", "Retile windows"},
        {"push_to_empty_zone", "snapping", "Meta+P", "Push to empty zone"},
        {"cycle_window_forward", "all", "Alt+Tab", "Cycle focus forward"},
        {"cycle_window_backward", "all", "Alt+Shift+Tab", "Cycle focus backward"},
        {"toggle_autotile", "layouts", "Meta+T", "Toggle autotile"},
        {"layout_picker", "layouts", "Meta+L", "Open layout picker"},
        {"previous_layout", "layouts", "Meta+[", "Previous layout"},
        {"next_layout", "layouts", "Meta+]", "Next layout"},
        {"open_editor", "all", "Meta+E", "Open layout editor"},
        {"open_settings", "all", "", "Open settings"},
        {"scroll_center_column", "scrolling", "Meta+C", "Center column"},
        {"scroll_view_page_back", "scrolling", "Meta+PgUp", "Scroll view page back"},
        {"scroll_view_page_forward", "scrolling", "Meta+PgDown", "Scroll view page forward"},
        {"scroll_toggle_column_tabbed", "scrolling", "Meta+W", "Toggle tabbed column"},
        {"scroll_increase_column_width", "scrolling", "Meta+Right", "Increase column width"},
        {"scroll_decrease_column_width", "scrolling", "Meta+Left", "Decrease column width"},
        {"scroll_maximize_column", "scrolling", "Meta+Shift+F", "Maximize column"},
        {"scroll_expand_window", "scrolling", "Meta+Shift+E", "Expand window"},
    }};

    for (const auto& extra : extras) {
        QStringList triggers;
        if (extra.trigger[0] != '\0') {
            triggers.append(QString::fromLatin1(extra.trigger));
        }
        rows.append(makeAction(QString::fromLatin1(extra.id), QString::fromLatin1(extra.mode), triggers,
                               QString::fromLatin1(extra.label)));
    }
    return rows;
}

/// The rows as the placement host sends them.
QJsonArray toAnswer(const QVariantList& rows)
{
    QJsonArray array;
    for (const auto& entry : rows) {
        QVariantMap row = entry.toMap();
        row.insert(QStringLiteral("sequences"), row.take(QStringLiteral("triggers")));
        array.append(QJsonObject::fromVariantMap(row));
    }
    return array;
}

} // namespace

class TestShortcutReferenceBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_rows = buildRealisticCatalog();
        m_answer = toAnswer(m_rows);
    }

    void queryKeystrokeChurn()
    {
        ShortcutReferenceModel model;
        model.setEverywhere(true);
        model.setRows(m_rows);

        const std::array<QString, 10> queries{
            QStringLiteral("f"),
            QStringLiteral("fo"),
            QStringLiteral("focus"),
            QStringLiteral("super shift left"),
            QStringLiteral("control super 3"),
            QStringLiteral("meta plus"),
            QStringLiteral("page down"),
            QStringLiteral("unassigned"),
            QStringLiteral("quick settings"),
            QString(),
        };

        auto run = [&]() {
            int total = 0;
            for (int r = 0; r < 10; ++r) {
                for (const auto& q : queries) {
                    model.setQuery(q);
                    total += model.count();
                }
            }
            return total;
        };

        QVERIFY(run() > 0);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(total > 0);
            qInfo("[bench] queryKeystrokeChurn (100 queries): %lld us", us);
        }

        int total = 0;
        QBENCHMARK {
            total = run();
        }
        QVERIFY(total > 0);
    }

    void scopeAndFilterToggle()
    {
        ShortcutReferenceModel model;
        model.setRows(m_rows);

        const std::array<QString, 5> scopes{
            QStringLiteral("tiling"),  QStringLiteral("scrolling"), QStringLiteral("snapping"),
            QStringLiteral("general"), QStringLiteral("shell"),
        };

        auto run = [&]() {
            int total = 0;
            for (int r = 0; r < 10; ++r) {
                for (const auto& s : scopes) {
                    model.setScope(s);
                    total += model.count();
                }
                model.setAssignedOnly((r & 1) != 0);
                total += model.count();
            }
            return total;
        };

        QVERIFY(run() > 0);

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const int total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QVERIFY(total > 0);
            qInfo("[bench] scopeAndFilterToggle (70 rebuilds): %lld us", us);
        }

        int total = 0;
        QBENCHMARK {
            total = run();
        }
        QVERIFY(total > 0);
    }

    void catalogReadRows()
    {
        const auto warm = ShortcutCatalog::readRows(m_answer);
        QVERIFY(warm);
        QCOMPARE(warm->size(), m_rows.size());

        constexpr int kIters = 50;
        auto run = [&]() {
            qsizetype total = 0;
            for (int i = 0; i < kIters; ++i) {
                total += ShortcutCatalog::readRows(m_answer)->size();
            }
            return total;
        };

        static bool logged = false;
        if (!logged) {
            logged = true;
            const auto t0 = std::chrono::steady_clock::now();
            const qsizetype total = run();
            const auto us = static_cast<long long>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count());
            QCOMPARE(total, m_rows.size() * kIters);
            qInfo("[bench] catalogReadRows (%d reads): %lld us", kIters, us);
        }

        qsizetype total = 0;
        QBENCHMARK {
            total = run();
        }
        QCOMPARE(total, m_rows.size() * kIters);
    }

private:
    QVariantList m_rows;
    QJsonArray m_answer;
};

QTEST_GUILESS_MAIN(TestShortcutReferenceBenchmark)
#include "test_shortcutreferencemodel_benchmark.moc"
