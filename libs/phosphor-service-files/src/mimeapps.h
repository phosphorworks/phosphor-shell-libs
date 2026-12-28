// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArray>
#include <QByteArrayList>
#include <QByteArrayView>
#include <QHash>
#include <QList>
#include <QString>

#include <expected>

namespace PhosphorServiceFiles {

/// What one `mimeapps.list` says. A key is a MIME type, and the values are the
/// ids of apps in their order. They are data of a file, so an id counts only
/// when an installed app has it.
struct MimeAppsList
{
    QHash<QByteArray, QByteArrayList> defaults;
    QHash<QByteArray, QByteArrayList> added;
    QHash<QByteArray, QByteArrayList> removed;
};

/// Tells why the content is no valid list, and no change may touch it. A valid
/// one has only blank lines, comments, groups and keys with a value, and each
/// key is in a group. A key that KConfig deleted has no value ("a/b[$d]"). Groups and keys that the library does not
/// know are valid.
[[nodiscard]] std::expected<void, QString> checkMimeApps(QByteArrayView content);

/// Reads the content of a `mimeapps.list`. When a key is there more than once,
/// the last one counts, as for other programs.
[[nodiscard]] MimeAppsList parseMimeApps(QByteArrayView content);

/// The name of a type and then its aliases. A file can have each of them.
using TypeNames = QByteArrayList;

// Each of these changes one line, or adds one. All else stays as it is, byte
// for byte.

/// Puts the app in front of the defaults of the type.
[[nodiscard]] QByteArray withDefaultApp(const QByteArray& content, const QByteArray& type, const QByteArray& app);
/// Adds the app behind the added associations of the type.
[[nodiscard]] QByteArray withAddedApp(const QByteArray& content, const QByteArray& type, const QByteArray& app);
/// Takes the app out of the removed associations of the type.
[[nodiscard]] QByteArray withoutRemovedApp(const QByteArray& content, const TypeNames& type, const QByteArray& app);

} // namespace PhosphorServiceFiles
