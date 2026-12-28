// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QTemporaryDir>

#include <optional>

/// Keeps a test of file actions away from the files of the user.
///
/// Make one in `main()`, before the application object. It makes a temporary
/// folder and points `HOME`, each `XDG_*_HOME`, `XDG_RUNTIME_DIR` and the
/// desktop folder (`user-dirs.dirs`) into it. The trash follows
/// `XDG_DATA_HOME`. `PHOSPHOR_SERVICE_FILES_TEST_ROOT` tells the library the
/// folder: it then ends the program before it opens a trash outside of it, and
/// it sees only the disks of `setDisks()`. The address of the session bus leads to a socket that does
/// not exist, Qt has no screen, and the variables of the display are gone. It works on top of the test isolation of
/// CTest, and also when a developer starts the test by hand.
///
/// `checkEnvironment()` ends the program with SIGABRT when one of these paths
/// leads out of the folder. Call it before each test function. `check()` does
/// the same for one path. Call it before a test writes, moves or deletes.
class FileTestGuard
{
public:
    FileTestGuard();
    ~FileTestGuard();
    Q_DISABLE_COPY_MOVE(FileTestGuard)

    /// The temporary folder, with no symlink in the path.
    [[nodiscard]] QString root() const;
    [[nodiscard]] QString home() const;
    /// `home()/Desktop`, the desktop folder that the guard sets.
    [[nodiscard]] QString desktop() const;
    [[nodiscard]] QString trash() const;

    /// A disk that the library sees in a test. It sees no other one, and none
    /// before this call.
    struct Disk
    {
        /// The folder that plays the top of the disk. It must be in `root()`.
        QString top;
        quint64 mount = 0;
        QByteArray type = "ext4";
    };
    void setDisks(const QList<Disk>& disks) const;
    /// Removes the trash of the home with all that is in it.
    void removeTrash() const;

    /// Writes `XDG_DESKTOP_DIR="<value>"` into `user-dirs.dirs`. Without a
    /// value, it removes the file.
    void setDesktopValue(const std::optional<QByteArray>& value) const;
    /// Removes the desktop folder with all that is in it, makes an empty one
    /// and sets it again.
    void resetDesktop() const;

    /// True when the path is in the folder after each symlink is resolved,
    /// also a link with no target. A path that does not exist yet counts by the
    /// folder that will hold it.
    [[nodiscard]] bool contains(const QString& path) const;
    void check(const QString& path) const;
    void checkEnvironment() const;

private:
    QTemporaryDir m_folder;
    QString m_root;
};
