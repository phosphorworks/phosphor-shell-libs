// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The Workspaces singleton and its list model over a backend this test
// drives: the QML-facing contract (roles, change-gated signals, a switch as
// a dataChanged rather than a reset, `supported` following the source)
// without a compositor. test_extworkspaceclient covers the protocol side.

#include <PhosphorShell/Workspaces.h>

#include "workspacebackend_p.h"

#include <QAbstractListModel>
#include <QSignalSpy>
#include <QtTest/QtTest>

#include <utility>

using PhosphorShell::WorkspaceBackend;
using PhosphorShell::WorkspaceEntry;
using PhosphorShell::WorkspaceListModel;
using PhosphorShell::Workspaces;

namespace {
class FakeBackend : public WorkspaceBackend
{
public:
    bool isSupported() const override
    {
        return supported;
    }
    bool canCreateWorkspace() const override
    {
        return canCreate;
    }
    QList<WorkspaceEntry> workspaces() const override
    {
        return entries;
    }
    void activate(const QString& id) override
    {
        activated.append(id);
    }
    bool createWorkspace(const QString& name) override
    {
        if (!supported || !canCreate) {
            return false;
        }
        created.append(name);
        return true;
    }
    bool removeWorkspace(const QString& id) override
    {
        if (!supported || id.isEmpty()) {
            return false;
        }
        for (const auto& entry : std::as_const(entries)) {
            if (entry.id == id && entry.canRemove) {
                removed.append(id);
                return true;
            }
        }
        return false;
    }

    void setSupported(bool value)
    {
        supported = value;
        Q_EMIT supportedChanged();
    }
    void setCanCreate(bool value)
    {
        canCreate = value;
        Q_EMIT capabilitiesChanged();
    }
    void publish(const QList<WorkspaceEntry>& next)
    {
        entries = next;
        Q_EMIT workspacesChanged();
    }

    bool supported = false;
    bool canCreate = false;
    QList<WorkspaceEntry> entries;
    QStringList activated;
    QStringList created;
    QStringList removed;
};

WorkspaceEntry entry(const char* id, const char* name, bool active = false, bool canRemove = false)
{
    return WorkspaceEntry{QString::fromLatin1(id), QString::fromLatin1(name), active, false, canRemove};
}
} // namespace

class TestWorkspaces : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The role names are the delegate's entire contract: a rename would
    /// break every `required property` silently, since QML reports a
    /// missing role as undefined rather than an error.
    void roleNamesArePinned()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        const QHash<int, QByteArray> roles = workspaces.model()->roleNames();
        QCOMPARE(roles.value(WorkspaceListModel::IdRole), QByteArray("workspaceId"));
        QCOMPARE(roles.value(WorkspaceListModel::NameRole), QByteArray("name"));
        QCOMPARE(roles.value(WorkspaceListModel::IsActiveRole), QByteArray("isActive"));
        QCOMPARE(roles.value(WorkspaceListModel::CanRemoveRole), QByteArray("canRemove"));
        QCOMPARE(roles.size(), 4);
    }

    /// QML binds `Repeater { model: Workspaces.model }` unconditionally, so
    /// the model exists even with nothing behind it.
    void withoutABackendEverythingIsEmpty()
    {
        Workspaces workspaces(static_cast<WorkspaceBackend*>(nullptr));
        QVERIFY(workspaces.model());
        QVERIFY(!workspaces.isSupported());
        QVERIFY(!workspaces.canCreateWorkspace());
        QVERIFY(!workspaces.canRemoveWorkspace(QStringLiteral("anything")));
        QCOMPARE(workspaces.count(), 0);
        QCOMPARE(workspaces.activeIndex(), 0);
        QVERIFY(workspaces.activeId().isEmpty());
        QCOMPARE(workspaces.model()->rowCount(), 0);
        workspaces.switchTo(QStringLiteral("anything"));
        QVERIFY(!workspaces.createWorkspace(QStringLiteral("New")));
        QVERIFY(!workspaces.removeWorkspace(QStringLiteral("anything")));
    }

    /// `supported` follows the source as its global comes and goes.
    void supportedFollowsTheBackend()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        QSignalSpy supported(&workspaces, &Workspaces::supportedChanged);
        QVERIFY(!workspaces.isSupported());
        backend.setSupported(true);
        QCOMPARE(supported.count(), 1);
        QVERIFY(workspaces.isSupported());
        backend.setSupported(false);
        QCOMPARE(supported.count(), 2);
        QVERIFY(!workspaces.isSupported());
    }

    void modelAndActiveFollowTheList()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        QSignalSpy active(&workspaces, &Workspaces::activeChanged);
        QSignalSpy count(&workspaces, &Workspaces::countChanged);
        auto* model = workspaces.model();

        backend.publish({entry("a", "Mail"), entry("b", "Code", true), entry("c", "")});
        QCOMPARE(count.count(), 1);
        QCOMPARE(active.count(), 1);
        QCOMPARE(workspaces.count(), 3);
        QCOMPARE(workspaces.activeId(), QStringLiteral("b"));
        QCOMPARE(workspaces.activeName(), QStringLiteral("Code"));
        QCOMPARE(workspaces.activeIndex(), 2);
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(model->data(model->index(0), WorkspaceListModel::IdRole).toString(), QStringLiteral("a"));
        QCOMPARE(model->data(model->index(1), WorkspaceListModel::IsActiveRole).toBool(), true);
        // An unnamed workspace still gets a label, numbered by position.
        QCOMPARE(model->data(model->index(2), WorkspaceListModel::NameRole).toString(), QStringLiteral("Workspace 3"));

        // The same list again: nothing to announce.
        backend.publish(backend.entries);
        QCOMPARE(count.count(), 1);
        QCOMPARE(active.count(), 1);

        // A workspace added before the active one keeps its id and moves
        // its position, which is still an activeChanged.
        backend.publish({entry("z", "New"), entry("a", "Mail"), entry("b", "Code", true), entry("c", "")});
        QCOMPARE(workspaces.activeId(), QStringLiteral("b"));
        QCOMPARE(workspaces.activeIndex(), 3);
        QCOMPARE(active.count(), 2);
        QCOMPARE(count.count(), 2);
    }

    /// The view of the bar reads one list. A name shows only when the user
    /// gave one: an empty name and the names that a compositor makes are none.
    void entriesTellAUserNameFromNone()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        QSignalSpy changed(&workspaces, &Workspaces::entriesChanged);
        QVERIFY(workspaces.entries().isEmpty());
        // A handler of an earlier signal reads the new list.
        qsizetype seen = -1;
        connect(&workspaces, &Workspaces::activeChanged, this, [&workspaces, &seen] {
            seen = workspaces.entries().size();
        });

        backend.publish({entry("a", "Mail", true), entry("b", ""), entry("c", "Workspace 3"), entry("d", "4"),
                         entry("e", "Workspace 5 b")});
        QCOMPARE(changed.count(), 1);
        QCOMPARE(seen, 5);
        QStringList names;
        const QVariantList entries = workspaces.entries();
        for (const auto& value : entries) {
            names.append(value.toMap().value(QStringLiteral("name")).toString());
        }
        QCOMPARE(names, (QStringList{QStringLiteral("Mail"), {}, {}, {}, QStringLiteral("Workspace 5 b")}));
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("a"));
        QVERIFY(entries.at(0).toMap().value(QStringLiteral("active")).toBool());
        QVERIFY(!entries.at(1).toMap().value(QStringLiteral("active")).toBool());

        // The same list again: nothing to announce.
        backend.publish(backend.entries);
        QCOMPARE(changed.count(), 1);

        // A window on another workspace needs attention.
        auto next = backend.entries;
        next[1].urgent = true;
        backend.publish(next);
        QCOMPARE(changed.count(), 2);
        QVERIFY(workspaces.entries().at(1).toMap().value(QStringLiteral("urgent")).toBool());
    }

    /// A switch re-styles two rows. A reset would rebuild every pager
    /// delegate and restart its transition.
    void aSwitchIsTwoDataChangesNotAReset()
    {
        FakeBackend backend;
        backend.entries = {entry("a", "One", true), entry("b", "Two"), entry("c", "Three")};
        Workspaces workspaces(&backend);
        auto* model = workspaces.model();
        QSignalSpy reset(model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);

        backend.publish({entry("a", "One"), entry("b", "Two"), entry("c", "Three", true)});
        QCOMPARE(reset.count(), 0);
        QCOMPARE(changed.count(), 2);
        QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 0);
        QCOMPARE(changed.at(1).at(0).value<QModelIndex>().row(), 2);
        QCOMPARE(changed.at(1).at(2).value<QList<int>>(), QList<int>{WorkspaceListModel::IsActiveRole});
        QCOMPARE(workspaces.activeId(), QStringLiteral("c"));

        // A rename is a different list.
        backend.publish({entry("a", "Uno"), entry("b", "Two"), entry("c", "Three", true)});
        QCOMPARE(reset.count(), 1);

        // No workspace active at all.
        backend.publish({entry("a", "Uno"), entry("b", "Two"), entry("c", "Three")});
        QCOMPARE(workspaces.activeIndex(), 0);
        QVERIFY(workspaces.activeId().isEmpty());
    }

    void switchToForwardsKnownShapes()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        workspaces.switchTo(QString());
        workspaces.switchTo(QStringLiteral("b"));
        QCOMPARE(backend.activated, QStringList{QStringLiteral("b")});
    }

    /// The global vanishing empties everything in one update.
    void losingTheSourceEmptiesTheModel()
    {
        FakeBackend backend;
        backend.supported = true;
        backend.entries = {entry("a", "One", true)};
        Workspaces workspaces(&backend);
        QSignalSpy count(&workspaces, &Workspaces::countChanged);
        QSignalSpy active(&workspaces, &Workspaces::activeChanged);
        backend.publish({});
        backend.setSupported(false);
        QCOMPARE(count.count(), 1);
        QCOMPARE(active.count(), 1);
        QCOMPARE(workspaces.model()->rowCount(), 0);
        QVERIFY(!workspaces.isSupported());
    }

    void createAndRemoveAreCapabilityGated()
    {
        FakeBackend backend;
        Workspaces workspaces(&backend);
        QSignalSpy capabilities(&workspaces, &Workspaces::capabilitiesChanged);
        auto* model = workspaces.model();

        // Unsupported backend blocks creation and removal even if capability flags are set.
        backend.setCanCreate(true);
        backend.publish({entry("a", "One", true, true)});
        QVERIFY(!workspaces.canCreateWorkspace());
        QCOMPARE(capabilities.count(), 0);
        QVERIFY(!workspaces.canRemoveWorkspace(QStringLiteral("a")));
        QCOMPARE(model->data(model->index(0), WorkspaceListModel::CanRemoveRole).toBool(), false);
        QVERIFY(!workspaces.createWorkspace(QStringLiteral("Two")));
        QVERIFY(!workspaces.removeWorkspace(QStringLiteral("a")));
        QVERIFY(backend.created.isEmpty());
        QVERIFY(backend.removed.isEmpty());

        // Becoming supported exposes canCreateWorkspace, updates CanRemoveRole without a reset, and emits
        // capabilitiesChanged once.
        QSignalSpy supportReset(model, &QAbstractItemModel::modelReset);
        QSignalSpy supportChanged(model, &QAbstractItemModel::dataChanged);
        backend.setSupported(true);
        QVERIFY(workspaces.canCreateWorkspace());
        QCOMPARE(capabilities.count(), 1);
        QCOMPARE(supportReset.count(), 0);
        QCOMPARE(supportChanged.count(), 1);
        QCOMPARE(supportChanged.at(0).at(2).value<QList<int>>(), QList<int>{WorkspaceListModel::CanRemoveRole});
        QCOMPARE(model->data(model->index(0), WorkspaceListModel::CanRemoveRole).toBool(), true);
        QVERIFY(workspaces.createWorkspace(QStringLiteral("Two")));
        QVERIFY(workspaces.createWorkspace());
        QCOMPARE(backend.created, (QStringList{QStringLiteral("Two"), QString()}));

        // Duplicate capability signal with unchanged value is change-gated.
        backend.setCanCreate(true);
        QCOMPARE(capabilities.count(), 1);

        // Per-workspace canRemove gates removeWorkspace and rejects empty/unknown/incapable ids.
        backend.publish({entry("a", "One", true, false), entry("b", "Two", false, true)});
        QVERIFY(!workspaces.canRemoveWorkspace(QString()));
        QVERIFY(!workspaces.canRemoveWorkspace(QStringLiteral("unknown")));
        QVERIFY(!workspaces.canRemoveWorkspace(QStringLiteral("a")));
        QVERIFY(workspaces.canRemoveWorkspace(QStringLiteral("b")));
        QCOMPARE(model->data(model->index(0), WorkspaceListModel::CanRemoveRole).toBool(), false);
        QCOMPARE(model->data(model->index(1), WorkspaceListModel::CanRemoveRole).toBool(), true);
        QVERIFY(!workspaces.removeWorkspace(QString()));
        QVERIFY(!workspaces.removeWorkspace(QStringLiteral("unknown")));
        QVERIFY(!workspaces.removeWorkspace(QStringLiteral("a")));
        QVERIFY(workspaces.removeWorkspace(QStringLiteral("b")));
        QCOMPARE(backend.removed, QStringList{QStringLiteral("b")});

        // Toggling both active and canRemove in one publish emits targeted dataChanged with combined roles and no
        // reset.
        QSignalSpy reset(model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
        backend.publish({entry("a", "One", false, true), entry("b", "Two", true, true)});
        QCOMPARE(reset.count(), 0);
        QCOMPARE(changed.count(), 2);
        QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 0);
        QCOMPARE(changed.at(0).at(2).value<QList<int>>(),
                 (QList<int>{WorkspaceListModel::IsActiveRole, WorkspaceListModel::CanRemoveRole}));
        QCOMPARE(changed.at(1).at(0).value<QModelIndex>().row(), 1);
        QCOMPARE(changed.at(1).at(2).value<QList<int>>(), QList<int>{WorkspaceListModel::IsActiveRole});

        // Losing support drops canCreateWorkspace and CanRemoveRole and emits capabilitiesChanged.
        backend.setSupported(false);
        QVERIFY(!workspaces.canCreateWorkspace());
        QCOMPARE(model->data(model->index(0), WorkspaceListModel::CanRemoveRole).toBool(), false);
        QCOMPARE(model->data(model->index(1), WorkspaceListModel::CanRemoveRole).toBool(), false);
        QCOMPARE(capabilities.count(), 2);
        QVERIFY(!workspaces.createWorkspace(QStringLiteral("Three")));
        QVERIFY(!workspaces.removeWorkspace(QStringLiteral("b")));
    }

    // The protocol has no rename, so it works only with the function of the app.
    void renameNeedsTheFunctionOfTheApp()
    {
        FakeBackend backend;
        backend.supported = true;
        backend.publish({entry("a", "One", true), entry("b", "Two")});
        Workspaces workspaces(&backend);
        QSignalSpy capabilities(&workspaces, &Workspaces::capabilitiesChanged);
        QSignalSpy finished(&workspaces, &Workspaces::renameFinished);
        QVERIFY(!workspaces.canRenameWorkspace());
        QVERIFY(!workspaces.renameWorkspace(QStringLiteral("a"), QStringLiteral("Mail")));

        QStringList calls;
        Workspaces::RenameDone done;
        workspaces.setRenameFunction([&](const QString& id, const QString& name, const Workspaces::RenameDone& end) {
            calls.append(id + QLatin1Char('=') + name);
            done = end;
        });
        QVERIFY(workspaces.canRenameWorkspace());
        QCOMPARE(capabilities.count(), 1);
        QVERIFY(!workspaces.renameWorkspace(QStringLiteral("c"), QStringLiteral("Mail")));
        QVERIFY(workspaces.renameWorkspace(QStringLiteral("b"), QStringLiteral("Mail")));
        QCOMPARE(calls, QStringList{QStringLiteral("b=Mail")});
        QCOMPARE(finished.count(), 0);
        done(QStringLiteral("Too long."));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0), (QVariantList{QStringLiteral("b"), QStringLiteral("Too long.")}));

        // The answer can come after the function is gone.
        QVERIFY(workspaces.renameWorkspace(QStringLiteral("a"), QString()));
        workspaces.setRenameFunction({});
        QVERIFY(!workspaces.canRenameWorkspace());
        QCOMPARE(capabilities.count(), 2);
        done({});
        QCOMPARE(finished.count(), 2);
        QCOMPARE(finished.at(1), (QVariantList{QStringLiteral("a"), QString()}));

        // Only the last rename of a workspace tells its end.
        QList<Workspaces::RenameDone> ends;
        workspaces.setRenameFunction([&](const QString&, const QString&, const Workspaces::RenameDone& end) {
            ends.append(end);
        });
        QVERIFY(workspaces.renameWorkspace(QStringLiteral("a"), QStringLiteral("Mail")));
        QVERIFY(workspaces.renameWorkspace(QStringLiteral("a"), QStringLiteral("Chat")));
        ends.at(0)({});
        QCOMPARE(finished.count(), 2);
        ends.at(1)(QStringLiteral("Refused."));
        QCOMPARE(finished.count(), 3);
        QCOMPARE(finished.at(2).at(1).toString(), QStringLiteral("Refused."));

        // The list hides a number, so the user would see no name.
        for (const QString& name : {QStringLiteral("3"), QStringLiteral("Workspace 3")}) {
            finished.clear();
            QVERIFY(workspaces.renameWorkspace(QStringLiteral("a"), name));
            QCOMPARE(finished.count(), 1);
            QVERIFY(!finished.at(0).at(1).toString().isEmpty());
        }
        QCOMPARE(ends.size(), 2);

        backend.setSupported(false);
        QVERIFY(!workspaces.canRenameWorkspace());
    }
};

QTEST_GUILESS_MAIN(TestWorkspaces)
#include "test_workspaces.moc"
