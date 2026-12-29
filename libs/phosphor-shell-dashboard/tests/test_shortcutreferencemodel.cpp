// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../src/shortcutreferencemodel.h"

#include <QCoreApplication>
#include <QEvent>
#include <QHash>
#include <QSignalSpy>
#include <QTest>
#include <QTranslator>

#include <utility>

using PhosphorShellDashboard::ShortcutReferenceModel;

namespace {
QVariantMap action(const QString& id, const QString& mode, const QStringList& triggers = {}, const QString& label = {})
{
    return {{QStringLiteral("id"), id},
            {QStringLiteral("mode"), mode},
            {QStringLiteral("label"), label.isEmpty() ? id : label},
            {QStringLiteral("triggers"), triggers}};
}

QVariantList directionalFamily()
{
    QVariantList rows;
    for (const auto& direction :
         {QStringLiteral("Left"), QStringLiteral("Right"), QStringLiteral("Up"), QStringLiteral("Down")})
        rows.append(action(QStringLiteral("focus_zone_") + direction.toLower(), QStringLiteral("all"),
                           {QStringLiteral("Alt+Shift+") + direction}, QStringLiteral("Focus ") + direction));
    return rows;
}

QVariantList displayed(const ShortcutReferenceModel& model)
{
    QVariantList rows;
    for (const auto& group : model.groups())
        rows.append(group.toMap().value(QLatin1String("rows")).toList());
    return rows;
}

QStringList ids(const ShortcutReferenceModel& model)
{
    QStringList result;
    for (const auto& row : displayed(model))
        result.append(row.toMap().value(QLatin1String("id")).toString());
    return result;
}

QVariantList groupRows(const ShortcutReferenceModel& model, const QString& id)
{
    for (const auto& value : model.groups()) {
        const auto group = value.toMap();
        if (group.value(QLatin1String("id")).toString() == id)
            return group.value(QLatin1String("rows")).toList();
    }
    return {};
}

QStringList rowIds(const QVariantList& rows)
{
    QStringList result;
    for (const auto& row : rows)
        result.append(row.toMap().value(QLatin1String("id")).toString());
    return result;
}

class ReferenceTranslator : public QTranslator
{
public:
    bool isEmpty() const override
    {
        return false;
    }
    QString translate(const char* context, const char* source, const char*, int) const override
    {
        if (qstrcmp(context, "PhosphorShellDashboard") != 0)
            return {};
        if (qstrcmp(source, "Focus") == 0)
            return QStringLiteral("Fokus");
        if (qstrcmp(source, "Enter") == 0)
            return QStringLiteral("Eingabe");
        return {};
    }
};
} // namespace

class TestShortcutReferenceModel : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void modesAndCapability()
    {
        ShortcutReferenceModel model;
        auto rows = directionalFamily();
        rows.append(
            action(QStringLiteral("focus_master"), QStringLiteral("autotile"), {QStringLiteral("Meta+Shift+M")}));
        rows.append(action(QStringLiteral("retile"), QStringLiteral("managed"), {QStringLiteral("Meta+Ctrl+T")}));
        rows.append(action(QStringLiteral("span_window_left"), QStringLiteral("snapping")));
        rows.append(action(QStringLiteral("scroll_center_column"), QStringLiteral("scrolling")));
        rows.append(action(QStringLiteral("layout_picker"), QStringLiteral("layouts")));
        rows.append(action(QStringLiteral("open_settings"), QStringLiteral("all")));
        rows.append(action(QStringLiteral("swap_virtual_screen_left"), QStringLiteral("all")));
        model.setRows(rows);
        QCOMPARE(model.count(), 7); // shared focus, master, retile, layout
        QVERIFY(ids(model).contains(QStringLiteral("focus_master")));
        QVERIFY(!ids(model).contains(QStringLiteral("open_settings")));
        model.setScope(QStringLiteral("scrolling"));
        QCOMPARE(model.count(), 7);
        QVERIFY(!ids(model).contains(QStringLiteral("focus_master")));
        QVERIFY(ids(model).contains(QStringLiteral("scroll_center_column")));
        model.setScope(QStringLiteral("snapping"));
        QCOMPARE(model.count(), 6);
        QVERIFY(!ids(model).contains(QStringLiteral("retile")));
        model.setLayoutsAvailable(false);
        QCOMPARE(model.count(), 5);
        model.setScope(QStringLiteral("general"));
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.groups().size(), 2);
        QCOMPARE(model.groups()[0].toMap().value(QLatin1String("id")).toString(), QStringLiteral("general"));
        QCOMPARE(model.groups()[1].toMap().value(QLatin1String("id")).toString(), QStringLiteral("virtual-screens"));
        model.setEverywhere(true);
        QCOMPARE(model.count(), 18); // ten applicable native actions + eight external
        QVERIFY(!ids(model).contains(QStringLiteral("layout_picker")));
    }

    void eachActionIsInOneOfTheScopes()
    {
        // One id for each group, with each mode that a catalog can send.
        QVariantList rows;
        for (const auto* mode : {"all", "layouts", "snapping", "tiling", "autotile", "managed", "scrolling", "general",
                                 "", "a-later-mode"}) {
            for (const auto* id : {"focus_%1", "move_window_%1", "span_window_%1", "scroll_%1", "scroll_focus_tab_%1",
                                   "%1_column_width", "%1_window_height", "scroll_view_%1", "%1_master_ratio",
                                   "next_layout_%1", "swap_virtual_screen_%1", "compositor:%1"}) {
                rows.append(action(QString::fromLatin1(id).arg(QLatin1String(mode)), QString::fromLatin1(mode)));
            }
        }
        ShortcutReferenceModel model;
        model.setRows(rows);
        model.setEverywhere(true);
        const QStringList all = ids(model);
        QCOMPARE(all.size(), rows.size() + 8);
        model.setEverywhere(false);
        QStringList missing = all;
        QStringList sectionIds;
        for (const QVariant& section : model.sections()) {
            sectionIds.append(section.toMap().value(QLatin1String("id")).toString());
        }
        QVERIFY(sectionIds.contains(QStringLiteral("a-later-mode")));
        for (const QString& scope : std::as_const(sectionIds)) {
            model.setScope(scope);
            QCOMPARE(model.scope(), scope);
            const QStringList inScope = ids(model);
            QVERIFY(!inScope.isEmpty());
            missing.removeIf([&inScope](const QString& id) {
                return inScope.contains(id);
            });
        }
        QCOMPARE(missing, QStringList{});
        // An action with no placement mode does not show in the modes.
        model.setScope(QStringLiteral("general"));
        QVERIFY(ids(model).contains(QStringLiteral("general_column_width")));
        model.setScope(QStringLiteral("tiling"));
        QVERIFY(!ids(model).contains(QStringLiteral("general_column_width")));
    }

    void shellCommandsAreExternalAndNeverInventBindings()
    {
        ShortcutReferenceModel model;
        QVERIFY(model.shellBindings().isEmpty());
        model.setRows(
            {action(QStringLiteral("launcher.toggle"), QStringLiteral("all"), {QStringLiteral("Meta+Space")})});
        model.setScope(QStringLiteral("shell"));
        QCOMPARE(model.count(), 8);
        for (const auto& value : displayed(model)) {
            const auto row = value.toMap();
            QVERIFY(row.value(QLatin1String("external")).toBool());
            QVERIFY(!row.value(QLatin1String("assigned")).toBool());
            QVERIFY(row.value(QLatin1String("triggers")).toStringList().isEmpty());
            QVERIFY(row.value(QLatin1String("bindings")).toList().isEmpty());
        }
        model.setAssignedOnly(true);
        QCOMPARE(model.count(), 0);
        model.setAssignedOnly(false);
        model.setQuery(QStringLiteral("quick settings"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("panels.quick-settings")});
    }

    void shellBindingsPopulateShellRowsAndFilterCorrectly()
    {
        ShortcutReferenceModel model;
        model.setScope(QStringLiteral("shell"));
        QCOMPARE(model.count(), 8);

        QSignalSpy bindingsSpy(&model, &ShortcutReferenceModel::shellBindingsChanged);
        QSignalSpy groupsSpy(&model, &ShortcutReferenceModel::groupsChanged);

        const QVariantMap bindings{
            {QStringLiteral("launcher.toggle"),
             QStringList{QStringLiteral(" Meta "), QString(), QStringLiteral("   "), QStringLiteral("Meta"),
                         QStringLiteral("Alt+Space")}},
            {QStringLiteral("lock.lock"),
             QVariantList{QStringLiteral("Meta+L"), QStringLiteral("  "), QStringLiteral("Meta+L"), 123}},
            {QStringLiteral("panels.notifications"), QStringLiteral("Meta+N")},
            {QStringLiteral("panels.power"), 42},
            {QStringLiteral("unknown.action"), QStringList{QStringLiteral("Meta+X")}},
        };
        model.setShellBindings(bindings);
        QCOMPARE(bindingsSpy.count(), 1);
        QCOMPARE(groupsSpy.count(), 1);
        QCOMPARE(model.shellBindings(), bindings);
        QCOMPARE(model.count(), 8);

        // Re-setting an identical map is a no-op.
        model.setShellBindings(bindings);
        QCOMPARE(bindingsSpy.count(), 1);
        QCOMPARE(groupsSpy.count(), 1);

        QHash<QString, QVariantMap> byId;
        for (const auto& value : displayed(model)) {
            const auto row = value.toMap();
            byId.insert(row.value(QLatin1String("id")).toString(), row);
        }
        QCOMPARE(byId.size(), 8);
        QVERIFY(!byId.contains(QStringLiteral("unknown.action")));

        const auto launcher = byId.value(QStringLiteral("launcher.toggle"));
        QVERIFY(launcher.value(QLatin1String("external")).toBool());
        QVERIFY(launcher.value(QLatin1String("assigned")).toBool());
        QCOMPARE(launcher.value(QLatin1String("description")).toString(),
                 QStringLiteral("Configured in your compositor’s shortcut settings."));
        QCOMPARE(launcher.value(QLatin1String("triggers")).toStringList(),
                 (QStringList{QStringLiteral("Meta"), QStringLiteral("Alt+Space")}));
        const auto launcherBindings = launcher.value(QLatin1String("bindings")).toList();
        QCOMPARE(launcherBindings.size(), 2);
        QCOMPARE(launcherBindings[0].toStringList(), (QStringList{QStringLiteral("Meta")}));
        QCOMPARE(launcherBindings[1].toStringList(), (QStringList{QStringLiteral("Alt"), QStringLiteral("Space")}));

        const auto lock = byId.value(QStringLiteral("lock.lock"));
        QVERIFY(lock.value(QLatin1String("external")).toBool());
        QVERIFY(lock.value(QLatin1String("assigned")).toBool());
        QCOMPARE(lock.value(QLatin1String("triggers")).toStringList(), (QStringList{QStringLiteral("Meta+L")}));
        const auto lockBindings = lock.value(QLatin1String("bindings")).toList();
        QCOMPARE(lockBindings.size(), 1);
        QCOMPARE(lockBindings[0].toStringList(), (QStringList{QStringLiteral("Meta"), QStringLiteral("L")}));

        for (auto it = byId.cbegin(); it != byId.cend(); ++it) {
            QVERIFY(it.value().value(QLatin1String("external")).toBool());
            if (it.key() == QLatin1String("launcher.toggle") || it.key() == QLatin1String("lock.lock")) {
                continue;
            }
            QVERIFY(!it.value().value(QLatin1String("assigned")).toBool());
            QCOMPARE(it.value().value(QLatin1String("description")).toString(),
                     QStringLiteral("Assign this shell action in your compositor’s shortcut configuration."));
            QVERIFY(it.value().value(QLatin1String("triggers")).toStringList().isEmpty());
            QVERIFY(it.value().value(QLatin1String("bindings")).toList().isEmpty());
        }

        // Updating native rows preserves shellBindings and still drops colliding native shell IDs.
        model.setRows(
            {action(QStringLiteral("focus_master"), QStringLiteral("autotile"), {QStringLiteral("Meta+Shift+M")}),
             action(QStringLiteral("launcher.toggle"), QStringLiteral("all"), {QStringLiteral("Meta+Space")})});
        QCOMPARE(model.count(), 8);
        QVariantMap launcherAfterRows;
        for (const auto& value : displayed(model)) {
            const auto row = value.toMap();
            if (row.value(QLatin1String("id")).toString() == QLatin1String("launcher.toggle")) {
                launcherAfterRows = row;
                break;
            }
        }
        QVERIFY(!launcherAfterRows.isEmpty());
        QVERIFY(launcherAfterRows.value(QLatin1String("external")).toBool());
        QCOMPARE(launcherAfterRows.value(QLatin1String("triggers")).toStringList(),
                 (QStringList{QStringLiteral("Meta"), QStringLiteral("Alt+Space")}));
        model.setEverywhere(true);
        QCOMPARE(model.count(), 9);
        QVERIFY(ids(model).contains(QStringLiteral("focus_master")));
        model.setEverywhere(false);
        model.setScope(QStringLiteral("shell"));

        // assignedOnly filters down to bound shell actions.
        model.setAssignedOnly(true);
        QCOMPARE(model.count(), 2);
        QCOMPARE(ids(model), (QStringList{QStringLiteral("launcher.toggle"), QStringLiteral("lock.lock")}));

        // Search matches compositor-provided key triggers and respects assigned state.
        model.setQuery(QStringLiteral("Super L"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("lock.lock")});
        model.setQuery(QStringLiteral("Alt Space"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("launcher.toggle")});
        model.setAssignedOnly(false);
        model.setQuery(QStringLiteral("unassigned"));
        QCOMPARE(model.count(), 6);
        QVERIFY(!ids(model).contains(QStringLiteral("launcher.toggle")));
        QVERIFY(!ids(model).contains(QStringLiteral("lock.lock")));
        model.setQuery(QString());

        // Updating and clearing shellBindings notifies and resets shell rows to unassigned.
        const int groupsBeforeUpdate = groupsSpy.count();
        const QVariantMap updated{
            {QStringLiteral("dashboard.toggle"), QStringList{QStringLiteral("Meta+Return")}},
        };
        model.setShellBindings(updated);
        QCOMPARE(bindingsSpy.count(), 2);
        QCOMPARE(groupsSpy.count(), groupsBeforeUpdate + 1);

        ReferenceTranslator translator;
        QCoreApplication::installTranslator(&translator);
        QEvent change(QEvent::LanguageChange);
        QCoreApplication::sendEvent(&model, &change);
        QCoreApplication::removeTranslator(&translator);
        QVariantMap translatedDashboard;
        for (const auto& value : displayed(model)) {
            const auto row = value.toMap();
            if (row.value(QLatin1String("id")).toString() == QLatin1String("dashboard.toggle")) {
                translatedDashboard = row;
                break;
            }
        }
        QVERIFY(!translatedDashboard.isEmpty());
        const auto dashboardBindings = translatedDashboard.value(QLatin1String("bindings")).toList();
        QCOMPARE(dashboardBindings.size(), 1);
        QCOMPARE(dashboardBindings[0].toStringList(), (QStringList{QStringLiteral("Meta"), QStringLiteral("Eingabe")}));

        const int groupsBeforeClear = groupsSpy.count();
        model.setShellBindings({});
        QCOMPARE(bindingsSpy.count(), 3);
        QCOMPARE(groupsSpy.count(), groupsBeforeClear + 1);
        QVERIFY(model.shellBindings().isEmpty());
        QCOMPARE(model.count(), 8);
        for (const auto& value : displayed(model)) {
            const auto row = value.toMap();
            QVERIFY(row.value(QLatin1String("external")).toBool());
            QVERIFY(!row.value(QLatin1String("assigned")).toBool());
            QVERIFY(row.value(QLatin1String("triggers")).toStringList().isEmpty());
            QVERIFY(row.value(QLatin1String("bindings")).toList().isEmpty());
        }
    }

    void theOverviewActionNeedsAnOverview()
    {
        ShortcutReferenceModel model;
        model.setScope(QStringLiteral("shell"));
        const auto ids = [&model] {
            QStringList out;
            for (const auto& row : displayed(model)) {
                out.append(row.toMap().value(QLatin1String("id")).toString());
            }
            return out;
        };
        QCOMPARE(model.count(), 8);
        QVERIFY(ids().contains(QLatin1String("dashboard.toggle")));

        QSignalSpy changed(&model, &ShortcutReferenceModel::overviewAvailableChanged);
        model.setOverviewAvailable(false);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(model.count(), 7);
        QVERIFY(!ids().contains(QLatin1String("dashboard.toggle")));
        // The bindings make the actions again.
        model.setShellBindings({{QStringLiteral("dashboard.toggle"), QStringLiteral("Meta+D")}});
        QCOMPARE(model.count(), 7);
        model.setOverviewAvailable(false);
        QCOMPARE(changed.count(), 1);

        model.setOverviewAvailable(true);
        QCOMPARE(model.count(), 8);
        QVERIFY(ids().contains(QLatin1String("dashboard.toggle")));
    }

    void completeFamiliesPreserveChildrenAndCount()
    {
        ShortcutReferenceModel model;
        model.setRows(directionalFamily());
        QCOMPARE(model.count(), 4);
        QCOMPARE(displayed(model).size(), 1);
        auto family = displayed(model).first().toMap();
        QVERIFY(family.value(QLatin1String("family")).toBool());
        QCOMPARE(family.value(QLatin1String("id")).toString(), QStringLiteral("family:focus_zone"));
        QCOMPARE(family.value(QLatin1String("children")).toList().size(), 4);
        QVERIFY(family.value(QLatin1String("triggers")).toStringList().isEmpty());
        QCOMPARE(family.value(QLatin1String("keyParts")).toStringList().last(), QStringLiteral("←→↑↓"));
        model.setQuery(QStringLiteral("focus"));
        QCOMPARE(displayed(model).size(), 4); // Search exposes each matching action.
        model.setQuery(QString());
        auto rows = directionalFamily();
        auto left = rows[0].toMap();
        left.insert(QStringLiteral("triggers"),
                    QStringList{QStringLiteral("Meta+H"), QStringLiteral("Alt+Shift+Left")});
        rows[0] = left;
        model.setRows(rows);
        family = displayed(model).first().toMap();
        QVERIFY(family.value(QLatin1String("keyParts")).toStringList().isEmpty());
        QCOMPARE(family.value(QLatin1String("children"))
                     .toList()[0]
                     .toMap()
                     .value(QLatin1String("triggers"))
                     .toStringList()
                     .size(),
                 2);
    }

    void incompleteOffPatternAndUnassignedFamiliesDoNotCompress()
    {
        ShortcutReferenceModel model;
        auto rows = directionalFamily();
        rows.removeLast();
        model.setRows(rows);
        QVERIFY(displayed(model).first().toMap().value(QLatin1String("keyParts")).toStringList().isEmpty());
        rows = directionalFamily();
        for (qsizetype i = 0; i < rows.size(); ++i) {
            auto row = rows[i].toMap();
            row.insert(QStringLiteral("triggers"),
                       QStringList{QStringLiteral("Alt+Shift+") + QStringLiteral("ABCD").mid(i, 1)});
            rows[i] = row;
        }
        model.setRows(rows);
        QVERIFY(displayed(model).first().toMap().value(QLatin1String("keyParts")).toStringList().isEmpty());
        rows[0] = action(QStringLiteral("focus_zone_left"), QStringLiteral("all"));
        model.setRows(rows);
        model.setAssignedOnly(true);
        QCOMPARE(model.count(), 3);
        QCOMPARE(displayed(model).first().toMap().value(QLatin1String("children")).toList().size(), 3);
        QVERIFY(displayed(model).first().toMap().value(QLatin1String("keyParts")).toStringList().isEmpty());
    }

    void numberedFamiliesAndUnassignedSearch()
    {
        ShortcutReferenceModel model;
        QVariantList rows;
        for (int i = 1; i <= 9; ++i)
            rows.append(action(QStringLiteral("snap_to_zone_") + QString::number(i), QStringLiteral("all"),
                               {QStringLiteral("Meta+Ctrl+") + QString::number(i)}));
        model.setRows(rows);
        QCOMPARE(model.count(), 9);
        QCOMPARE(displayed(model).first().toMap().value(QLatin1String("keyParts")).toStringList().last(),
                 QStringLiteral("1–9"));
        rows[3] = action(QStringLiteral("snap_to_zone_4"), QStringLiteral("all"));
        model.setRows(rows);
        QVERIFY(displayed(model).first().toMap().value(QLatin1String("keyParts")).toStringList().isEmpty());
        model.setQuery(QStringLiteral("unassigned"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("snap_to_zone_4")});
        model.setQuery(QStringLiteral("Control Super 3"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("snap_to_zone_3")});
    }

    void alternateSearchDoesNotCombineDifferentBindings()
    {
        ShortcutReferenceModel model;
        model.setRows(
            {action(QStringLiteral("focus_zone_left"), QStringLiteral("all"),
                    {QStringLiteral("Meta+H"), QStringLiteral("Alt+Shift+Left")}, QStringLiteral("Move focus left"))});
        for (const auto& query :
             {QStringLiteral("Super H"), QStringLiteral("Windows key H"), QStringLiteral("Alt Shift Left"),
              QStringLiteral("focus super h"), QStringLiteral("alt shift ←")}) {
            model.setQuery(query);
            QCOMPARE(model.count(), 1);
        }
        for (const auto& query :
             {QStringLiteral("Meta Shift H"), QStringLiteral("Meta Alt"), QStringLiteral("Super Left")}) {
            model.setQuery(query);
            QCOMPARE(model.count(), 0);
        }
        model.setQuery(QString());
        const auto bindings = displayed(model).first().toMap().value(QLatin1String("bindings")).toList();
        QCOMPARE(bindings.size(), 2);
        QCOMPARE(bindings[1].toStringList().last(), QStringLiteral("←"));
    }

    void functionAndNamedKeysStayWithinOneAlternative()
    {
        ShortcutReferenceModel model;
        model.setRows({action(QStringLiteral("focus_zone_left"), QStringLiteral("all"),
                              {QStringLiteral("Meta+H"), QStringLiteral("Ctrl+F1"), QStringLiteral("Alt+Del"),
                               QStringLiteral("Ctrl+VolumeDown")})});
        for (const auto& query : {QStringLiteral("Meta F1"), QStringLiteral("Meta Delete"), QStringLiteral("Alt F1"),
                                  QStringLiteral("Meta VolumeDown")}) {
            model.setQuery(query);
            QCOMPARE(model.count(), 0);
        }
        for (const auto& query : {QStringLiteral("Control F1"), QStringLiteral("F1"), QStringLiteral("Alt Delete"),
                                  QStringLiteral("Ctrl VolumeDown")}) {
            model.setQuery(query);
            QCOMPARE(model.count(), 1);
        }
    }

    void whitespaceBindingsRemainUnassigned()
    {
        ShortcutReferenceModel model;
        model.setRows({action(QStringLiteral("focus_zone_left"), QStringLiteral("all"),
                              {QString(), QStringLiteral("   "), QStringLiteral("\t")})});
        QCOMPARE(model.count(), 1);
        const auto row = displayed(model).first().toMap();
        QVERIFY(!row.value(QLatin1String("assigned")).toBool());
        QVERIFY(row.value(QLatin1String("bindings")).toList().isEmpty());
        model.setAssignedOnly(true);
        QCOMPARE(model.count(), 0);
    }

    void reentrantQueryPublishesACoherentResult()
    {
        ShortcutReferenceModel model;
        connect(&model, &ShortcutReferenceModel::groupsChanged, &model, [&model] {
            if (model.query().isEmpty())
                model.setQuery(QStringLiteral("no such shortcut"));
        });
        model.setRows(directionalFamily());
        QVERIFY(model.groups().isEmpty());
        QCOMPARE(model.count(), 0);
    }

    void keyAliasesLiteralPlusAndDescriptions()
    {
        ShortcutReferenceModel model;
        auto plus =
            action(QStringLiteral("increase_master_ratio"), QStringLiteral("autotile"), {QStringLiteral("Meta++")});
        plus.insert(QStringLiteral("description"), QStringLiteral("Grow the master area"));
        model.setRows(
            {plus,
             action(QStringLiteral("swap_master"), QStringLiteral("autotile"), {QStringLiteral("Meta+Shift+Return")}),
             action(QStringLiteral("restore_window_size"), QStringLiteral("all"), {QStringLiteral("Meta+Escape")}),
             action(QStringLiteral("scroll_view_page_back"), QStringLiteral("scrolling"),
                    {QStringLiteral("Meta+PgDown")})});
        model.setQuery(QStringLiteral("Meta++"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("increase_master_ratio")});
        model.setQuery(QStringLiteral("meta plus"));
        QCOMPARE(model.count(), 1);
        model.setQuery(QStringLiteral("grow master"));
        QCOMPARE(model.count(), 1);
        model.setQuery(QStringLiteral("enter"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("swap_master")});
        model.setQuery(QStringLiteral("esc"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("restore_window_size")});
        model.setScope(QStringLiteral("scrolling"));
        model.setQuery(QStringLiteral("page down"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("scroll_view_page_back")});
        QCOMPARE(model.keyPartsForTrigger(QStringLiteral("Meta++")),
                 (QStringList{QStringLiteral("Meta"), QStringLiteral("+")}));
    }

    void mediaKeysHaveReadableLabels()
    {
        ShortcutReferenceModel model;
        QCOMPARE(model.keyPartsForTrigger(QStringLiteral("XF86AudioRaiseVolume")),
                 QStringList{QStringLiteral("Volume up")});
        QCOMPARE(model.keyPartsForTrigger(QStringLiteral("Shift+XF86MonBrightnessDown")),
                 (QStringList{QStringLiteral("Shift"), QStringLiteral("Brightness down")}));
        // A key that has no label keeps its words.
        QCOMPARE(model.keyPartsForTrigger(QStringLiteral("XF86TouchpadToggle")),
                 QStringList{QStringLiteral("Touchpad toggle")});
    }

    void aSearchFindsTheLabelOfAMediaKey()
    {
        ShortcutReferenceModel model;
        auto rows = directionalFamily();
        auto first = rows[0].toMap();
        first.insert(QStringLiteral("triggers"), QStringList{QStringLiteral("XF86AudioRaiseVolume")});
        rows[0] = first;
        model.setRows(rows);
        model.setQuery(QStringLiteral("volume up"));
        QCOMPARE(displayed(model).size(), 1);
        model.setQuery(QStringLiteral("XF86AudioRaiseVolume"));
        QCOMPARE(displayed(model).size(), 1);
    }

    void scrollingUsesTemplatesExplanation()
    {
        ShortcutReferenceModel model;
        auto row = action(QStringLiteral("layout_picker"), QStringLiteral("layouts"));
        row.insert(QStringLiteral("description"), QStringLiteral("Pick a layout"));
        row.insert(QStringLiteral("templatesDescription"), QStringLiteral("Pick a column template"));
        model.setRows({row});
        QCOMPARE(displayed(model).first().toMap().value(QLatin1String("description")).toString(),
                 QStringLiteral("Pick a layout"));
        model.setScope(QStringLiteral("scrolling"));
        QCOMPARE(displayed(model).first().toMap().value(QLatin1String("description")).toString(),
                 QStringLiteral("Pick a column template"));
    }

    // A search in all the modes finds both texts of a row, and the row shows the text that it found.
    void aSearchEverywhereFindsTheTextsOfEachMode()
    {
        ShortcutReferenceModel model;
        auto row = action(QStringLiteral("layout_picker"), QStringLiteral("layouts"));
        row.insert(QStringLiteral("description"), QStringLiteral("Pick an arrangement"));
        row.insert(QStringLiteral("templatesDescription"), QStringLiteral("Pick a column template"));
        model.setRows({row, action(QStringLiteral("snap_to_zone_1"), QStringLiteral("snapping"))});
        model.setEverywhere(true);
        const auto description = [&model] {
            const QVariantList rows = displayed(model);
            return rows.size() == 1 ? rows.first().toMap().value(QLatin1String("description")).toString() : QString();
        };
        for (const QString& scope : {QStringLiteral("scrolling"), QStringLiteral("tiling")}) {
            model.setScope(scope);
            model.setQuery(QStringLiteral("column template"));
            QCOMPARE(description(), QStringLiteral("Pick a column template"));
            model.setQuery(QStringLiteral("arrangement"));
            QCOMPARE(description(), QStringLiteral("Pick an arrangement"));
        }
        // The texts of the scope come first when both match.
        model.setQuery(QStringLiteral("layout_picker"));
        model.setScope(QStringLiteral("scrolling"));
        QCOMPARE(description(), QStringLiteral("Pick a column template"));
        // An action of another mode is in the result.
        model.setQuery(QStringLiteral("snap_to_zone_1"));
        QCOMPARE(model.count(), 1);
        model.setEverywhere(false);
        QCOMPARE(model.count(), 0);
    }

    void primaryControlsFollowReferenceOrderWithoutChangingBindings()
    {
        ShortcutReferenceModel model;
        model.setEverywhere(true);
        // The host registers shared actions ahead of its direction/master
        // controls. Reversing family members also exercises child ordering.
        QVariantList rows{
            action(QStringLiteral("toggle_window_float"), QStringLiteral("all")),
            action(QStringLiteral("scroll_switch_focus_float_tiling"), QStringLiteral("all")),
            action(QStringLiteral("cycle_window_backward"), QStringLiteral("all")),
            action(QStringLiteral("scroll_focus_column_last"), QStringLiteral("scrolling")),
            action(QStringLiteral("focus_master"), QStringLiteral("autotile"),
                   {QStringLiteral("Meta+Z"), QStringLiteral("Alt+M")}, QStringLiteral("Translated master label")),
            action(QStringLiteral("swap_master"), QStringLiteral("autotile")),
            action(QStringLiteral("cycle_window_forward"), QStringLiteral("all")),
            action(QStringLiteral("scroll_focus_column_first"), QStringLiteral("scrolling")),
            action(QStringLiteral("rotate_windows_counterclockwise"), QStringLiteral("all")),
            action(QStringLiteral("rotate_windows_clockwise"), QStringLiteral("all")),
        };
        for (const auto* prefix : {"swap_window_", "move_window_", "focus_zone_"}) {
            for (const auto* direction : {"down", "up", "right", "left"}) {
                const QString id = QString::fromLatin1(prefix) + QString::fromLatin1(direction);
                rows.append(action(id, QStringLiteral("all")));
            }
        }
        for (int i = 9; i >= 1; --i)
            rows.append(action(QStringLiteral("snap_to_zone_") + QString::number(i), QStringLiteral("all")));
        model.setRows(rows);
        const auto focus = groupRows(model, QStringLiteral("focus"));
        QCOMPARE(
            rowIds(focus),
            (QStringList{QStringLiteral("family:focus_zone"), QStringLiteral("focus_master"),
                         QStringLiteral("scroll_switch_focus_float_tiling"), QStringLiteral("cycle_window_forward"),
                         QStringLiteral("cycle_window_backward"), QStringLiteral("scroll_focus_column_first"),
                         QStringLiteral("scroll_focus_column_last")}));
        const auto master = focus[1].toMap();
        QCOMPARE(master.value(QLatin1String("label")).toString(), QStringLiteral("Translated master label"));
        QCOMPARE(master.value(QLatin1String("triggers")).toStringList(),
                 (QStringList{QStringLiteral("Meta+Z"), QStringLiteral("Alt+M")}));
        QCOMPARE(master.value(QLatin1String("mode")).toString(), QStringLiteral("autotile"));
        QCOMPARE(rowIds(focus.first().toMap().value(QLatin1String("children")).toList()),
                 (QStringList{QStringLiteral("focus_zone_left"), QStringLiteral("focus_zone_right"),
                              QStringLiteral("focus_zone_up"), QStringLiteral("focus_zone_down")}));
        QCOMPARE(rowIds(groupRows(model, QStringLiteral("arrange"))),
                 (QStringList{QStringLiteral("family:move_window"), QStringLiteral("family:swap_window"),
                              QStringLiteral("family:snap_to_zone"), QStringLiteral("swap_master"),
                              QStringLiteral("toggle_window_float"), QStringLiteral("rotate_windows_clockwise"),
                              QStringLiteral("rotate_windows_counterclockwise")}));
    }

    void referenceSizingAndUnknownExtensionsKeepStableOrder()
    {
        ShortcutReferenceModel model;
        model.setEverywhere(true);
        QVariantList rows{
            action(QStringLiteral("retile"), QStringLiteral("managed")),
            action(QStringLiteral("decrease_master_count"), QStringLiteral("autotile")),
            action(QStringLiteral("restore_window_size"), QStringLiteral("all")),
            action(QStringLiteral("increase_master_ratio"), QStringLiteral("autotile")),
            action(QStringLiteral("scroll_equalize_window_heights"), QStringLiteral("scrolling")),
            action(QStringLiteral("scroll_increase_window_height"), QStringLiteral("scrolling")),
            action(QStringLiteral("scroll_cycle_window_height"), QStringLiteral("scrolling")),
        };
        rows.append(action(QStringLiteral("focus_extension_b"), QStringLiteral("all")));
        rows.append(action(QStringLiteral("focus_extension_a"), QStringLiteral("all")));
        rows.append(action(QStringLiteral("focus_master"), QStringLiteral("autotile")));
        rows.append(action(QStringLiteral("focus_new_a"), QStringLiteral("all")));
        rows.append(action(QStringLiteral("focus_new_b"), QStringLiteral("all")));
        model.setRows(rows);
        QCOMPARE(rowIds(groupRows(model, QStringLiteral("sizing"))),
                 (QStringList{QStringLiteral("increase_master_ratio"), QStringLiteral("decrease_master_count"),
                              QStringLiteral("restore_window_size"), QStringLiteral("retile")}));
        QCOMPARE(
            rowIds(groupRows(model, QStringLiteral("window-size"))),
            (QStringList{QStringLiteral("scroll_cycle_window_height"), QStringLiteral("scroll_increase_window_height"),
                         QStringLiteral("scroll_equalize_window_heights")}));
        QCOMPARE(rowIds(groupRows(model, QStringLiteral("focus"))),
                 (QStringList{QStringLiteral("focus_master"), QStringLiteral("focus_extension_b"),
                              QStringLiteral("focus_extension_a"), QStringLiteral("focus_new_a"),
                              QStringLiteral("focus_new_b")}));
    }

    void notificationsDuplicatesAndTranslation()
    {
        ShortcutReferenceModel model;
        QSignalSpy groups(&model, &ShortcutReferenceModel::groupsChanged);
        QSignalSpy count(&model, &ShortcutReferenceModel::countChanged);
        auto rows = directionalFamily();
        rows.append(rows.first()); // A duplicate ID never gains another action.
        rows.append(QVariantMap{});
        model.setRows(rows);
        QCOMPARE(model.count(), 4);
        QCOMPARE(count.count(), 1);
        QCOMPARE(groups.count(), 1);
        model.setRows(rows);
        model.setScope(QStringLiteral("tiling"));
        model.setScope(QStringLiteral("invalid"));
        model.setAssignedOnly(false);
        model.setLayoutsAvailable(true);
        QCOMPARE(groups.count(), 1);
        ReferenceTranslator translator;
        QCoreApplication::installTranslator(&translator);
        QEvent change(QEvent::LanguageChange);
        QCoreApplication::sendEvent(&model, &change);
        QCOMPARE(model.groups().first().toMap().value(QLatin1String("label")).toString(), QStringLiteral("Fokus"));
        QCOMPARE(model.keyPartsForTrigger(QStringLiteral("Return")), QStringList{QStringLiteral("Eingabe")});
        QCoreApplication::removeTranslator(&translator);
    }

    void dynamicSectionsFollowAvailableModesAndFallbackOnRemoval()
    {
        ShortcutReferenceModel model;
        QSignalSpy sectionsSpy(&model, &ShortcutReferenceModel::sectionsChanged);
        QSignalSpy scopeSpy(&model, &ShortcutReferenceModel::scopeChanged);

        model.setRows({
            action(QStringLiteral("focus_zone_left"), QStringLiteral("all"), {QStringLiteral("Meta+H")}),
            action(QStringLiteral("monocle_cycle"), QStringLiteral("monocle"), {QStringLiteral("Meta+Space")}),
            action(QStringLiteral("open_settings"), QStringLiteral("all"), {QStringLiteral("Meta+,")}),
        });

        model.setAvailableModes({
            QVariantMap{{QStringLiteral("id"), QStringLiteral("snapping")},
                        {QStringLiteral("name"), QStringLiteral("Snapping")},
                        {QStringLiteral("shortcutScope"), QStringLiteral("snapping")}},
            QVariantMap{{QStringLiteral("id"), QStringLiteral("monocle")},
                        {QStringLiteral("name"), QStringLiteral("Monocle")},
                        {QStringLiteral("shortcutScope"), QStringLiteral("monocle")}},
        });
        model.setModesKnown(true);

        // Previous default scope ("tiling") is absent, so scope falls back to the first available section ("snapping").
        QCOMPARE(model.scope(), QStringLiteral("snapping"));
        QVERIFY(sectionsSpy.count() >= 1);
        QVERIFY(scopeSpy.count() >= 1);

        // Switching to the 4th mode scope works and filters its rows + shared placement rows.
        model.setScope(QStringLiteral("monocle"));
        QCOMPARE(model.scope(), QStringLiteral("monocle"));
        QCOMPARE(ids(model), (QStringList{QStringLiteral("focus_zone_left"), QStringLiteral("monocle_cycle")}));

        // Removing all modes (0 modes) leaves General + Shell and falls back to "general".
        model.setAvailableModes({});
        QCOMPARE(model.scope(), QStringLiteral("general"));
        QCOMPARE(model.sections().size(), 2);
        QCOMPARE(model.sections().at(0).toMap().value(QLatin1String("id")).toString(), QStringLiteral("general"));
        QCOMPARE(model.sections().at(1).toMap().value(QLatin1String("id")).toString(), QStringLiteral("shell"));
        QCOMPARE(ids(model), QStringList{QStringLiteral("open_settings")});
    }
};
QTEST_GUILESS_MAIN(TestShortcutReferenceModel)
#include "test_shortcutreferencemodel.moc"
