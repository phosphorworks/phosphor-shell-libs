// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceFiles/FileActions.h>
#include <PhosphorServiceFiles/FileEntry.h>
#include <PhosphorServiceFiles/phosphorservicefiles_export.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <memory>

namespace PhosphorServiceFiles {

/// What `FileClipboard::paste()` did.
struct PHOSPHORSERVICEFILES_EXPORT FilePaste
{
    Q_GADGET
    Q_PROPERTY(quint64 id MEMBER id)
    Q_PROPERTY(PhosphorServiceFiles::FilePasteError error MEMBER error)
    Q_PROPERTY(bool isMove MEMBER isMove)
    Q_PROPERTY(QByteArrayList entries MEMBER entries)

public:
    /// The id of the copy or the move of `actions`. 0 when nothing started. That is no
    /// error after a cut of `actions` with a paste into the same folder.
    quint64 id = 0;
    FilePasteError error = FilePasteError::NoError;
    /// The paste moves the files. Else it copies them.
    bool isMove = false;
    /// The files of this copy or move: their paths, or their names when `pasteInto()` takes files
    /// of the desktop itself. Empty when nothing started.
    QByteArrayList entries = {};

    [[nodiscard]] bool operator==(const FilePaste&) const = default;
};

/// Cut, copy and paste of files for one `FileActions`.
///
/// It touches no clipboard. The app gives it each new content with `setContents()`,
/// and gives the contents of `offered()` to the clipboard. A paste is a copy or a
/// move of `actions`, with its questions and its results.
///
/// A cut works once. After its paste, only the files that stayed can be pasted
/// again: `canPaste` is false until the clipboard has another content or files
/// stayed.
class PHOSPHORSERVICEFILES_EXPORT FileClipboard : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FileClipboard)
    Q_PROPERTY(PhosphorServiceFiles::FileActions* actions READ actions WRITE setActions NOTIFY actionsChanged)
    /// `paste()` and `pasteInto()` have something to do.
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY changed)
    /// The files of the last `cut()` that wait for a paste, and their ids in the same
    /// order.
    Q_PROPERTY(QByteArrayList cutNames READ cutNames NOTIFY changed)
    Q_PROPERTY(QStringList cutIds READ cutIds NOTIFY changed)

public:
    explicit FileClipboard(QObject* parent = nullptr);
    ~FileClipboard() override;

    [[nodiscard]] FileActions* actions() const;
    void setActions(FileActions* actions);
    [[nodiscard]] bool canPaste() const;
    [[nodiscard]] QByteArrayList cutNames() const;
    [[nodiscard]] QStringList cutIds() const;

    /// The formats that `setContents()` needs.
    Q_INVOKABLE [[nodiscard]] static QStringList formats();
    /// The clipboard has a new content. The first `number` is 1 or more. Each content has a
    /// larger one, also when the same files come again, and a smaller one is old and does
    /// nothing. Call it with no contents as soon as the old content is gone, and then with
    /// the contents and the same number. More calls with this number do nothing. After
    /// `offered()`, only a larger number counts.
    Q_INVOKABLE void setContents(quint64 number, const QVariantMap& contents);

    /// Offers entries of the folder of `actions`. The names and the ids are the roles
    /// `fileName` and `fileId`. False when nothing can be offered. A cut changes no
    /// file. It counts when its contents come back with `setContents()`.
    Q_INVOKABLE bool cut(const QByteArrayList& fileNames, const QStringList& fileIds);
    Q_INVOKABLE bool copy(const QByteArrayList& fileNames);

    /// Pastes into the folder of `actions`.
    Q_INVOKABLE PhosphorServiceFiles::FilePaste paste();
    /// Pastes into a folder icon of the folder of `actions`. The name and the id are as in
    /// `FileActions::copyInto()`.
    Q_INVOKABLE PhosphorServiceFiles::FilePaste pasteInto(const QByteArray& folderName, const QString& folderId);

Q_SIGNALS:
    void actionsChanged();
    void changed();
    /// After `cut()` and `copy()`, the clipboard must get these contents. With `isUpdate`,
    /// they replace only the contents of the last signal. When the clipboard has another
    /// content by now, that one must stay. Empty contents take the last ones away.
    void offered(const QVariantMap& contents, bool isUpdate);

private:
    struct State;

    void follow(const FileActionResult& result);
    void dropCut(const FileActionResult& result);
    bool dropTaken(const QSet<QByteArray>& gone);
    void checkFolder();
    void offer(bool isUpdate);
    void offerAgain();
    bool take(const QByteArrayList& fileNames, const QStringList& fileIds, bool isCut);
    [[nodiscard]] FilePaste used(quint64 id, const QByteArrayList& entries);

    std::unique_ptr<State> d;
};

} // namespace PhosphorServiceFiles
