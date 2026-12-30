// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "filecalls.h"
#include "trashtest.h"

#include <QObject>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <atomic>
#include <cerrno>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/// What the tests of the move share.
namespace TransferTest {

using List = QByteArrayList;

inline constexpr int kTimeoutMs = 60000;

/// The folder that the files come from.
inline QByteArray from(const QByteArray& name = {})
{
    return TrashTest::root() + "/source" + (name.isEmpty() ? "" : "/") + name;
}

inline QByteArray at(const QByteArray& name)
{
    return TrashTest::desktop() + '/' + name;
}

/// The id of an entry of the desktop folder, as the model gives it.
inline QString idOf(const QByteArray& name)
{
    return FileCalls::idAt(TrashTest::desktop() + '/' + name);
}

inline QStringList idsOf(const QByteArrayList& names)
{
    return FileCalls::idsIn(TrashTest::desktop(), names);
}

inline QByteArray trashed(const QByteArray& name)
{
    return TrashTest::trash() + "/files/" + name;
}

inline List pathsOf(const List& names)
{
    List paths;
    for (const QByteArray& name : names) {
        paths.append(from(name));
    }
    return paths;
}

inline struct stat statOf(const QByteArray& path)
{
    struct stat info{};
    ::lstat(path.constData(), &info);
    return info;
}

inline bool setTime(const QByteArray& path, time_t seconds)
{
    const timespec times[2] = {{0, UTIME_OMIT}, {seconds, 0}};
    return ::utimensat(AT_FDCWD, path.constData(), times, AT_SYMLINK_NOFOLLOW) == 0;
}

/// Another program saves a file with a new one in its place.
inline bool putAnother(const QByteArray& path, const QByteArray& content)
{
    return TrashTest::put(path + ".new", content)
        && ::rename(QByteArray(path + ".new").constData(), path.constData()) == 0;
}

inline bool isHidden(const QByteArray& name)
{
    return name.startsWith(".phosphor-");
}

/// Another program replaces the hidden file that tries the rename, just before
/// that rename. `before` is how many such renames go on first.
struct ReplacedTestFile
{
    QByteArray folder;
    QByteArray name;

    void watch(int before, int error)
    {
        FileCalls::setHook([this, before, error](const FileCalls::Call& call) mutable {
            if (call.function != "renameat2" || !isHidden(call.from) || !isHidden(call.to) || !name.isEmpty()
                || before-- > 0) {
                return 0;
            }
            folder = call.folder;
            name = call.from;
            putAnother(folder + '/' + name, "precious");
            return error;
        });
    }
    [[nodiscard]] bool isThere() const
    {
        return !name.isEmpty() && TrashTest::content(folder + '/' + name) == "precious";
    }
};

/// Calls start through the event loop of this thread, so the loop must run.
inline bool waitFor(QSemaphore& semaphore)
{
    return QTest::qWaitFor(
        [&semaphore] {
            return semaphore.tryAcquire();
        },
        kTimeoutMs);
}

/// Holds the worker at the first call that fits, until `goOn`.
struct Gate
{
    QSemaphore reached;
    QSemaphore goOn;

    void hold(const std::function<bool(const FileCalls::Call&)>& fits)
    {
        FileCalls::setHook([this, fits, isDone = false](const FileCalls::Call& call) mutable {
            if (!isDone && fits(call)) {
                isDone = true;
                reached.release();
                goOn.acquire();
            }
            return 0;
        });
    }
};

/// The actions with the questions that came.
struct Session
{
    TrashTest::Actions actions;
    QSignalSpy conflicts{&*actions, &PhosphorServiceFiles::FileActions::conflict};

    PhosphorServiceFiles::FileActions* operator->() const
    {
        return &*actions;
    }
    /// The next question, or one with the number 0 when none comes before the end
    /// of the call.
    PhosphorServiceFiles::FileConflict conflict(quint64 id)
    {
        return next<PhosphorServiceFiles::FileConflict>(conflicts, id);
    }

private:
    template<typename Question>
    Question next(QSignalSpy& spy, quint64 id)
    {
        const bool isThere = QTest::qWaitFor(
            [&] {
                return !spy.isEmpty() || actions.hasEnded(id);
            },
            kTimeoutMs);
        return isThere && !spy.isEmpty() ? spy.takeFirst().at(0).template value<Question>() : Question{};
    }
};

} // namespace TransferTest

/// The action ends with this error. `result` can be a call, which runs once.
#define ENDS(result, expected)                                                                                         \
    do {                                                                                                               \
        const PhosphorServiceFiles::FileActionResult r = result;                                                       \
        QVERIFY2(r.error == PhosphorServiceFiles::FileActionError::expected,                                           \
                 qPrintable(QStringLiteral("%1: %2").arg(int(r.error)).arg(r.reason)));                                \
    } while (false)
