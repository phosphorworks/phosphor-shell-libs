// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QAbstractListModel>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

QT_BEGIN_NAMESPACE
class QQmlEngine;
class QJSEngine;
QT_END_NAMESPACE

namespace PhosphorShell {

class WorkspaceBackend;

/**
 * @brief Incrementally-updating model of the compositor's workspaces.
 *
 * Roles:
 *   - `workspaceId` — the workspace's identifier, unique and stable while
 *                    the workspace exists. Not `id`: QML's parser rejects
 *                    `id` as a delegate property name, and qmlformat fails
 *                    outright on it.
 *   - `name`        — the user-visible label.
 *   - `isActive`    — whether this is the current workspace.
 *   - `canRemove`   — whether the compositor allows removing this workspace.
 *
 * A workspace switch or capability change emits `dataChanged` over the
 * affected roles only, so a pager re-styles affected items instead of
 * rebuilding every delegate. The list is reset only when workspaces are
 * actually added, removed, reordered, or renamed.
 */
class PHOSPHORSHELL_EXPORT WorkspaceListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        NameRole,
        IsActiveRole,
        CanRemoveRole,
    };
    Q_ENUM(Role)

    /// Null `backend`: an empty model.
    explicit WorkspaceListModel(WorkspaceBackend* backend, QObject* parent = nullptr);
    ~WorkspaceListModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    void reload();

    QPointer<WorkspaceBackend> m_backend;
    QStringList m_ids;
    QStringList m_names;
    QList<bool> m_canRemove;
    // 0-based row of the active workspace, or -1 when none is.
    int m_activeRow = -1;
    // Generation counter guarding multi-row dataChanged loops against reentrant reload().
    quint64 m_reloadGeneration = 0;
};

/**
 * @brief QML singleton exposing the compositor's workspaces.
 *
 * Usage:
 *
 *     import Phosphor.Shell
 *
 *     Repeater {
 *         model: Workspaces.model
 *         delegate: Rectangle {
 *             required property string workspaceId
 *             required property string name
 *             required property bool isActive
 *             TapHandler { onTapped: Workspaces.switchTo(workspaceId) }
 *         }
 *     }
 *
 * The workspaces come from the compositor over ext-workspace-v1 (staging
 * in wayland-protocols). Every workspace group is listed, groups in the
 * order the compositor announced them, each ordered by its coordinates;
 * hidden workspaces are left out. When several groups (one per output, say)
 * each have an active workspace, `activeId` is the first of them in that
 * order.
 *
 * ## Identifiers, not indices
 *
 * The model's `workspaceId` role, `switchTo(id)`, `canRemoveWorkspace(id)`, and
 * `removeWorkspace(id)` are the interface for addressing a workspace. Positions
 * renumber whenever a workspace is created or removed, so anything holding a
 * workspace across such an event must key on the id.
 *
 * ## New names
 *
 * ext-workspace-v1 cannot give a workspace a new name. An app that knows
 * another way sets it with `setRenameFunction()`. Without it,
 * `canRenameWorkspace` is false, and a view shows no field for a name.
 *
 * `supported` is true while the compositor advertises
 * ext_workspace_manager_v1, and follows the global as it appears and
 * disappears. The global arrives asynchronously, so a shell reading it at
 * startup sees false first and then true. Without it everything is empty:
 * `count` is 0 and `activeId` is empty.
 */
// Registered as a QML singleton imperatively in ShellEngine::load(), same
// as Toplevels; the QML_* macros would need qt_add_qml_module, which this
// library does not use.
class PHOSPHORSHELL_EXPORT Workspaces : public QObject
{
    Q_OBJECT

    /// Bind `Repeater { model: Workspaces.model }`.
    Q_PROPERTY(QAbstractListModel* model READ model CONSTANT)
    /// Identifier of the current workspace, or empty when there is none.
    Q_PROPERTY(QString activeId READ activeId NOTIFY activeChanged)
    Q_PROPERTY(QString activeName READ activeName NOTIFY activeChanged)
    /// 1-based position of the current workspace, for a plain numeric
    /// readout, 0 when there is none. Do NOT use it to address a
    /// workspace — see the class docs.
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY activeChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// Every workspace in display order, for a view that needs all of them in
    /// one value. Each entry is a map with `id`, `name`, `active` and `urgent`.
    /// `name` is the name that the user gave, and it is empty when there is
    /// none. The `name` role of the model has a text for display in each case.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(bool supported READ isSupported NOTIFY supportedChanged)
    Q_PROPERTY(bool canCreateWorkspace READ canCreateWorkspace NOTIFY capabilitiesChanged FINAL)
    Q_PROPERTY(bool canRenameWorkspace READ canRenameWorkspace NOTIFY capabilitiesChanged FINAL)

public:
    /// Tells the end of one rename. An empty text means that the workspace has the name. Another text is the reason
    /// of the failure, for the user.
    using RenameDone = std::function<void(const QString& error)>;
    /// Asks the compositor to give the workspace with this id a name, and calls the last argument once, also later.
    using RenameFunction = std::function<void(const QString& id, const QString& name, const RenameDone& done)>;

    /// Over the process-wide ext-workspace client on Qt's Wayland
    /// connection.
    explicit Workspaces(QObject* parent = nullptr);
    /// Over `backend`, which must outlive this object or be destroyed with
    /// it. Null: always unsupported and empty.
    explicit Workspaces(WorkspaceBackend* backend, QObject* parent = nullptr);
    ~Workspaces() override;

    /// QML-singleton factory hook.
    [[nodiscard]] static Workspaces* create(QQmlEngine* engine, QJSEngine* scriptEngine);

    [[nodiscard]] QAbstractListModel* model() const;
    [[nodiscard]] QString activeId() const;
    [[nodiscard]] QString activeName() const;
    [[nodiscard]] int activeIndex() const;
    [[nodiscard]] int count() const;
    [[nodiscard]] QVariantList entries() const;
    [[nodiscard]] bool isSupported() const;
    [[nodiscard]] bool canCreateWorkspace() const;
    [[nodiscard]] bool canRenameWorkspace() const;
    /// The way to rename a workspace, or nothing while there is none, for example without a connection.
    void setRenameFunction(RenameFunction rename);
    /// Whether the workspace with this identifier currently advertises the
    /// remove capability.
    Q_INVOKABLE [[nodiscard]] bool canRemoveWorkspace(const QString& id) const;

    /// Switch to the workspace with this identifier. Unknown or empty ids
    /// are ignored. Asynchronous: the compositor confirms by way of the
    /// change signals, so `activeId` does not update on return.
    Q_INVOKABLE void switchTo(const QString& id);

    /// Ask the compositor to create a new workspace with an optional name.
    /// Returns false when unsupported or unavailable. Asynchronous: the new
    /// workspace appears on the model when the compositor announces it.
    Q_INVOKABLE bool createWorkspace(const QString& name = QString());

    /// Ask the compositor to remove the workspace with this identifier.
    /// Returns false when unknown, empty, or unsupported. Asynchronous: the
    /// workspace leaves the model when the compositor confirms removal.
    Q_INVOKABLE bool removeWorkspace(const QString& id);

    /// Ask the compositor to give the workspace with this identifier a name.
    /// An empty name takes the name away. Returns false when unknown or not
    /// possible, and then no signal follows. Asynchronous: `renameFinished`
    /// tells the end, and the new name comes with the list. A second call for
    /// the workspace takes the place of the first one, which then tells no end.
    /// A number, with or without "Workspace" before it, is refused: a workspace
    /// without a name has it, so `entries` never shows it.
    Q_INVOKABLE bool renameWorkspace(const QString& id, const QString& name);

Q_SIGNALS:
    void activeChanged();
    void countChanged();
    void entriesChanged();
    void supportedChanged();
    /// Emitted when `canCreateWorkspace` or `canRenameWorkspace` changes.
    void capabilitiesChanged();
    /// The end of renameWorkspace(). `error` is empty, or the reason of the failure for the user.
    void renameFinished(const QString& id, const QString& error);

private:
    void sync();
    void syncCapabilities();

    QPointer<WorkspaceBackend> m_backend;
    WorkspaceListModel* m_model = nullptr;
    // Last-published values, so the notifications are change-gated rather
    // than mirroring every update the backend makes.
    QString m_activeId;
    QString m_activeName;
    int m_activeIndex = 0;
    int m_count = 0;
    QVariantList m_entries;
    bool m_canCreateWorkspace = false;
    bool m_canRenameWorkspace = false;
    RenameFunction m_rename;
    // The number of the last rename of each workspace that waits for its end.
    QHash<QString, quint64> m_renames;
    quint64 m_lastRename = 0;
};

} // namespace PhosphorShell
