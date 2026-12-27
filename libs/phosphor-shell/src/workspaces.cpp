// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/Workspaces.h>

#include "extworkspaceclient_p.h"
#include "workspacebackend_p.h"

#include <QCoreApplication>
#include <QPair>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace {
/// The label for a workspace the compositor names empty. Through
/// QCoreApplication::translate with this library's own context, the shape
/// the shell libraries use for their strings: it ships in English until a
/// catalog for the context is extracted.
QString fallbackWorkspaceName(int position)
{
    return QCoreApplication::translate("PhosphorShell", "Workspace %1").arg(position);
}

QString displayName(const PhosphorShell::WorkspaceEntry& entry, int position)
{
    return entry.name.isEmpty() ? fallbackWorkspaceName(position) : entry.name;
}

/// A compositor can name a workspace itself, with its number or as "Workspace 3".
bool isGeneratedName(const QString& name)
{
    static const QRegularExpression kGenerated(QStringLiteral("^(?:Workspace )?\\d+$"));
    return kGenerated.match(name).hasMatch();
}

/// The name that the user gave, or nothing.
QString userName(const PhosphorShell::WorkspaceEntry& entry)
{
    return isGeneratedName(entry.name) ? QString() : entry.name;
}

QVariantList toEntries(const QList<PhosphorShell::WorkspaceEntry>& workspaces)
{
    QVariantList out;
    out.reserve(workspaces.size());
    for (const auto& workspace : workspaces) {
        out.append(QVariantMap{{QStringLiteral("id"), workspace.id},
                               {QStringLiteral("name"), userName(workspace)},
                               {QStringLiteral("active"), workspace.active},
                               {QStringLiteral("urgent"), workspace.urgent}});
    }
    return out;
}

/// Row of the first active workspace, or -1.
int activeRowOf(const QList<PhosphorShell::WorkspaceEntry>& entries)
{
    for (int row = 0; row < entries.size(); ++row) {
        if (entries.at(row).active) {
            return row;
        }
    }
    return -1;
}
} // namespace

namespace PhosphorShell {

// =====================================================================
// WorkspaceListModel
// =====================================================================

WorkspaceListModel::WorkspaceListModel(WorkspaceBackend* backend, QObject* parent)
    : QAbstractListModel(parent)
    , m_backend(backend)
{
    if (!m_backend) {
        return;
    }
    connect(m_backend.data(), &WorkspaceBackend::workspacesChanged, this, &WorkspaceListModel::reload);
    connect(m_backend.data(), &WorkspaceBackend::supportedChanged, this, &WorkspaceListModel::reload);
    reload();
}

WorkspaceListModel::~WorkspaceListModel() = default;

int WorkspaceListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_ids.size();
}

QVariant WorkspaceListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_ids.size()) {
        return {};
    }
    switch (role) {
    case IdRole:
        return m_ids.at(index.row());
    case NameRole:
        return m_names.at(index.row());
    case IsActiveRole:
        return index.row() == m_activeRow;
    case CanRemoveRole:
        return m_canRemove.at(index.row());
    default:
        return {};
    }
}

QHash<int, QByteArray> WorkspaceListModel::roleNames() const
{
    return {
        {IdRole, "workspaceId"},
        {NameRole, "name"},
        {IsActiveRole, "isActive"},
        {CanRemoveRole, "canRemove"},
    };
}

void WorkspaceListModel::reload()
{
    const quint64 generation = ++m_reloadGeneration;
    const bool supported = m_backend && m_backend->isSupported();
    const QList<WorkspaceEntry> entries = m_backend ? m_backend->workspaces() : QList<WorkspaceEntry>();
    QStringList ids;
    QStringList names;
    QList<bool> canRemove;
    ids.reserve(entries.size());
    names.reserve(entries.size());
    canRemove.reserve(entries.size());
    for (int row = 0; row < entries.size(); ++row) {
        ids.append(entries.at(row).id);
        names.append(displayName(entries.at(row), row + 1));
        canRemove.append(supported && entries.at(row).canRemove);
    }
    const int activeRow = activeRowOf(entries);

    if (ids != m_ids || names != m_names) {
        beginResetModel();
        m_ids = ids;
        m_names = names;
        m_canRemove = canRemove;
        m_activeRow = activeRow;
        endResetModel();
        return;
    }
    const bool activeChanged = activeRow != m_activeRow;
    const bool canRemoveChanged = canRemove != m_canRemove;
    if (!activeChanged && !canRemoveChanged) {
        return;
    }
    // Same list, updated active workspace or remove capability: emit targeted
    // dataChanged instead of resetting the model so delegates keep hover state
    // and in-flight transitions.
    const int previous = m_activeRow;
    m_activeRow = activeRow;
    QList<QPair<int, QList<int>>> changes;
    if (!canRemoveChanged) {
        if (previous >= 0) {
            changes.append({previous, {IsActiveRole}});
        }
        if (m_activeRow >= 0) {
            changes.append({m_activeRow, {IsActiveRole}});
        }
    } else {
        const QList<bool> previousCanRemove = std::move(m_canRemove);
        m_canRemove = std::move(canRemove);
        for (int row = 0; row < m_ids.size(); ++row) {
            QList<int> roles;
            if (activeChanged && (row == previous || row == m_activeRow)) {
                roles.append(IsActiveRole);
            }
            if (previousCanRemove.at(row) != m_canRemove.at(row)) {
                roles.append(CanRemoveRole);
            }
            if (!roles.isEmpty()) {
                changes.append({row, std::move(roles)});
            }
        }
    }
    const QPointer<WorkspaceListModel> guard(this);
    for (const auto& [row, roles] : std::as_const(changes)) {
        if (!guard || m_reloadGeneration != generation) {
            return;
        }
        Q_EMIT dataChanged(index(row), index(row), roles);
    }
}

// =====================================================================
// Workspaces (singleton facade)
// =====================================================================

Workspaces::Workspaces(QObject* parent)
    : Workspaces(ExtWorkspaceClient::shared(), parent)
{
}

Workspaces::Workspaces(WorkspaceBackend* backend, QObject* parent)
    : QObject(parent)
    , m_backend(backend)
    // Always a model, even with no backend, so QML can bind
    // `Repeater { model: Workspaces.model }` unconditionally.
    , m_model(new WorkspaceListModel(backend, this))
{
    if (!m_backend) {
        return;
    }
    m_activeId = activeId();
    m_activeName = activeName();
    m_activeIndex = activeIndex();
    m_count = count();
    m_entries = toEntries(m_backend->workspaces());
    m_canCreateWorkspace = canCreateWorkspace();
    connect(m_backend.data(), &WorkspaceBackend::workspacesChanged, this, &Workspaces::sync);
    connect(m_backend.data(), &WorkspaceBackend::supportedChanged, this, &Workspaces::supportedChanged);
    connect(m_backend.data(), &WorkspaceBackend::supportedChanged, this, &Workspaces::syncCapabilities);
    connect(m_backend.data(), &WorkspaceBackend::capabilitiesChanged, this, &Workspaces::syncCapabilities);
}

Workspaces::~Workspaces() = default;

Workspaces* Workspaces::create(QQmlEngine* engine, QJSEngine* scriptEngine)
{
    Q_UNUSED(engine)
    Q_UNUSED(scriptEngine)
    // Per-engine wrapper over the process-wide client, matching Toplevels:
    // the QML registry deletes the wrapper on engine teardown while the
    // client (parented to qApp) survives the hot reload.
    return new Workspaces();
}

void Workspaces::sync()
{
    // Read the published workspace snapshot once to derive active metadata and count.
    const QList<WorkspaceEntry> entries = m_backend ? m_backend->workspaces() : QList<WorkspaceEntry>();
    const int row = activeRowOf(entries);
    const QString nextId = row >= 0 ? entries.at(row).id : QString();
    const QString nextName = row >= 0 ? displayName(entries.at(row), row + 1) : QString();
    const int nextIndex = m_backend ? row + 1 : 0;
    // Before the first signal, so that each handler reads the new list.
    const QVariantList nextEntries = toEntries(entries);
    const bool entriesDiffer = nextEntries != m_entries;
    m_entries = nextEntries;
    if (nextId != m_activeId || nextName != m_activeName || nextIndex != m_activeIndex) {
        m_activeId = nextId;
        m_activeName = nextName;
        m_activeIndex = nextIndex;
        Q_EMIT activeChanged();
    }
    const int nextCount = static_cast<int>(entries.size());
    if (nextCount != m_count) {
        m_count = nextCount;
        Q_EMIT countChanged();
    }
    if (entriesDiffer) {
        Q_EMIT entriesChanged();
    }
}

void Workspaces::syncCapabilities()
{
    const bool nextCanCreate = canCreateWorkspace();
    const bool nextCanRename = canRenameWorkspace();
    if (nextCanCreate != m_canCreateWorkspace || nextCanRename != m_canRenameWorkspace) {
        m_canCreateWorkspace = nextCanCreate;
        m_canRenameWorkspace = nextCanRename;
        Q_EMIT capabilitiesChanged();
    }
}

QAbstractListModel* Workspaces::model() const
{
    return m_model;
}

QString Workspaces::activeId() const
{
    if (!m_backend) {
        return {};
    }
    const auto entries = m_backend->workspaces();
    const int row = activeRowOf(entries);
    return row >= 0 ? entries.at(row).id : QString();
}

QString Workspaces::activeName() const
{
    if (!m_backend) {
        return {};
    }
    const auto entries = m_backend->workspaces();
    const int row = activeRowOf(entries);
    return row >= 0 ? displayName(entries.at(row), row + 1) : QString();
}

int Workspaces::activeIndex() const
{
    return m_backend ? activeRowOf(m_backend->workspaces()) + 1 : 0;
}

int Workspaces::count() const
{
    return m_backend ? int(m_backend->workspaces().size()) : 0;
}

QVariantList Workspaces::entries() const
{
    return m_entries;
}

bool Workspaces::isSupported() const
{
    return m_backend && m_backend->isSupported();
}

bool Workspaces::canCreateWorkspace() const
{
    return m_backend && m_backend->isSupported() && m_backend->canCreateWorkspace();
}

bool Workspaces::canRenameWorkspace() const
{
    return isSupported() && m_rename;
}

void Workspaces::setRenameFunction(RenameFunction rename)
{
    m_rename = std::move(rename);
    syncCapabilities();
}

bool Workspaces::canRemoveWorkspace(const QString& id) const
{
    if (!m_backend || !m_backend->isSupported() || id.isEmpty()) {
        return false;
    }
    const auto entries = m_backend->workspaces();
    for (const auto& entry : entries) {
        if (entry.id == id) {
            return entry.canRemove;
        }
    }
    return false;
}

void Workspaces::switchTo(const QString& id)
{
    if (m_backend && !id.isEmpty()) {
        m_backend->activate(id);
    }
}

bool Workspaces::createWorkspace(const QString& name)
{
    if (!canCreateWorkspace()) {
        return false;
    }
    return m_backend->createWorkspace(name);
}

bool Workspaces::removeWorkspace(const QString& id)
{
    if (!canRemoveWorkspace(id)) {
        return false;
    }
    return m_backend->removeWorkspace(id);
}

bool Workspaces::renameWorkspace(const QString& id, const QString& name)
{
    if (!canRenameWorkspace()) {
        return false;
    }
    const auto entries = m_backend->workspaces();
    if (std::ranges::none_of(entries, [&id](const WorkspaceEntry& entry) {
            return entry.id == id;
        })) {
        return false;
    }
    if (isGeneratedName(name)) {
        m_renames.remove(id);
        Q_EMIT renameFinished(id, QCoreApplication::translate("PhosphorShell", "A name cannot be only a number."));
        return true;
    }
    const quint64 number = ++m_lastRename;
    m_renames.insert(id, number);
    // A copy, because the call can end the connection that the function came from.
    const RenameFunction rename = m_rename;
    rename(id, name, [self = QPointer<Workspaces>(this), id, number](const QString& error) {
        if (self && self->m_renames.value(id) == number) {
            self->m_renames.remove(id);
            Q_EMIT self->renameFinished(id, error);
        }
    });
    return true;
}

} // namespace PhosphorShell
