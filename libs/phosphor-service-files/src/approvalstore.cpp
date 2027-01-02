// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "approvalstore.h"

#include "filecontent.h"
#include "nametext.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>

#include <cerrno>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

constexpr int kVersion = 1;
constexpr qint64 kMaxStoreBytes = 1024 * 1024;
constexpr int kLockWaitMs = 2000;
constexpr int kLockStepMs = 10;

constexpr QLatin1String kVersionKey("version");
constexpr QLatin1String kDigestsKey("sha256");

std::unexpected<StoreProblem> problem(const QString& path, const QString& what, int error = 0)
{
    return std::unexpected(
        StoreProblem{.error = error, .reason = QStringLiteral("The store of the allowed apps %1 %2").arg(path, what)});
}

/// Waits for the lock of the store, and holds it while the result lives. The
/// lock is a file of its own, because each save replaces the store.
std::expected<Descriptor, int> lockStore(const QString& path)
{
    const QByteArray name = QFile::encodeName(path) + ".lock";
    Descriptor lock(::open(name.constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!lock.isValid()) {
        return std::unexpected(errno);
    }
    const QDeadlineTimer deadline(kLockWaitMs);
    while (::flock(lock.get(), LOCK_EX | LOCK_NB) != 0) {
        const int error = errno;
        if ((error != EWOULDBLOCK && error != EINTR) || deadline.hasExpired()) {
            return std::unexpected(error);
        }
        QThread::msleep(kLockStepMs);
    }
    return lock;
}

/// Why the folder cannot be made. `error` is the number that Qt left. It can come from a later look at the folder, and
/// then it says only that there is none.
int makeError(const QString& folder, int error)
{
    if (error != ENOENT) {
        return error;
    }
    QString present = folder;
    while (!QFileInfo::exists(present) && present != QDir::rootPath()) {
        present = QFileInfo(present).path();
    }
    return ::access(QFile::encodeName(present).constData(), W_OK | X_OK) == 0 ? error : errno;
}

} // namespace

std::expected<QByteArrayList, StoreProblem> readApprovals(const QString& path)
{
    if (path.isEmpty()) {
        return {};
    }
    if (!QDir::isAbsolutePath(path)) {
        return problem(path, QStringLiteral("has no absolute path"));
    }
    const auto file = openToRead(AT_FDCWD, QFile::encodeName(path));
    if (!file) {
        if (file.error() == ENOENT) {
            return {};
        }
        return problem(path, QLatin1String("cannot be read: ") + errorText(file.error()), file.error());
    }
    // Somebody else could give approvals in it.
    struct stat info{};
    if (::fstat(file->get(), &info) != 0) {
        const int error = errno;
        return problem(path, QLatin1String("cannot be read: ") + errorText(error), error);
    }
    if (info.st_uid != ::geteuid()) {
        return problem(path, QStringLiteral("belongs to another user"));
    }
    if ((info.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
        return problem(path, QStringLiteral("is a file that others can write"));
    }
    const auto content = readContent(*file, kMaxStoreBytes, Limit::Refuse);
    if (!content) {
        return problem(path, QLatin1String("cannot be read: ") + errorText(content.error()), content.error());
    }
    const QJsonDocument document = QJsonDocument::fromJson(*content);
    const QJsonObject root = document.object();
    const QJsonValue version = root.value(kVersionKey);
    if (version.isDouble() && version.toDouble() > kVersion) {
        return problem(path, QStringLiteral("comes from a newer version"));
    }
    const QJsonValue list = root.value(kDigestsKey);
    if (version != QJsonValue(kVersion) || !list.isArray()) {
        return problem(path, QStringLiteral("is damaged"));
    }
    QByteArrayList digests;
    const QJsonArray items = list.toArray();
    for (const QJsonValue& item : items) {
        const QByteArray text = item.toString().toLatin1();
        const QByteArray digest = QByteArray::fromHex(text);
        // fromHex() skips each character that is no digit.
        if (digest.size() != QCryptographicHash::hashLength(QCryptographicHash::Sha256) || digest.toHex() != text) {
            return problem(path, QStringLiteral("is damaged"));
        }
        digests.append(digest);
    }
    return digests;
}

std::expected<void, StoreProblem> changeApproval(const QString& path, const QByteArray& digest, Approval change)
{
    if (!QDir::isAbsolutePath(path)) {
        return problem(path, QStringLiteral("has no absolute path"));
    }
    constexpr QFile::Permissions owner = QFile::ReadOwner | QFile::WriteOwner;
    const QString folder = QFileInfo(path).path();
    errno = 0;
    if (!QDir().mkpath(folder, owner | QFile::ExeOwner)) {
        return problem(path, QStringLiteral("has no folder, and none can be made"), makeError(folder, errno));
    }
    const auto lock = lockStore(path);
    if (!lock) {
        return problem(path, QLatin1String("cannot be locked: ") + errorText(lock.error()), lock.error());
    }
    auto digests = readApprovals(path);
    if (!digests) {
        return std::unexpected(digests.error());
    }
    const QByteArrayList before = *digests;
    digests->removeAll(digest);
    if (change == Approval::Give) {
        // Also one that is there already gets to the end, where the newest is.
        digests->append(digest);
        if (digests->size() > kMaxApprovals) {
            digests->remove(0, digests->size() - kMaxApprovals);
        }
    }
    if (*digests == before) {
        return {};
    }

    QJsonArray items;
    for (const QByteArray& item : std::as_const(*digests)) {
        items.append(QString::fromLatin1(item.toHex()));
    }
    const QByteArray content =
        QJsonDocument(QJsonObject{{kVersionKey, kVersion}, {kDigestsKey, items}}).toJson(QJsonDocument::Indented);
    // QSaveFile looks at all rights, and the last one hides this number.
    if (::access(QFile::encodeName(path).constData(), W_OK) != 0 && errno != ENOENT) {
        const int error = errno;
        return problem(path, QLatin1String("cannot be written: ") + errorText(error), error);
    }
    QSaveFile file(path);
    // The right comes before the content. commit() tells about a write that
    // failed. Qt gives only a text, so the number comes from the call that failed last.
    errno = 0;
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(owner) || file.write(content) != content.size()
        || !file.commit()) {
        const int error = errno;
        return problem(path, QLatin1String("cannot be written: ") + file.errorString(), error);
    }
    // Some disks give a file another owner or other rights. Such a store does
    // not count, and the caller must not hear that the app may start.
    if (const auto saved = readApprovals(path); !saved) {
        return std::unexpected(saved.error());
    }
    return {};
}

} // namespace PhosphorServiceFiles
