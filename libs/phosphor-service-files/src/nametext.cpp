// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QTextBoundaryFinder>

#include <cstring>

namespace PhosphorServiceFiles {

namespace {

/// A dot in a sentence, as in "Letter to St. Mary", starts no extension.
constexpr qsizetype kMaxExtensionBytes = 32;

QByteArray shortened(const QByteArray& text, qsizetype maxBytes)
{
    if (text.size() <= maxBytes) {
        return text;
    }
    const auto isInsideCodePoint = [&text](qsizetype position) {
        return (uchar(text[position]) & 0xC0) == 0x80;
    };
    qsizetype end = maxBytes;
    while (end > 0 && isInsideCodePoint(end)) {
        --end;
    }
    if (end == 0) {
        return text.first(maxBytes); // no UTF-8
    }
    // What the user sees as one character can have more code points, such as a
    // letter and its accent.
    const QString whole = decodeUtf8(text);
    if (whole.toUtf8() == text) {
        QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, whole);
        finder.setPosition(decodeUtf8(text.first(end)).size());
        if (!finder.isAtBoundary()) {
            finder.toPreviousBoundary();
        }
        if (finder.position() > 0) {
            end = QStringView(whole).first(finder.position()).toUtf8().size();
        }
    }
    return text.first(end);
}

} // namespace

QString errorText(int error)
{
    return QString::fromLocal8Bit(std::strerror(error));
}

QString quotedName(const QByteArray& name)
{
    return u'"' + displayText(decodeUtf8(name)) + u'"';
}

std::expected<void, FileNameError> checkNameOfEntry(const QByteArray& name)
{
    if (name.isEmpty()) {
        return std::unexpected(FileNameError::Empty);
    }
    if (name.contains('/')) {
        return std::unexpected(FileNameError::HasSlash);
    }
    if (name.contains('\0')) {
        return std::unexpected(FileNameError::HasNul);
    }
    if (name == "." || name == "..") {
        return std::unexpected(FileNameError::IsDotOrDotDot);
    }
    if (name.size() > kMaxFileNameBytes) {
        return std::unexpected(FileNameError::TooLong);
    }
    return {};
}

QByteArray NumberedName::withNumber(int number, qsizetype maxBytes) const
{
    return number > 1 ? withEachNumber(number, maxBytes) : shortened(stem, maxBytes - extension.size()) + extension;
}

QByteArray NumberedName::withEachNumber(int number, qsizetype maxBytes) const
{
    const QByteArray end = ' ' + QByteArray::number(number) + extension;
    return shortened(stem, maxBytes - end.size()) + end;
}

NumberedName numberedName(const QByteArray& name, bool isFolder)
{
    qsizetype dot = isFolder ? -1 : name.lastIndexOf('.');
    // A dot at the start makes a hidden file, and no extension.
    if (dot <= 0 || dot == name.size() - 1 || name.size() - dot > kMaxExtensionBytes || name.indexOf(' ', dot) >= 0) {
        return {name, {}};
    }
    constexpr QByteArrayView archive = ".tar"; // "Backup.tar.gz"
    if (name.first(dot).endsWith(archive) && dot > archive.size()) {
        dot -= archive.size();
    }
    return {name.first(dot), name.sliced(dot)};
}

} // namespace PhosphorServiceFiles
