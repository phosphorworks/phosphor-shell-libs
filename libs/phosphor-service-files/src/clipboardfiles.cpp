// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/ClipboardFiles.h>

#include <QList>
#include <QSet>
#include <QtAlgorithms>

#include <algorithm>
#include <optional>

#include <limits.h>

namespace PhosphorServiceFiles {

namespace {

using namespace Qt::StringLiterals;

/// Of GNOME, Xfce and LXQt: "cut" or "copy", and then one URI in each line.
constexpr auto kGnomeFormat = "x-special/gnome-copied-files"_L1;
/// Of RFC 2483. It does not tell a cut.
constexpr auto kUriFormat = "text/uri-list"_L1;
/// Of KDE, beside the URIs: a cut begins with "1".
constexpr auto kKdeFormat = "application/x-kde-cutselection"_L1;

int hexValue(char digit)
{
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }
    const char low = char(digit | 0x20);
    return low >= 'a' && low <= 'f' ? low - 'a' + 10 : -1;
}

/// Refuses each "%" that is no escape, and an escaped "/". `cleanPath()` refuses a NUL.
std::optional<QByteArray> decoded(QByteArrayView text)
{
    QByteArray bytes;
    bytes.reserve(text.size());
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char letter = text[i];
        if (letter != '%') {
            // An escape is needed for these, so nobody knows what they mean here.
            if (uchar(letter) < 0x20 || letter == 0x7F || letter == '?' || letter == '#') {
                return std::nullopt;
            }
            bytes.append(letter);
            continue;
        }
        if (i + 2 >= text.size()) {
            return std::nullopt;
        }
        const int high = hexValue(text[i + 1]);
        const int low = hexValue(text[i + 2]);
        const int value = high * 16 + low;
        if (high < 0 || low < 0 || value == '/') {
            return std::nullopt;
        }
        bytes.append(char(value));
        i += 2;
    }
    return bytes;
}

/// The path with one "/" between its parts. Nothing for the root, a relative path, and
/// a path with "." or "..".
std::optional<QByteArray> cleanPath(const QByteArray& path)
{
    if (!path.startsWith('/') || path.contains('\0')) {
        return std::nullopt;
    }
    QByteArray clean;
    clean.reserve(path.size());
    for (qsizetype from = 0; from < path.size() && clean.size() < PATH_MAX;) {
        const qsizetype slash = path.indexOf('/', from);
        const qsizetype end = slash < 0 ? path.size() : slash;
        const QByteArrayView part = QByteArrayView(path).sliced(from, end - from);
        from = end + 1;
        if (part.isEmpty()) {
            continue;
        }
        if (part == "." || part == ".." || part.size() > NAME_MAX) {
            return std::nullopt;
        }
        clean.append('/').append(part);
    }
    return !clean.isEmpty() && clean.size() < PATH_MAX ? std::optional(clean) : std::nullopt;
}

std::expected<QByteArray, FilePasteError> pathOf(QByteArrayView uri)
{
    const qsizetype colon = uri.indexOf(':');
    if (colon <= 0) {
        return std::unexpected(FilePasteError::InvalidList);
    }
    if (uri.first(colon).compare("file", Qt::CaseInsensitive) != 0) {
        return std::unexpected(FilePasteError::NotLocal);
    }
    QByteArrayView path = uri.sliced(colon + 1);
    if (path.startsWith("//")) {
        path = path.sliced(2);
        const qsizetype slash = path.indexOf('/');
        const QByteArrayView host = path.first(slash < 0 ? path.size() : slash);
        if (!host.isEmpty() && host.compare("localhost", Qt::CaseInsensitive) != 0) {
            return std::unexpected(FilePasteError::NotLocal);
        }
        path = path.sliced(host.size());
    }
    const auto bytes = decoded(path);
    auto clean = bytes ? cleanPath(*bytes) : std::nullopt;
    return clean ? std::expected<QByteArray, FilePasteError>(*std::move(clean))
                 : std::unexpected(FilePasteError::InvalidList);
}

using Paths = std::expected<QByteArrayList, FilePasteError>;

/// The lines end with LF or CRLF. Empty ones do not count.
Paths pathsOf(const QByteArray& text, bool hasComments)
{
    QByteArrayList paths;
    QSet<QByteArray> known;
    for (qsizetype from = 0; from < text.size();) {
        const qsizetype end = text.indexOf('\n', from);
        QByteArrayView line = QByteArrayView(text).sliced(from, (end < 0 ? text.size() : end) - from);
        from = end < 0 ? text.size() : end + 1;
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        if (line.isEmpty() || (hasComments && line.startsWith('#'))) {
            continue;
        }
        auto path = pathOf(line);
        if (!path) {
            return std::unexpected(path.error());
        }
        if (known.contains(*path)) {
            continue;
        }
        if (paths.size() == kMaxClipboardFiles) {
            return std::unexpected(FilePasteError::TooLarge);
        }
        known.insert(*path);
        paths.append(*std::move(path));
    }
    return paths;
}

QByteArray uriOf(const QByteArray& path)
{
    // Each byte that a program could read in another way has an escape.
    return "file://" + path.toPercentEncoding("/");
}

} // namespace

QStringList clipboardFileFormats()
{
    return {kGnomeFormat, kUriFormat, kKdeFormat};
}

std::expected<ClipboardFiles, FilePasteError> readClipboardFiles(const ClipboardContents& contents)
{
    const QByteArray gnome = contents.value(kGnomeFormat);
    const QByteArray uris = contents.value(kUriFormat);
    const QByteArray kde = contents.value(kKdeFormat);
    if (std::max({gnome.size(), uris.size(), kde.size()}) > kMaxClipboardBytes) {
        return std::unexpected(FilePasteError::TooLarge);
    }
    const Paths listed = pathsOf(uris, true);
    if (!listed) {
        return std::unexpected(listed.error());
    }
    ClipboardFiles files{*listed, kde.startsWith('1')};
    if (!gnome.isEmpty()) {
        const qsizetype end = gnome.indexOf('\n');
        const QByteArray word = (end < 0 ? gnome : gnome.first(end)).trimmed();
        const bool isCut = word == "cut";
        if (!isCut && word != "copy") {
            return std::unexpected(FilePasteError::InvalidList);
        }
        const Paths special = pathsOf(end < 0 ? QByteArray() : gnome.sliced(end + 1), false);
        if (!special) {
            return std::unexpected(special.error());
        }
        const bool isSame = listed->isEmpty()
            || QSet<QByteArray>(listed->cbegin(), listed->cend())
                == QSet<QByteArray>(special->cbegin(), special->cend());
        files = {*special, isCut && isSame && (kde.isEmpty() || kde.startsWith('1'))};
    }
    if (files.paths.isEmpty()) {
        return std::unexpected(FilePasteError::NoFiles);
    }
    return files;
}

ClipboardContents writeClipboardFiles(const ClipboardFiles& files)
{
    // A line end after the last URI makes the list invalid for some programs.
    QByteArray gnome = files.isCut ? "cut" : "copy";
    QByteArray uris;
    for (const QByteArray& path : files.paths) {
        const QByteArray uri = uriOf(path);
        gnome += '\n' + uri;
        uris += uri + "\r\n";
    }
    ClipboardContents contents{{kGnomeFormat, gnome}, {kUriFormat, uris}, {kKdeFormat, files.isCut ? "1" : "0"}};
    return readClipboardFiles(contents) == files ? contents : ClipboardContents{};
}

} // namespace PhosphorServiceFiles
