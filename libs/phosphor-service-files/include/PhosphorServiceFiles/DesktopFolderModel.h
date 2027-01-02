// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QAbstractListModel>
#include <QByteArrayList>
#include <QCollator>
#include <QStringList>

#include <memory>
#include <vector>

namespace PhosphorServiceFiles {

class FolderScanner;

/// The entries of the desktop folder of the user (`XDG_DESKTOP_DIR`).
///
/// The model starts to read when it is made, and it follows the changes of
/// other programs. A thread of its own does all work in the folder, so a slow
/// disk does not stop the interface. The thread joins changes that come
/// together.
///
/// A change gives fine row signals. The model never resets, so a view keeps
/// its selection and its focus. A new order of many rows gives
/// `layoutChanged`. A rename is a remove and an insert.
///
/// A slot can change a property or call `refresh()` during a row signal. The
/// rows then follow after the present change.
///
/// When the state is not `Ready`, the model is empty and `reason` tells why.
/// It fills when the folder comes back, or when `user-dirs.dirs` names another
/// one.
///
/// The model does not see a change of the target of a link outside of the
/// folder, or a mount over the folder. `refresh()` reads such a change.
class PHOSPHORSERVICEFILES_EXPORT DesktopFolderModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DesktopFolderModel)
    /// The path of the desktop folder, also when the folder is missing.
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(PhosphorServiceFiles::FolderState state READ state NOTIFY stateChanged)
    /// Why the state is not `Ready`, in English, for a log or for IPC. It is
    /// not a text for the user.
    Q_PROPERTY(QString reason READ reason NOTIFY stateChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(PhosphorServiceFiles::SortKey sortKey READ sortKey WRITE setSortKey NOTIFY sortKeyChanged)
    /// Reverses the sort key. Folders stay first with `foldersFirst`, and
    /// entries that are equal stay in the order of their names.
    Q_PROPERTY(bool sortReversed READ sortReversed WRITE setSortReversed NOTIFY sortReversedChanged)
    Q_PROPERTY(bool foldersFirst READ foldersFirst WRITE setFoldersFirst NOTIFY foldersFirstChanged)
    /// Shows hidden files and backup files too. False by default.
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    /// The file with the approvals of the user (`AppLinks::approvalStore`). The
    /// model reads it for `mayLaunch`, and follows its changes. Empty by
    /// default, and then no app link has an approval.
    Q_PROPERTY(QString approvalStore READ approvalStore WRITE setApprovalStore NOTIFY approvalStoreChanged)
    /// The installed apps that have a link in the rows, sorted and each one once
    /// (`FileEntry::appIds`). The model reads the installed apps again only with
    /// the folder. So call `refresh()` when the list of the apps changes.
    Q_PROPERTY(QStringList appIds READ appIds NOTIFY appIdsChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        LabelRole,
        PathRole,
        KindRole,
        MimeTypeRole,
        SizeRole,
        ModifiedRole,
        IsSymlinkRole,
        LinkTargetRole,
        IsDanglingRole,
        IsHiddenRole,
        AppNameRole,
        IconRole,
        UrlRole,
        MayLaunchRole,
        NameIsUtf8Role,
        /// The exact bytes, for `FileActions`. In QML, it is an `ArrayBuffer`.
        FileNameRole,
        AppIdsRole,
        /// Which file the row shows, as text, for `FileActions`. A file that a program
        /// saves with a new one in its place has a new id as soon as the model has read
        /// the folder. Give it to an action as it is. It is empty when the system tells
        /// nothing about the entry.
        FileIdRole,
        /// `FileEntry::changed`.
        ChangedRole,
        /// `FileEntry::isSystemApp`.
        IsSystemAppRole,
    };
    Q_ENUM(Roles)

    explicit DesktopFolderModel(QObject* parent = nullptr);
    ~DesktopFolderModel() override;

    [[nodiscard]] QString folder() const;
    [[nodiscard]] FolderState state() const;
    [[nodiscard]] QString reason() const;

    [[nodiscard]] SortKey sortKey() const;
    void setSortKey(SortKey key);
    [[nodiscard]] bool sortReversed() const;
    void setSortReversed(bool reversed);
    [[nodiscard]] bool foldersFirst() const;
    void setFoldersFirst(bool first);
    [[nodiscard]] bool showHidden() const;
    void setShowHidden(bool show);
    [[nodiscard]] QString approvalStore() const;
    void setApprovalStore(const QString& path);

    /// The data of the rows, in their order. Valid until the next signal of
    /// the model.
    [[nodiscard]] const std::vector<FileEntry>& entries() const;
    /// The row of the file with this name, or -1.
    Q_INVOKABLE [[nodiscard]] int rowOf(const QByteArray& fileName) const;

    [[nodiscard]] QStringList appIds() const;
    /// The links to this app in the rows, for
    /// `FileActions::moveAppLinksToTrash()`.
    Q_INVOKABLE [[nodiscard]] QByteArrayList fileNamesOfApp(const QString& appId) const;

    /// Reads the path of the folder and the folder again.
    Q_INVOKABLE void refresh();
    /// Makes the folder, with the folders above it, while the state is `Missing`. The thread of the model does it, so
    /// the call returns at once. The state changes when the folder is there. When it cannot be made, the state stays
    /// and the log tells it.
    Q_INVOKABLE void makeFolder();

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void folderChanged();
    void stateChanged();
    void countChanged();
    void sortKeyChanged();
    void sortReversedChanged();
    void foldersFirstChanged();
    void showHiddenChanged();
    void approvalStoreChanged();
    void appIdsChanged();

private:
    /// The work on the rows, the larger one last. `Sync` sorts too.
    enum class Update : quint8 {
        None,
        Sort,
        Sync,
    };

    void takeResult();
    void updateAppIds();
    void updateRows(Update update);
    void syncRows();
    void sortRows();
    void addRows(std::vector<FileEntry> added);

    std::unique_ptr<FolderScanner> m_scanner;
    /// Each entry of the last scan, hidden ones too, in the order of the scan.
    std::shared_ptr<const std::vector<FileEntry>> m_all = std::make_shared<const std::vector<FileEntry>>();
    /// The rows.
    std::vector<FileEntry> m_rows;
    QCollator m_collator;
    QString m_folder;
    QString m_reason;
    QString m_approvalStore;
    QStringList m_appIds;
    FolderState m_state = FolderState::Loading;
    SortKey m_sortKey = SortKey::Name;
    bool m_sortReversed = false;
    bool m_foldersFirst = true;
    bool m_showHidden = false;
    bool m_isUpdating = false;
    Update m_pendingUpdate = Update::None;
};

} // namespace PhosphorServiceFiles
