// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "opentarget.h"

#include "approvalkey.h"
#include "desktopfile.h"
#include "filecontent.h"
#include "filetype.h"
#include "nametext.h"
#include "systemapps.h"

#include <QFile>
#include <QMimeDatabase>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PhosphorServiceFiles {

namespace {

using Error = FileOpener::Error;
using Kind = OpenTarget::Kind;

std::unexpected<OpenProblem> problem(Error error, const QString& reason)
{
    return std::unexpected(OpenProblem{.error = error, .reason = reason});
}

std::unexpected<OpenProblem> systemProblem(int error, const QByteArray& name)
{
    const auto errorOf = [error] {
        switch (error) {
        case ENOENT:
        case ENOTDIR:
        case ELOOP:
            return Error::FileMissing;
        case EACCES:
        case EPERM:
            return Error::NoPermission;
        default:
            return Error::OtherError;
        }
    };
    return problem(errorOf(),
                   QLatin1String("Cannot open ") + quotedName(name) + QLatin1String(": ") + errorText(error));
}

QByteArray lastPart(const QByteArray& path)
{
    return path.sliced(path.lastIndexOf('/') + 1);
}

bool isDesktopType(const QMimeType& type)
{
    return type.inherits(QStringLiteral("application/x-desktop"));
}

/// True when the file can be an app link for some program: by its name, by the
/// name that a link leads to, or by the first group in its content. The MIME
/// database needs less: there, the group can be behind another line. `head` is
/// the start of the content.
std::expected<bool, int> looksLikeAppLink(const QMimeDatabase& types, const Descriptor& file, const QByteArray& name,
                                          const QByteArray& head)
{
    for (const QByteArray& candidate : {name, lastPart(realPath(file))}) {
        if (candidate.toLower().endsWith(".desktop")
            || std::ranges::any_of(types.mimeTypesForFileName(decodeUtf8(candidate)), isDesktopType)) {
            return true;
        }
    }
    if (isDesktopType(types.mimeTypeForData(head)) && hasEntryGroup(head)) {
        return true;
    }
    auto isEntry = startsWithEntryGroup(head);
    if (!isEntry && head.size() == kMimeBytes) {
        // There are only comments up to here.
        if (::lseek(file.get(), 0, SEEK_SET) != 0) {
            return std::unexpected(errno);
        }
        const auto more = readContent(file, kMaxDesktopFileBytes, Limit::Truncate);
        if (!more) {
            return std::unexpected(more.error());
        }
        isEntry = startsWithEntryGroup(*more);
        if (!isEntry && more->size() >= kMaxDesktopFileBytes) {
            return true; // nobody can know, so it must not count as a text
        }
    }
    return isEntry.value_or(false);
}

/// Opens the file or the folder, and tells its type. An app link gives the kind
/// `AppLink`, also one that is damaged.
std::expected<std::pair<Descriptor, OpenTarget>, OpenProblem> examine(int folder, const QByteArray& name,
                                                                      const QByteArray& path)
{
    // The look comes before open(), because the start of some devices is an
    // action of its own.
    struct stat info{};
    if (::fstatat(folder, name.constData(), &info, 0) != 0) {
        return systemProblem(errno, name);
    }
    OpenTarget target{.kind = Kind::Document, .mimeType = typeOfSpecialFile(info.st_mode), .path = path, .address = {}};
    if (S_ISDIR(info.st_mode)) {
        return std::pair(Descriptor(), std::move(target));
    }
    const auto notOpenable = [&name] {
        return problem(Error::NotOpenable, quotedName(name) + QLatin1String(" is no regular file and no folder"));
    };
    if (!S_ISREG(info.st_mode)) {
        return notOpenable();
    }
    auto file = openToRead(folder, name);
    if (!file) {
        return systemProblem(file.error(), name);
    }
    if (::fstat(file->get(), &info) != 0 || !S_ISREG(info.st_mode)) {
        return notOpenable(); // another one took its place
    }
    const QMimeDatabase types;
    const auto head = readContent(*file, kMimeBytes, Limit::Truncate);
    if (!head) {
        return systemProblem(head.error(), name);
    }
    const auto isAppLink = looksLikeAppLink(types, *file, lastPart(path), *head);
    if (!isAppLink) {
        return systemProblem(isAppLink.error(), name);
    }
    if (*isAppLink) {
        target.kind = Kind::AppLink;
        target.mimeType = QStringLiteral("application/x-desktop");
    } else {
        target.mimeType = typeOfContent(types, lastPart(path), *head);
    }
    return std::pair(std::move(*file), std::move(target));
}

std::unexpected<OpenProblem> refusedApp(const QByteArray& name)
{
    return problem(
        Error::RefusedApp,
        quotedName(name)
            + QLatin1String(" can be an app link for other programs, but it is no valid one of this folder"));
}

std::unexpected<OpenProblem> refusedAddress(const QString& text, const char* why)
{
    return problem(Error::RefusedAddress,
                   QStringLiteral("The address \"%1\" is refused: %2").arg(shortText(text), QLatin1String(why)));
}

/// The target of a location link.
std::expected<OpenTarget, OpenProblem> findAddress(const QString& text)
{
    const auto refused = [&text](const char* why) {
        return refusedAddress(text, why);
    };
    if (std::ranges::any_of(text, [](QChar c) {
            return c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line
                || c.category() == QChar::Separator_Paragraph;
        })) {
        return refused("it has a line break or a control character");
    }
    QByteArray path;
    if (text.startsWith(u'/')) {
        path = text.toUtf8();
    } else {
        const QUrl url(text, QUrl::TolerantMode);
        const QString scheme = url.scheme();
        if (!url.isValid() || scheme.isEmpty()) {
            return refused("it is not valid");
        }
        if (scheme != QLatin1String("file")) {
            if ((scheme == QLatin1String("http") || scheme == QLatin1String("https")) && url.host().isEmpty()) {
                return refused("it has no host");
            }
            return OpenTarget{.kind = Kind::Address,
                              .mimeType = QLatin1String("x-scheme-handler/") + scheme,
                              .path = {},
                              .address = QString::fromLatin1(url.toEncoded())};
        }
        if (!url.host().isEmpty() && url.host() != QLatin1String("localhost")) {
            return refused("the file is on another computer");
        }
        // The bytes, because a text cannot hold each file name.
        path = QByteArray::fromPercentEncoding(url.path(QUrl::FullyEncoded).toLatin1());
        if (!path.startsWith('/')) {
            return refused("it is no absolute path");
        }
    }
    if (path.contains('\0')) {
        return refused("it has a NUL character");
    }
    auto found = examine(AT_FDCWD, path, path);
    if (!found) {
        return std::unexpected(std::move(found.error()));
    }
    if (found->second.kind == Kind::AppLink) {
        // No question to the user names this file, so nothing can allow it.
        return refusedApp(path);
    }
    return std::move(found->second);
}

} // namespace

std::expected<OpenTarget, OpenProblem> findOpenTarget(const Descriptor& folder, const QString& folderPath,
                                                      const QByteArray& fileName, const QList<QByteArray>& languages)
{
    if (const auto valid = checkNameOfEntry(fileName); !valid) {
        return std::unexpected(
            OpenProblem{.error = Error::InvalidName,
                        .reason = quotedName(fileName) + QLatin1String(" cannot be the name of a file"),
                        .nameError = valid.error()});
    }
    auto found = examine(folder.get(), fileName, pathOfEntry(folderPath, fileName));
    if (!found) {
        return std::unexpected(std::move(found.error()));
    }
    auto& [file, target] = *found;
    if (target.kind != Kind::AppLink) {
        return std::move(target);
    }
    if (!fileName.endsWith(".desktop")) {
        return refusedApp(fileName);
    }
    if (::lseek(file.get(), 0, SEEK_SET) != 0) {
        return systemProblem(errno, fileName);
    }
    const auto content = readContent(file, kMaxDesktopFileBytes, Limit::Refuse);
    if (!content) {
        return content.error() == EFBIG ? refusedApp(fileName) : systemProblem(content.error(), fileName);
    }
    const auto entry = parseDesktopFile(*content, languages);
    if (!entry) {
        return refusedApp(fileName);
    }
    return entry->type == DesktopFile::Type::Link ? findAddress(entry->url)
                                                  : std::expected<OpenTarget, OpenProblem>(std::move(target));
}

std::expected<ShownEntry, OpenProblem> findShownEntry(const Descriptor& folder, const QString& folderPath,
                                                      const QByteArray& fileName, bool isForOriginal)
{
    if (const auto valid = checkNameOfEntry(fileName); !valid) {
        return std::unexpected(
            OpenProblem{.error = Error::InvalidName,
                        .reason = quotedName(fileName) + QLatin1String(" cannot be the name of a file"),
                        .nameError = valid.error()});
    }
    const QByteArray path = pathOfEntry(folderPath, fileName);
    if (!isForOriginal) {
        struct stat info = {};
        if (::fstatat(folder.get(), fileName.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            return systemProblem(errno, fileName);
        }
        return ShownEntry{.path = path, .folder = QFile::encodeName(folderPath)};
    }
    const std::unique_ptr<char, decltype(&std::free)> original(::realpath(path.constData(), nullptr), &std::free);
    if (!original) {
        return systemProblem(errno, fileName);
    }
    const QByteArray target(original.get());
    return ShownEntry{.path = target, .folder = target.first(std::max<qsizetype>(target.lastIndexOf('/'), 1))};
}

std::expected<OpenTarget, OpenProblem> findAddressTarget(const QString& address)
{
    // findAddress() would look at the file.
    if (address.startsWith(u'/') || QUrl(address, QUrl::TolerantMode).scheme() == QLatin1String("file")) {
        return refusedAddress(address, "it leads to a file of this computer");
    }
    return findAddress(address);
}

} // namespace PhosphorServiceFiles
