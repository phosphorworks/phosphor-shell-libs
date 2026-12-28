// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "desktopfile.h"

#include <QByteArrayList>
#include <QHash>
#include <QtEnvironmentVariables>

#include <algorithm>
#include <optional>
#include <utility>

namespace PhosphorServiceFiles {

namespace {

QString textOf(QByteArrayView value)
{
    return value.size() > kMaxValueBytes ? QString() : QString::fromUtf8(unescapedValue(value));
}

/// The value of a key. When a file has the key twice, the first one counts, as
/// in the launcher.
struct FirstValue
{
    std::optional<QByteArrayView> value;

    void take(QByteArrayView next)
    {
        value = value.value_or(next);
    }
    [[nodiscard]] QByteArrayView view() const
    {
        return value.value_or(QByteArrayView());
    }
};

/// A value that can have one form for each language, such as `Name[de]`.
class LocalizedValue
{
public:
    explicit LocalizedValue(const QList<QByteArray>& languages)
        : m_languages(&languages)
        , m_rank(languages.size() + 1)
    {
    }

    /// Takes the value when the key is one form of `name`, and it is a better
    /// one than the last.
    bool take(QByteArrayView name, QByteArrayView key, QByteArrayView value)
    {
        if (!key.startsWith(name)) {
            return false;
        }
        const QByteArrayView rest = key.sliced(name.size());
        qsizetype rank = -1;
        if (rest.isEmpty()) {
            rank = m_languages->size();
            m_plain.take(value);
        } else if (rest.startsWith('[') && rest.endsWith(']')) {
            rank = m_languages->indexOf(rest.sliced(1, rest.size() - 2));
        } else {
            return false;
        }
        m_isThere = true;
        if (rank >= 0 && rank < m_rank) {
            m_rank = rank;
            m_value = value;
        }
        return true;
    }
    [[nodiscard]] QString text() const
    {
        return textOf(m_value);
    }
    [[nodiscard]] QByteArrayView plain() const
    {
        return m_plain.view();
    }
    /// True when there is a form, also one for another language.
    [[nodiscard]] bool isThere() const
    {
        return m_isThere;
    }

private:
    const QList<QByteArray>* m_languages;
    /// The place of the language in `m_languages`. The plain key comes after
    /// all of them.
    qsizetype m_rank;
    bool m_isThere = false;
    QByteArrayView m_value;
    FirstValue m_plain;
};

struct Line
{
    /// The header of a group with its brackets. Then there is no key.
    QByteArrayView group;
    QByteArrayView key;
    QByteArrayView value;
};

/// Takes the next line that is a group or a key from the content.
std::optional<Line> takeLine(QByteArrayView& content)
{
    while (!content.isEmpty()) {
        const qsizetype end = content.indexOf('\n');
        const QByteArrayView line = (end < 0 ? content : content.first(end)).trimmed();
        content = end < 0 ? QByteArrayView() : content.sliced(end + 1);
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (line.startsWith('[')) {
            return Line{.group = line, .key = {}, .value = {}};
        }
        // A line with no "=" is a key with no value.
        const qsizetype equals = line.indexOf('=');
        return equals < 0
            ? Line{.group = {}, .key = {}, .value = {}}
            : Line{.group = {}, .key = line.first(equals).trimmed(), .value = line.sliced(equals + 1).trimmed()};
    }
    return std::nullopt;
}

/// The file must start with the group "Desktop Entry".
bool takeEntryGroup(QByteArrayView& content)
{
    const auto line = takeLine(content);
    return line && line->group == "[Desktop Entry]";
}

/// KDE programs still read the second one. They also read the group when an
/// option or a text is behind it, such as "[Desktop Entry][$i]".
bool isEntryGroup(QByteArrayView group)
{
    return group.startsWith("[Desktop Entry]") || group.startsWith("[KDE Desktop Entry]");
}

/// Some programs skip a byte order mark.
QByteArrayView withoutMark(QByteArrayView content)
{
    constexpr QByteArrayView mark = "\xEF\xBB\xBF";
    return content.startsWith(mark) ? content.sliced(mark.size()) : content;
}

bool isActionId(QByteArrayView id)
{
    return !id.isEmpty() && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
    });
}

struct ActionGroup
{
    LocalizedValue name;
    FirstValue icon;
    FirstValue exec;
};

/// Reads the groups `[Desktop Action x]` behind the first group. `content`
/// starts behind the header `group`. The first group of an action counts.
QHash<QByteArray, ActionGroup> takeActionGroups(QByteArrayView group, QByteArrayView content,
                                                const QByteArrayList& wanted, const QList<QByteArray>& languages)
{
    constexpr QByteArrayView prefix = "[Desktop Action ";
    QHash<QByteArray, ActionGroup> groups;
    while (!group.isEmpty()) {
        ActionGroup* action = nullptr;
        if (group.startsWith(prefix) && group.endsWith(']')) {
            const QByteArray id = group.sliced(prefix.size()).chopped(1).toByteArray();
            if (wanted.contains(id) && !groups.contains(id)) {
                action = &*groups.insert(id, {.name = LocalizedValue(languages), .icon = {}, .exec = {}});
            }
        }
        group = {};
        while (const auto line = takeLine(content)) {
            if (!line->group.isEmpty()) {
                group = line->group;
                break;
            }
            if (!action || action->name.take("Name", line->key, line->value)) {
                continue;
            }
            if (line->key == "Icon") {
                action->icon.take(line->value);
            } else if (line->key == "Exec") {
                action->exec.take(line->value);
            }
        }
    }
    return groups;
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

QByteArrayList listItems(QByteArrayView value)
{
    QByteArrayList items;
    while (!value.isEmpty()) {
        const qsizetype end = value.indexOf(';');
        const QByteArrayView item = (end < 0 ? value : value.first(end)).trimmed();
        value = end < 0 ? QByteArrayView() : value.sliced(end + 1);
        if (!item.isEmpty()) {
            items.append(item.toByteArray());
        }
    }
    return items;
}

std::optional<bool> startsWithEntryGroup(QByteArrayView content)
{
    content = withoutMark(content);
    const auto line = takeLine(content);
    if (!line) {
        return std::nullopt;
    }
    const bool isEntry = isEntryGroup(line->group);
    return isEntry || !content.isEmpty() ? std::optional(isEntry) : std::nullopt;
}

bool hasEntryGroup(QByteArrayView content)
{
    content = withoutMark(content);
    while (const auto line = takeLine(content)) {
        if (isEntryGroup(line->group)) {
            return true;
        }
    }
    return false;
}

std::expected<DesktopFile, DesktopFileError> parseDesktopFile(QByteArrayView content,
                                                              const QList<QByteArray>& languages)
{
    if (!takeEntryGroup(content)) {
        return std::unexpected(DesktopFileError::NoEntryGroup);
    }
    FirstValue type;
    FirstValue icon;
    FirstValue url;
    LocalizedValue name(languages);
    while (const auto line = takeLine(content)) {
        if (!line->group.isEmpty()) {
            break;
        }
        if (name.take("Name", line->key, line->value)) {
            continue;
        }
        if (line->key == "Type") {
            type.take(line->value);
        } else if (line->key == "Icon") {
            icon.take(line->value);
        } else if (line->key == "URL") {
            url.take(line->value);
        }
    }

    DesktopFile file;
    if (type.view() == "Link") {
        file.type = DesktopFile::Type::Link;
        file.url = textOf(url.view());
        if (file.url.isEmpty()) {
            return std::unexpected(DesktopFileError::NoUrl);
        }
    } else if (type.view() != "Application") {
        return std::unexpected(DesktopFileError::OtherType);
    }
    file.name = name.text();
    file.icon = textOf(icon.view());
    return file;
}

std::expected<AppFile, DesktopFileError> parseAppFile(QByteArrayView content, const QList<QByteArray>& languages)
{
    if (!takeEntryGroup(content)) {
        return std::unexpected(DesktopFileError::NoEntryGroup);
    }
    AppFile file;
    FirstValue type;
    FirstValue icon;
    FirstValue actionList;
    QByteArrayView nextGroup;
    FirstValue exec;
    FirstValue tryExec;
    FirstValue path;
    FirstValue terminal;
    FirstValue dBusActivatable;
    FirstValue hidden;
    FirstValue noDisplay;
    FirstValue mimeTypes;
    FirstValue onlyShowIn;
    FirstValue notShowIn;
    LocalizedValue name(languages);
    while (const auto line = takeLine(content)) {
        if (!line->group.isEmpty()) {
            nextGroup = line->group;
            break;
        }
        if (name.take("Name", line->key, line->value)) {
            continue;
        }
        if (line->key == "Type") {
            type.take(line->value);
        } else if (line->key == "Icon") {
            icon.take(line->value);
        } else if (line->key == "Exec") {
            exec.take(line->value);
        } else if (line->key == "TryExec") {
            tryExec.take(line->value);
        } else if (line->key == "Path") {
            path.take(line->value);
        } else if (line->key == "Terminal") {
            terminal.take(line->value);
        } else if (line->key == "DBusActivatable") {
            dBusActivatable.take(line->value);
        } else if (line->key == "Actions") {
            actionList.take(line->value);
        } else if (line->key == "Hidden") {
            hidden.take(line->value);
        } else if (line->key == "NoDisplay") {
            noDisplay.take(line->value);
        } else if (line->key == "MimeType") {
            mimeTypes.take(line->value);
        } else if (line->key == "OnlyShowIn") {
            onlyShowIn.take(line->value);
        } else if (line->key == "NotShowIn") {
            notShowIn.take(line->value);
        }
    }
    if (type.view() != "Application") {
        return std::unexpected(DesktopFileError::OtherType);
    }
    file.name = name.text();
    file.plainName = name.plain().toByteArray();
    file.icon = textOf(icon.view());
    file.exec = exec.view().toByteArray();
    file.tryExec = tryExec.view().toByteArray();
    file.path = path.view().toByteArray();
    file.isInTerminal = terminal.view() == "true";
    file.isDBusActivatable = dBusActivatable.view() == "true";
    file.isHidden = hidden.view() == "true";
    file.hasNoDisplay = noDisplay.view() == "true";
    file.mimeTypes = listItems(mimeTypes.view());
    file.onlyShowIn = listItems(onlyShowIn.view());
    file.notShowIn = listItems(notShowIn.view());

    QByteArrayView actions = actionList.view();
    QByteArrayList ids;
    while (!actions.isEmpty() && ids.size() < kMaxAppActions) {
        const qsizetype end = actions.indexOf(';');
        const QByteArray id = (end < 0 ? actions : actions.first(end)).trimmed().toByteArray();
        actions = end < 0 ? QByteArrayView() : actions.sliced(end + 1);
        if (isActionId(id) && !ids.contains(id)) {
            ids.append(id);
        }
    }
    const QHash<QByteArray, ActionGroup> groups = takeActionGroups(nextGroup, content, ids, languages);
    for (const QByteArray& id : std::as_const(ids)) {
        const auto group = groups.constFind(id);
        if (group == groups.cend() || !group->name.isThere()) {
            continue;
        }
        // The language must not decide which actions there are, because the user
        // allows all of them.
        const QString text = group->name.text();
        file.actions.append({.id = QString::fromLatin1(id),
                             .name = text.isEmpty() ? QString::fromLatin1(id) : text,
                             .icon = textOf(group->icon.view()),
                             .exec = group->exec.view().toByteArray()});
    }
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
