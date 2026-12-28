// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>

#include <expected>

namespace PhosphorServiceFiles {

/// The most characters that the values of `%c`, `%i` and `%k` can add to one
/// command. A short line can repeat a long name very often, and a view shows
/// the whole command before the user allowed it.
inline constexpr qsizetype kMaxFieldCharacters = 16 * 1024;

/// What the field codes of a command stand for. Each value goes into the
/// command as it is, and nothing reads it as a part of the command line.
struct ExecFields
{
    /// `%c`
    QString name;
    /// `%i`
    QString icon;
    /// `%k`: the path or the URL of the `.desktop` file.
    QString location;
    /// `%f`, `%F`, `%u` and `%U`: absolute paths or URLs. The codes for files
    /// take only paths.
    QStringList documents;
};

/// Reads the value of an `Exec` key as the Desktop Entry Specification says,
/// with no shell. `value` has the exact bytes of the file.
///
/// The result has one argument list for each program to start, and each list
/// has the program first. There is more than one only for `%f` or `%u` with
/// more than one document. The error is an English reason. A line that the
/// specification leaves open, such as one with an unquoted "$", is an error.
[[nodiscard]] std::expected<QList<QStringList>, QString> parseExec(QByteArrayView value, const ExecFields& fields);

/// The command as one line for the user. It shows where each argument starts
/// and ends. A character that shows nothing is an escape such as `\u{200B}`,
/// and the same characters in the argument look different. It is not a command
/// for a shell. A letter keeps four combining marks, and each more is an escape.
[[nodiscard]] QString commandText(const QStringList& arguments);

} // namespace PhosphorServiceFiles
