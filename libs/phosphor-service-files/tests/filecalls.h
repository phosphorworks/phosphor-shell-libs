// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayList>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

#include <sys/stat.h>

/// Fakes of the calls of the C library that change a folder. The library under
/// test calls them in place of the real ones. Thus a test can act as another
/// program between two calls, or as a disk that refuses a call.
///
/// They see only the calls of other threads than the main thread, and not the
/// calls of the hook itself. A test sets them while no action runs.
namespace FileCalls {

struct Call
{
    /// Such as "renameat2".
    QByteArray function;
    /// The name that the call reads or removes. Empty when it has none.
    QByteArray from;
    /// The name that the call makes. Empty when it has none.
    QByteArray to;
    /// The flags of statx() and openat(), else 0.
    int flags = 0;
    /// The path of the open folder of `from`, or that of the file of a call that
    /// has only a descriptor: write(), pread(), pwrite(), copy_file_range() (the
    /// target), ioctl(FICLONE) (the target), fchmod(), fsync(), ftruncate(),
    /// sync_file_range(), fcntl(F_DUPFD_CLOEXEC) and close() of a file.
    /// Empty when the path is too long.
    QByteArray folder;
};

/// Runs before each call. An `errno` value makes the call fail, and 0 lets it
/// go on.
using Hook = std::function<int(const Call&)>;

/// Call it in the main thread.
void setHook(Hook hook);

/// The disk ignores the case of ASCII letters, and it keeps the case of a name.
void setIgnoresCase(bool ignores);

/// Each entry has the same inode, as when a disk gives the inode of a removed
/// file to the next new one.
void setSameInode(bool isSame);

/// fsync() and sync_file_range() do not wait for the disk. For a test with so many calls that a real
/// disk makes it slow. The hook still gets each call.
void setSkipsSync(bool skips);

/// Changes what statx() tells about the file at a path. The path is of the entry
/// itself, also for an open file.
using Stat = std::function<void(const QByteArray& path, struct statx& info)>;
void setStat(Stat change);

/// The id of a file as the library sees it, with the fakes above and with no call of the
/// hook. Call it in the main thread.
[[nodiscard]] QString idAt(const QByteArray& path);
[[nodiscard]] QStringList idsIn(const QByteArray& folder, const QByteArrayList& names);
/// Makes statx() of an open file fail. It gets the path and the flags of the call, and gives an
/// `errno` value or 0.
void setStatError(std::function<int(const QByteArray& path, int flags)> error);

/// Each disk is of this kind for fstatfs(), such as NFS_SUPER_MAGIC. 0 gives the real kind. With `folder`, only this
/// folder has the kind.
void setDiskKind(long kind, const QByteArray& folder = {});

/// The disk does each renameat2(), and then it can report an error, as a disk that loses the
/// answer of its server. Gives an `errno` value or 0. It gets only the renames that were done.
void setRenameFault(Hook fault);

/// This process has a descriptor of the file at a path. Another link of the file does
/// not count.
[[nodiscard]] bool isOpen(const QByteArray& path);

/// From the time that `isNow` is true, the disk forgets the number of a file when nobody
/// has it open: statx() gives another one from then on, also after a new open. It holds
/// for the paths with this end. It takes the place of setStat().
void setForgets(const QByteArray& end, const std::atomic<bool>& isNow);

/// Folders that act as disks: each has its own device and its own number of the
/// mount, and no file moves from one to another.
struct Disk
{
    QByteArray top;
    quint64 mount = 0;
    /// As a subvolume of btrfs: another device on the same mount. A rename to a name
    /// that is taken then gives EEXIST, and not EXDEV.
    bool isSubvolume = false;
};
void setDisks(QList<Disk> disks);

/// The user has no right to write into this folder. A mode is not enough for that,
/// because root has each right.
void setLockedFolder(const QByteArray& path);

/// The user of the program, for geteuid().
void setUser(uid_t user);

/// Ends each fake. Call it while no thread of the library works, or use end().
void reset();

/// A thread of the library is there, also one that is new and has no name yet.
[[nodiscard]] bool isBusy();
/// Waits until each thread of the library has ended, also one that its owner
/// left alone. Nothing uses the hook after that. False after a minute.
[[nodiscard]] bool waitForThreads();

/// For the end of a test: waits for the threads, and then ends each fake.
void end();

/// For a hook: waits until the main thread waits too. The main thread sets
/// `isEnding` just before it ends the owner of the worker or the program. So
/// the work goes on only after the library has told the worker to stop.
void waitUntilMainWaits(const std::atomic<bool>& isEnding);

/// Waits until the next change on the disk gets a later time than the last change of `entry`. The
/// clock of a disk makes steps, and a change in the same step looks like no change. It makes a
/// small file in `folder` again and again, which must be on the disk of `entry`. It follows a link.
/// False with a warning after 10 s, as for an entry with a time in the future. Also for a hook.
[[nodiscard]] bool waitForALaterTime(const QByteArray& folder, const QByteArray& entry);

/// Returns when the thread with this name has nothing to do. The event loop of the
/// caller does not run.
void waitUntilThreadWaits(const QByteArray& name);
/// A thread with this name is there.
[[nodiscard]] bool hasThread(const QByteArray& name);

} // namespace FileCalls
