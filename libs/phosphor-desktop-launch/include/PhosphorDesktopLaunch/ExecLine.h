// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <expected>

namespace PhosphorDesktopLaunch {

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
    /// Leaves out each value of `%c`, `%i` and `%k` that is no plain word
    /// (`isPlainWord()`), for a terminal that can give the words to a shell.
    bool hasOnlyPlainValues = false;
};

/// Reads the value of an `Exec` key as the Desktop Entry Specification says,
/// with no shell. `value` has the exact bytes of the file.
///
/// The result has one argument list for each program to start, and each list
/// has the program first. There is more than one only for `%f` or `%u` with
/// more than one document. The error is an English reason. A line that the
/// specification leaves open, such as one with an unquoted "$", is an error.
[[nodiscard]] std::expected<QList<QStringList>, QString> parseExec(QByteArrayView value, const ExecFields& fields);

/// The command of an app, as a list of words. The first one is the program.
struct ExecCommand
{
    QStringList arguments;
    /// Why the line breaks the specification, in English. Empty for a valid
    /// line.
    QString fault;
};

/// The text of an `Exec` value for `readExec()`, with the escapes of the value
/// resolved. `\;` is one too. The specification has it only for lists, but some
/// files use it here.
[[nodiscard]] QString execLine(QByteArrayView value);

/// Reads the `Exec` line of an app for a start with no document. For documents,
/// there is `readExecDocuments()`. The launcher
/// and the links of the desktop both read their lines here, so the same line
/// gives the same words. `line` comes from `execLine()`.
///
/// The first reading is the one of `parseExec()`. Many files have a line that
/// breaks the rules, such as those of Wine. The second reading divides such a
/// line at each blank. A quote can start inside an argument. Outside quotes, a
/// backslash before a space or a character that needs quotes stands for this
/// character, but only when each backslash there has such a character behind it.
/// Else each of them stands for itself, as in a path that nobody escaped. In
/// quotes, a backslash escapes only the characters that the specification
/// names. `%c`, `%i` and `%k` have their values only as arguments of
/// their own, and each other field code is left out. A line whose program has a
/// blank that is no space also gets the second reading.
///
/// The only errors are a line with no program and a NUL character.
[[nodiscard]] std::expected<ExecCommand, QString> readExec(QStringView line, const ExecFields& fields);

/// `readExec()` for the exact bytes of a file that can come from anywhere. It
/// also refuses a value that is too long or not UTF-8, and a program that is no
/// name and no absolute path.
[[nodiscard]] std::expected<ExecCommand, QString> readExecValue(QByteArrayView value, const ExecFields& fields);

/// What the field code of a command takes.
enum class ExecDocuments : quint8 {
    /// There is no field code for documents.
    None,
    /// `%f` or `%F`: absolute paths.
    Paths,
    /// `%u` or `%U`: URLs, also of files.
    Urls,
};

/// Which documents the command takes. The error is the reason why the command
/// can open none, although it has a field code for them. A line that breaks the
/// rules must have this code as an argument of its own, outside of other text.
/// Such an argument can be a script for a shell, and the name of a document
/// must not get into it.
[[nodiscard]] std::expected<ExecDocuments, QString> execDocuments(QByteArrayView value);

/// The commands that open `fields.documents`, one for each start, as from
/// `parseExec()`. It reads each line as `readExecValue()` does, also one that
/// breaks the rules. A command that takes no document, or no document of this
/// kind, is an error, so that no document is lost without a word.
[[nodiscard]] std::expected<QList<QStringList>, QString> readExecDocuments(QByteArrayView value,
                                                                           const ExecFields& fields);

/// True for a word with only characters that no terminal and no shell changes.
[[nodiscard]] bool isPlainWord(QStringView word);

/// The command as one line for the user. It shows where each argument starts
/// and ends. A character that shows nothing is an escape such as `\u{200B}`,
/// and the same characters in the argument look different. It is not a command
/// for a shell. A letter keeps four combining marks, and each more is an escape.
[[nodiscard]] QString commandText(const QStringList& arguments);

} // namespace PhosphorDesktopLaunch
