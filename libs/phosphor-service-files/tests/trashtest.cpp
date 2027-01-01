// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "trashtest.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QTest>
#include <QTimer>

#include <algorithm>
#include <climits>
#include <filesystem>
#include <tuple>

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

constexpr int kWaitMs = 60000;

const FileTestGuard* s_testGuard = nullptr;

/// The path when its folder is in the folder of the guard.
QByteArray checked(const QByteArray& path)
{
    s_testGuard->check(QFile::decodeName(path.first(qMax(qsizetype(0), path.lastIndexOf('/')))));
    return path;
}

} // namespace

void TrashTest::setGuard(const FileTestGuard* guard)
{
    s_testGuard = guard;
}

QByteArray TrashTest::root()
{
    return QFile::encodeName(s_testGuard->root());
}

QByteArray TrashTest::desktop()
{
    return QFile::encodeName(s_testGuard->desktop());
}

QByteArray TrashTest::trash()
{
    return QFile::encodeName(s_testGuard->trash());
}

bool TrashTest::put(const QByteArray& path, const QByteArray& content)
{
    const int file = ::open(checked(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    const bool ok = file >= 0 && ::write(file, content.constData(), size_t(content.size())) == content.size();
    ::close(file);
    return ok;
}

bool TrashTest::putFolder(const QByteArray& path, mode_t mode)
{
    for (qsizetype i = path.indexOf('/', root().size() + 1); i > 0; i = path.indexOf('/', i + 1)) {
        ::mkdir(checked(path.first(i)).constData(), 0700);
    }
    return ::mkdir(checked(path).constData(), 0700) == 0 && ::chmod(path.constData(), mode) == 0;
}

bool TrashTest::putLink(const QByteArray& path, const QByteArray& target)
{
    return ::symlink(target.constData(), checked(path).constData()) == 0;
}

bool TrashTest::putTrashed(const QByteArray& trash, const QByteArray& name, const QByteArray& content)
{
    putFolder(trash + "/files");
    putFolder(trash + "/info");
    return put(trash + "/files/" + name, content)
        && put(trash + "/info/" + name + ".trashinfo",
               "[Trash Info]\nPath=/old/" + name + "\nDeletionDate=2026-01-02T03:04:05\n");
}

void TrashTest::clear(const QByteArray& path)
{
    checked(path);
    if (S_ISDIR(modeOf(path))) {
        ::chmod(path.constData(), 0700);
        for (const QByteArray& name : names(path)) {
            clear(path + '/' + name);
        }
    }
    std::error_code error;
    std::filesystem::remove(path.toStdString(), error);
}

QByteArray TrashTest::content(const QByteArray& path)
{
    const int file = ::open(checked(path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    QByteArray part(128 * 1024, Qt::Uninitialized);
    QByteArray text;
    ssize_t length = 0;
    while ((length = ::read(file, part.data(), size_t(part.size()))) > 0) {
        text.append(part.constData(), length);
    }
    ::close(file);
    return length < 0 ? QByteArray("(no file)") : text;
}

QByteArray TrashTest::linkText(const QByteArray& path)
{
    QByteArray text(PATH_MAX, Qt::Uninitialized);
    text.truncate(qMax(ssize_t(0), ::readlink(path.constData(), text.data(), size_t(text.size()))));
    return text;
}

mode_t TrashTest::modeOf(const QByteArray& path)
{
    struct stat info{};
    return ::lstat(path.constData(), &info) == 0 ? info.st_mode : 0;
}

bool TrashTest::exists(const QByteArray& path)
{
    return modeOf(path) != 0;
}

QByteArrayList TrashTest::names(const QByteArray& folder)
{
    QByteArrayList list;
    DIR* const listing = ::opendir(folder.constData());
    while (const dirent* const item = listing ? ::readdir(listing) : nullptr) {
        if (qstrcmp(item->d_name, ".") != 0 && qstrcmp(item->d_name, "..") != 0) {
            list.append(item->d_name);
        }
    }
    if (listing) {
        ::closedir(listing);
    }
    std::ranges::sort(list);
    return list;
}

QByteArrayList TrashTest::entriesWithNoInfo(const QByteArray& trash)
{
    QByteArrayList list = names(trash + "/files");
    list.removeIf([&](const QByteArray& name) {
        return exists(trash + "/info/" + name + ".trashinfo");
    });
    return list;
}

QByteArrayList TrashTest::descriptors()
{
    QByteArrayList list;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator("/proc/self/fd")) {
        list.append(QByteArray::fromStdString(entry.path().filename().string()));
    }
    return list;
}

TrashTest::Actions::Actions()
    : m_actions(std::make_unique<FileActions>())
{
    connect(m_actions.get(), &FileActions::finished, this, [this](const FileActionResult& result) {
        m_results.append(result);
    });
    m_actions->setFolder(s_testGuard->desktop());
}

bool TrashTest::Actions::hasEnded(quint64 id) const
{
    return std::ranges::contains(m_results, id, &FileActionResult::id);
}

FileActionResult TrashTest::Actions::wait(quint64 id) const
{
    // `qWaitFor()` sleeps between two looks. Here the end of the action wakes the loop at once,
    // and the timer lets it look at the time.
    QTimer timer;
    timer.start(100);
    const QDeadlineTimer deadline(kWaitMs);
    while (!hasEnded(id) && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }
    if (!hasEnded(id)) {
        FileActionResult none;
        none.error = FileActionError::OtherError;
        none.reason = QStringLiteral("no result");
        return none;
    }
    return *std::ranges::find(m_results, id, &FileActionResult::id);
}

quint64 TrashTest::Actions::startEmpty() const
{
    const quint64 list = m_actions->listTrash();
    std::ignore = wait(list);
    return m_actions->emptyTrash(list);
}

FileActionResult TrashTest::Actions::empty() const
{
    return wait(startEmpty());
}

void TrashTest::Actions::end()
{
    m_actions.reset();
}
