// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include "entryorder.h"
#include "folderscanner.h"
#include "stalefolders.h"

#include <PhosphorNameOrder/NameCollator.h>

#include <QDateTime>
#include <QHash>
#include <QStandardPaths>

#include <algorithm>
#include <iterator>
#include <numeric>
#include <utility>

namespace PhosphorServiceFiles {

namespace {

/// A new order with more moves than this is one `layoutChanged`.
constexpr qsizetype kMaxMoves = 32;

} // namespace

DesktopFolderModel::DesktopFolderModel(QObject* parent)
    : QAbstractListModel(parent)
    , m_scanner(std::make_unique<FolderScanner>(QStandardPaths::DesktopLocation, QStringLiteral("desktop-folder")))
    , m_collator(PhosphorNameOrder::nameCollator())
{
    connect(m_scanner->worker(), &FolderWorker::resultReady, this, &DesktopFolderModel::takeResult);
    connect(m_scanner->worker(), &FolderWorker::userDirsChanged, this, &DesktopFolderModel::refresh);
    connect(&StaleFolders::shared(), &StaleFolders::found, this, &DesktopFolderModel::refresh);
    refresh();
}

DesktopFolderModel::~DesktopFolderModel() = default;

QString DesktopFolderModel::folder() const
{
    return m_folder;
}

FolderState DesktopFolderModel::state() const
{
    return m_state;
}

QString DesktopFolderModel::reason() const
{
    return m_reason;
}

SortKey DesktopFolderModel::sortKey() const
{
    return m_sortKey;
}

void DesktopFolderModel::setSortKey(SortKey key)
{
    if (key == m_sortKey) {
        return;
    }
    m_sortKey = key;
    updateRows(Update::Sort);
    Q_EMIT sortKeyChanged();
}

bool DesktopFolderModel::sortReversed() const
{
    return m_sortReversed;
}

void DesktopFolderModel::setSortReversed(bool reversed)
{
    if (reversed == m_sortReversed) {
        return;
    }
    m_sortReversed = reversed;
    updateRows(Update::Sort);
    Q_EMIT sortReversedChanged();
}

bool DesktopFolderModel::foldersFirst() const
{
    return m_foldersFirst;
}

void DesktopFolderModel::setFoldersFirst(bool first)
{
    if (first == m_foldersFirst) {
        return;
    }
    m_foldersFirst = first;
    updateRows(Update::Sort);
    Q_EMIT foldersFirstChanged();
}

bool DesktopFolderModel::showHidden() const
{
    return m_showHidden;
}

void DesktopFolderModel::setShowHidden(bool show)
{
    if (show == m_showHidden) {
        return;
    }
    m_showHidden = show;
    updateRows(Update::Sync);
    Q_EMIT showHiddenChanged();
}

QString DesktopFolderModel::approvalStore() const
{
    return m_approvalStore;
}

void DesktopFolderModel::setApprovalStore(const QString& path)
{
    if (path == m_approvalStore) {
        return;
    }
    m_approvalStore = path;
    refresh();
    Q_EMIT approvalStoreChanged();
}

const std::vector<FileEntry>& DesktopFolderModel::entries() const
{
    return m_rows;
}

int DesktopFolderModel::rowOf(const QByteArray& fileName) const
{
    const auto it = std::ranges::find(m_rows, fileName, &FileEntry::fileName);
    return it == m_rows.end() ? -1 : int(it - m_rows.begin());
}

QStringList DesktopFolderModel::appIds() const
{
    return m_appIds;
}

QByteArrayList DesktopFolderModel::fileNamesOfApp(const QString& appId) const
{
    QByteArrayList names;
    for (const FileEntry& entry : m_rows) {
        if (entry.appIds.contains(appId)) {
            names.append(entry.fileName);
        }
    }
    return names;
}

void DesktopFolderModel::refresh()
{
    const QString folder = m_scanner->start(m_approvalStore);
    const bool isOtherFolder = folder != m_folder;
    m_folder = folder;
    if (isOtherFolder) {
        // The rows are of the old folder.
        const bool stateChanges = m_state != FolderState::Loading;
        m_state = FolderState::Loading;
        m_reason.clear();
        m_all = std::make_shared<const std::vector<FileEntry>>();
        updateRows(Update::Sync);
        Q_EMIT folderChanged();
        if (stateChanges) {
            Q_EMIT stateChanged();
        }
    }
}

void DesktopFolderModel::makeFolder()
{
    if (m_state == FolderState::Missing) {
        m_scanner->makeFolder();
    }
}

void DesktopFolderModel::takeResult()
{
    std::optional<FolderResult> result = m_scanner->take();
    if (!result) {
        return;
    }
    const bool stateChanges = m_state != result->state || m_reason != result->reason;
    m_state = result->state;
    m_reason = std::move(result->reason);
    m_all = std::make_shared<const std::vector<FileEntry>>(std::move(result->entries));
    updateRows(Update::Sync);
    if (stateChanges) {
        Q_EMIT stateChanged();
    }
}

void DesktopFolderModel::updateRows(Update update)
{
    // A slot can change the model during a row signal. A nested update of the
    // rows would break the one that runs, so it waits for its turn.
    m_pendingUpdate = std::max(m_pendingUpdate, update);
    if (m_isUpdating) {
        return;
    }
    m_isUpdating = true;
    while (m_pendingUpdate != Update::None) {
        if (std::exchange(m_pendingUpdate, Update::None) == Update::Sync) {
            syncRows();
        } else {
            sortRows();
        }
    }
    m_isUpdating = false;
    updateAppIds();
}

void DesktopFolderModel::updateAppIds()
{
    QStringList ids;
    for (const FileEntry& entry : m_rows) {
        ids += entry.appIds;
    }
    ids.sort();
    ids.removeDuplicates();
    if (ids != m_appIds) {
        m_appIds = std::move(ids);
        Q_EMIT appIdsChanged();
    }
}

void DesktopFolderModel::syncRows()
{
    // A slot can replace `m_all`, and `wanted` points into it.
    const auto all = m_all;
    const std::size_t countBefore = m_rows.size();
    QHash<QByteArray, const FileEntry*> wanted;
    wanted.reserve(qsizetype(all->size()));
    for (const FileEntry& entry : *all) {
        if (m_showHidden || !entry.isHidden) {
            wanted.insert(entry.fileName, &entry);
        }
    }

    // The rows that are gone, one signal for each run of them.
    for (int last = int(m_rows.size()) - 1; last >= 0; --last) {
        if (wanted.contains(m_rows[last].fileName)) {
            continue;
        }
        int first = last;
        while (first > 0 && !wanted.contains(m_rows[first - 1].fileName)) {
            --first;
        }
        beginRemoveRows({}, first, last);
        m_rows.erase(m_rows.begin() + first, m_rows.begin() + last + 1);
        endRemoveRows();
        last = first;
    }

    // The rows with new data, in the same way. What is left in `wanted` is new.
    int firstChanged = -1;
    for (int row = 0; row <= int(m_rows.size()); ++row) {
        bool changed = false;
        if (row < int(m_rows.size())) {
            const FileEntry* const entry = wanted.take(m_rows[row].fileName);
            changed = *entry != m_rows[row];
            if (changed) {
                m_rows[row] = *entry;
            }
        }
        if (changed && firstChanged < 0) {
            firstChanged = row;
        } else if (!changed && firstChanged >= 0) {
            Q_EMIT dataChanged(index(firstChanged), index(row - 1));
            firstChanged = -1;
        }
    }
    sortRows();

    std::vector<FileEntry> added;
    added.reserve(std::size_t(wanted.size()));
    for (const FileEntry* const entry : std::as_const(wanted)) {
        added.push_back(*entry);
    }
    addRows(std::move(added));
    if (m_rows.size() != countBefore) {
        Q_EMIT countChanged();
    }
}

void DesktopFolderModel::sortRows()
{
    if (m_sortKey == SortKey::Manual) {
        return;
    }
    const EntryOrder order{m_collator, m_sortKey, m_sortReversed, m_foldersFirst};
    if (std::ranges::is_sorted(m_rows, order)) {
        return;
    }
    // sorted[n] is the present row of the entry that goes to row n, and
    // ranks[row] is where the entry of this row goes.
    const int count = int(m_rows.size());
    std::vector<int> sorted(m_rows.size());
    std::iota(sorted.begin(), sorted.end(), 0);
    std::ranges::sort(sorted, [this, &order](int a, int b) {
        return order(m_rows[a], m_rows[b]);
    });
    std::vector<int> ranks(m_rows.size());
    for (int rank = 0; rank < count; ++rank) {
        ranks[sorted[rank]] = rank;
    }

    const std::vector<bool> stays = longestIncreasing(ranks);
    if (std::ranges::count(stays, false) > kMaxMoves) {
        Q_EMIT layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
        const QModelIndexList before = persistentIndexList();
        QModelIndexList after;
        after.reserve(before.size());
        for (const QModelIndex& old : before) {
            after.append(index(ranks[old.row()]));
        }
        std::vector<FileEntry> rows;
        rows.reserve(m_rows.size());
        for (const int row : sorted) {
            rows.push_back(std::move(m_rows[row]));
        }
        m_rows = std::move(rows);
        changePersistentIndexList(before, after);
        Q_EMIT layoutChanged({}, QAbstractItemModel::VerticalSortHint);
        return;
    }

    // Each entry that moves goes behind the entry before it in the new order,
    // which is in its place already. `ranks` follows the rows.
    std::vector<bool> movesRank(m_rows.size());
    for (int row = 0; row < count; ++row) {
        movesRank[ranks[row]] = !stays[row];
    }
    for (int rank = 0; rank < count; ++rank) {
        if (!movesRank[rank]) {
            continue;
        }
        const int from = int(std::ranges::find(ranks, rank) - ranks.begin());
        const int to = rank == 0 ? 0 : int(std::ranges::find(ranks, rank - 1) - ranks.begin()) + 1;
        if (to == from || to == from + 1) {
            continue;
        }
        // `to` counts the rows before the move, as in beginMoveRows().
        beginMoveRows({}, from, from, {}, to);
        const auto move = [from, to](auto& list) {
            if (from < to) {
                std::rotate(list.begin() + from, list.begin() + from + 1, list.begin() + to);
            } else {
                std::rotate(list.begin() + to, list.begin() + from, list.begin() + from + 1);
            }
        };
        move(m_rows);
        move(ranks);
        endMoveRows();
    }
}

void DesktopFolderModel::addRows(std::vector<FileEntry> added)
{
    if (added.empty()) {
        return;
    }
    const EntryOrder order{m_collator, m_sortKey, m_sortReversed, m_foldersFirst};
    std::ranges::sort(added, order);
    const auto rowFor = [this, &order](const FileEntry& entry) {
        return order.key == SortKey::Manual ? int(m_rows.size())
                                            : int(std::ranges::lower_bound(m_rows, entry, order) - m_rows.begin());
    };
    // From the end, so that the rows before a run keep their numbers. The
    // entries of one run go between the same two rows.
    for (int last = int(added.size()) - 1; last >= 0;) {
        const int row = rowFor(added[last]);
        int first = last;
        while (first > 0 && rowFor(added[first - 1]) == row) {
            --first;
        }
        beginInsertRows({}, row, row + last - first);
        m_rows.insert(m_rows.begin() + row, std::make_move_iterator(added.begin() + first),
                      std::make_move_iterator(added.begin() + last + 1));
        endInsertRows();
        last = first - 1;
    }
}

int DesktopFolderModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant DesktopFolderModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const FileEntry& entry = m_rows[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case LabelRole:
        return entry.label;
    case FileNameRole:
        return entry.fileName;
    case NameRole:
        return entry.name;
    case PathRole:
        return entry.path;
    case KindRole:
        return QVariant::fromValue(entry.kind);
    case MimeTypeRole:
        return entry.mimeType;
    case SizeRole:
        return entry.size;
    case ModifiedRole:
        return QDateTime::fromMSecsSinceEpoch(entry.modified / 1'000'000);
    case ChangedRole:
        return entry.changed;
    case IsSymlinkRole:
        return entry.isSymlink;
    case LinkTargetRole:
        return entry.linkTarget;
    case IsDanglingRole:
        return entry.isDangling;
    case IsHiddenRole:
        return entry.isHidden;
    case AppNameRole:
        return entry.appName;
    case IconRole:
        return entry.icon;
    case UrlRole:
        return entry.url;
    case MayLaunchRole:
        return entry.mayLaunch;
    case IsSystemAppRole:
        return entry.isSystemApp;
    case NameIsUtf8Role:
        return entry.nameIsUtf8;
    case AppIdsRole:
        return entry.appIds;
    case FileIdRole:
        return toText(entry.id);
    default:
        return {};
    }
}

QHash<int, QByteArray> DesktopFolderModel::roleNames() const
{
    return {
        {FileNameRole, "fileName"},
        {NameRole, "name"},
        {LabelRole, "label"},
        {PathRole, "path"},
        {KindRole, "kind"},
        {MimeTypeRole, "mimeType"},
        {SizeRole, "size"},
        {ModifiedRole, "modified"},
        {ChangedRole, "changed"},
        {IsSymlinkRole, "isSymlink"},
        {LinkTargetRole, "linkTarget"},
        {IsDanglingRole, "isDangling"},
        {IsHiddenRole, "isHidden"},
        {AppNameRole, "appName"},
        {IconRole, "icon"},
        {UrlRole, "url"},
        {MayLaunchRole, "mayLaunch"},
        {IsSystemAppRole, "isSystemApp"},
        {NameIsUtf8Role, "nameIsUtf8"},
        {AppIdsRole, "appIds"},
        {FileIdRole, "fileId"},
    };
}

} // namespace PhosphorServiceFiles
