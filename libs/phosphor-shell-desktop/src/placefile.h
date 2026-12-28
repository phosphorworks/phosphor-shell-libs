// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "layout.h"

#include <expected>

/// The file of the saved places.
///
/// A JSON object with `version`, `monitors` and `places`. The key of a place is
/// the name of the file in percent encoding, which gives back its exact bytes.
namespace PhosphorShellDesktop {

inline constexpr int kPlaceFileVersion = 1;
/// A larger file is not read. The largest file that is written is smaller.
inline constexpr qint64 kMaxPlaceFileBytes = 32 * 1024 * 1024;
/// The longest name of a file on Linux.
inline constexpr int kMaxNameBytes = 255;

struct ParsedPlaces
{
    PlaceBook book;
    /// What is wrong with the text, in English, or empty. `book` has the rest.
    QString problem;
    /// The text is from a version that is not known, so it must stay as it is.
    bool isUnknown = false;
    /// The text is cut, or it is something else. `book` is empty.
    bool isBroken = false;
    /// Some places are not valid. `book` has the others.
    bool isDamaged = false;
};

[[nodiscard]] ParsedPlaces parsePlaces(const QByteArray& text);
/// The text for the places. The same places always give the same text.
[[nodiscard]] QByteArray placesToText(const PlaceBook& book);

/// The bytes of the file, null when there is none, or why it cannot be read.
/// Only a file that is surely not there counts as none.
[[nodiscard]] std::expected<QByteArray, QString> readPlaceFile(const QString& path);
/// Replaces the file. Only the user can read the new one.
[[nodiscard]] std::expected<void, QString> writePlaceFile(const QString& path, const QByteArray& text);

/// The file on the disk, as far as it is known.
struct PlaceFile
{
    QString path;
    QByteArray text;
    /// As in ParsedPlaces. Before the first write, a broken file gets the name
    /// `path`.broken, and a damaged one gets a copy with this name.
    bool isBroken = false;
    bool isDamaged = false;
    /// What happened to the faulty file, in English, or empty.
    QString note;
};

/// Writes the places when the text is not the same. Gives `note`, or why it
/// was not written.
[[nodiscard]] std::expected<QString, QString> savePlaces(PlaceFile& file, const PlaceBook& book);

} // namespace PhosphorShellDesktop
