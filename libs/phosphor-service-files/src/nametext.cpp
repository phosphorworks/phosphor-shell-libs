// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "nametext.h"

#include <PhosphorServiceFiles/FileName.h>

#include <QStringDecoder>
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

QString decodeUtf8(const QByteArray& bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    return decoder.decode(bytes);
}

QString shortText(const QString& value)
{
    constexpr qsizetype most = 256;
    if (value.size() <= most) {
        return value;
    }
    return value.first(value[most - 1].isHighSurrogate() ? most - 1 : most) + u'\u2026';
}

QString errorText(int error)
{
    return QString::fromLocal8Bit(std::strerror(error));
}

QString quotedName(const QByteArray& name)
{
    return u'"' + displayText(decodeUtf8(name)) + u'"';
}

QByteArray NumberedName::withNumber(int number, qsizetype maxBytes) const
{
    const QByteArray end =
        QByteArray(number > 1 ? QByteArray(' ' + QByteArray::number(number)) : QByteArray()) + extension;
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
