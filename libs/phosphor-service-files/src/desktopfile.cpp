// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desktopfile.h"

#include <QtEnvironmentVariables>

namespace PhosphorServiceFiles {

namespace {

/// The longest value, in bytes. A longer one counts as no value, so that a
/// name of a megabyte does not get to a text layout.
constexpr qsizetype kMaxValueBytes = 4096;

QString unescaped(QByteArrayView value)
{
    if (value.size() > kMaxValueBytes) {
        return {};
    }
    QByteArray text;
    text.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 == value.size()) {
            text.append(value[i]);
            continue;
        }
        const char escape = value[++i];
        switch (escape) {
        case 's':
            text.append(' ');
            break;
        case 'n':
            text.append('\n');
            break;
        case 't':
            text.append('\t');
            break;
        case 'r':
            text.append('\r');
            break;
        case '\\':
            text.append('\\');
            break;
        default:
            text.append('\\').append(escape);
        }
    }
    return QString::fromUtf8(text);
}

/// Adds the forms of `locale` ("de_AT.UTF-8@euro") that a key can have, in the
/// order of the Desktop Entry Specification.
void addLocale(QByteArray locale, QList<QByteArray>& languages)
{
    QByteArray modifier;
    if (const qsizetype at = locale.indexOf('@'); at >= 0) {
        modifier = locale.sliced(at);
        locale.truncate(at);
    }
    if (const qsizetype dot = locale.indexOf('.'); dot >= 0) {
        locale.truncate(dot);
    }
    if (locale.isEmpty() || locale == "C" || locale == "POSIX") {
        return;
    }
    const auto add = [&languages](const QByteArray& form) {
        if (!languages.contains(form)) {
            languages.append(form);
        }
    };
    const qsizetype underscore = locale.indexOf('_');
    if (!modifier.isEmpty()) {
        add(locale + modifier);
    }
    add(locale);
    if (underscore > 0) {
        const QByteArray language = locale.first(underscore);
        if (!modifier.isEmpty()) {
            add(language + modifier);
        }
        add(language);
    }
}

} // namespace

std::expected<DesktopFile, DesktopFileError> parseDesktopFile(QByteArrayView content,
                                                              const QList<QByteArray>& languages)
{
    QByteArrayView type;
    QByteArrayView name;
    QByteArrayView icon;
    QByteArrayView url;
    // The place of the language of `name` in `languages`. The plain key comes
    // after all of them.
    qsizetype nameRank = languages.size() + 1;
    bool inGroup = false;

    while (!content.isEmpty()) {
        const qsizetype end = content.indexOf('\n');
        const QByteArrayView line = (end < 0 ? content : content.first(end)).trimmed();
        content = end < 0 ? QByteArrayView() : content.sliced(end + 1);
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[')) {
            if (inGroup) {
                break;
            }
            if (line != "[Desktop Entry]") {
                return std::unexpected(DesktopFileError::NoEntryGroup);
            }
            inGroup = true;
            continue;
        }
        if (!inGroup) {
            return std::unexpected(DesktopFileError::NoEntryGroup);
        }
        const qsizetype equals = line.indexOf('=');
        if (equals < 0) {
            continue;
        }
        const QByteArrayView key = line.first(equals).trimmed();
        const QByteArrayView value = line.sliced(equals + 1).trimmed();
        if (key == "Type") {
            type = value;
        } else if (key == "Icon") {
            icon = value;
        } else if (key == "URL") {
            url = value;
        } else if (key.startsWith("Name")) {
            const QByteArrayView rest = key.sliced(4);
            qsizetype rank = -1;
            if (rest.isEmpty()) {
                rank = languages.size();
            } else if (rest.startsWith('[') && rest.endsWith(']')) {
                rank = languages.indexOf(rest.sliced(1, rest.size() - 2));
            }
            if (rank >= 0 && rank < nameRank) {
                nameRank = rank;
                name = value;
            }
        }
    }
    if (!inGroup) {
        return std::unexpected(DesktopFileError::NoEntryGroup);
    }

    DesktopFile file;
    if (type == "Link") {
        file.type = DesktopFile::Type::Link;
        file.url = unescaped(url);
        if (file.url.isEmpty()) {
            return std::unexpected(DesktopFileError::NoUrl);
        }
    } else if (type != "Application") {
        return std::unexpected(DesktopFileError::OtherType);
    }
    file.name = unescaped(name);
    file.icon = unescaped(icon);
    return file;
}

QList<QByteArray> desktopFileLanguages()
{
    QByteArray locale;
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        locale = qgetenv(variable);
        if (!locale.isEmpty()) {
            break;
        }
    }
    QList<QByteArray> languages;
    const qsizetype dot = locale.indexOf('.');
    const QByteArray plain = dot < 0 ? locale : locale.first(dot);
    if (plain.isEmpty() || plain == "C" || plain == "POSIX") {
        return languages; // LANGUAGE does not count then, as in gettext
    }
    const QList<QByteArray> preferred = qgetenv("LANGUAGE").split(':');
    for (const QByteArray& language : preferred) {
        addLocale(language, languages);
    }
    addLocale(locale, languages);
    return languages;
}

} // namespace PhosphorServiceFiles
