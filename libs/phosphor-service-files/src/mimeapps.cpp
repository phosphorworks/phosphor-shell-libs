// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mimeapps.h"

#include "desktopfile.h"

#include <utility>

namespace PhosphorServiceFiles {

namespace {

constexpr QByteArrayView kDefaults = "[Default Applications]";
constexpr QByteArrayView kAdded = "[Added Associations]";
constexpr QByteArrayView kRemoved = "[Removed Associations]";

struct Key
{
    QByteArrayView name;
    /// With no blank around it.
    QByteArrayView value;
};

bool isGroup(QByteArrayView line)
{
    return line.trimmed().startsWith('[');
}

/// The key of a line, or an empty one for a comment, a group and each other
/// line.
Key keyOf(QByteArrayView line)
{
    const qsizetype equals = line.indexOf('=');
    const QByteArrayView start = line.trimmed();
    if (equals < 0 || start.startsWith('#') || start.startsWith('[')) {
        return {};
    }
    return {.name = line.first(equals).trimmed(), .value = line.sliced(equals + 1).trimmed()};
}

/// The key of a line that KConfig writes for a deleted key, such as
/// "image/png[$d]", or an empty one. The line hides the earlier ones of the key.
QByteArrayView deletedKeyOf(QByteArrayView line)
{
    line = line.trimmed();
    const qsizetype options = line.lastIndexOf("[$");
    if (options < 0 || line.startsWith('#') || line.startsWith('[') || line.contains('=') || !line.endsWith(']')
        || !line.sliced(options).contains('d')) {
        return {};
    }
    return line.first(options).trimmed();
}

/// The lines of a file, each with its line end.
class Lines
{
public:
    explicit Lines(QByteArrayView content)
    {
        while (!content.isEmpty()) {
            const qsizetype end = content.indexOf('\n');
            const qsizetype size = end < 0 ? content.size() : end + 1;
            m_lines.append(content.first(size).toByteArray());
            content = content.sliced(size);
        }
    }

    [[nodiscard]] QByteArray content() const
    {
        return m_lines.join();
    }

    /// The line that counts for the key, or -1.
    [[nodiscard]] qsizetype find(QByteArrayView group, QByteArrayView key) const
    {
        qsizetype found = -1;
        bool isInGroup = false;
        for (qsizetype i = 0; i < m_lines.size(); ++i) {
            if (isGroup(m_lines[i])) {
                isInGroup = m_lines[i].trimmed() == group;
            } else if (isInGroup && keyOf(m_lines[i]).name == key) {
                found = i;
            } else if (isInGroup && deletedKeyOf(m_lines[i]) == key) {
                found = -1; // the new line must come behind this one
            }
        }
        return found;
    }

    [[nodiscard]] QByteArrayList items(qsizetype line) const
    {
        return line < 0 ? QByteArrayList() : listItems(keyOf(m_lines[line]).value);
    }

    /// Changes only the value of the line. The blanks around it stay.
    void setItems(qsizetype line, const QByteArrayList& items)
    {
        const QByteArray old = m_lines[line];
        qsizetype start = old.indexOf('=') + 1;
        qsizetype end = old.size();
        const auto isBlank = [&old](qsizetype i) {
            return QByteArrayView(" \t\r\n").contains(old[i]);
        };
        while (start < end && isBlank(end - 1)) {
            --end;
        }
        while (start < end && isBlank(start)) {
            ++start;
        }
        m_lines[line] = old.first(start) + valueOf(items) + old.sliced(end);
    }

    /// Adds the key behind the last key of the group, and the group at the end
    /// when there is none.
    void add(QByteArrayView group, const QByteArray& key, const QByteArrayList& items)
    {
        // The new lines get the line end of the others.
        const QByteArray lineEnd = !m_lines.isEmpty() && m_lines.constFirst().endsWith("\r\n") ? "\r\n" : "\n";
        qsizetype place = -1;
        bool isInGroup = false;
        for (qsizetype i = 0; i < m_lines.size(); ++i) {
            if (isGroup(m_lines[i])) {
                isInGroup = m_lines[i].trimmed() == group;
            }
            if (isInGroup && !m_lines[i].trimmed().isEmpty()) {
                place = i + 1;
            }
        }
        if (!m_lines.isEmpty() && !m_lines.constLast().endsWith('\n')) {
            m_lines.last().append(lineEnd);
        }
        if (place < 0) {
            if (!m_lines.isEmpty() && !m_lines.constLast().trimmed().isEmpty()) {
                m_lines.append(lineEnd);
            }
            m_lines.append(group.toByteArray() + lineEnd);
            place = m_lines.size();
        }
        m_lines.insert(place, key + '=' + valueOf(items) + lineEnd);
    }

private:
    static QByteArray valueOf(const QByteArrayList& items)
    {
        return items.isEmpty() ? QByteArray() : items.join(';') + ';';
    }

    QByteArrayList m_lines;
};

} // namespace

std::expected<void, QString> checkMimeApps(QByteArrayView content)
{
    if (content.contains('\0')) {
        return std::unexpected(QStringLiteral("it has a NUL character"));
    }
    bool isInGroup = false;
    int number = 0;
    const auto faulty = [&number](const char* what) {
        return std::unexpected(QStringLiteral("line %1 %2").arg(number).arg(QLatin1String(what)));
    };
    while (!content.isEmpty()) {
        const qsizetype end = content.indexOf('\n');
        const QByteArrayView line = (end < 0 ? content : content.first(end)).trimmed();
        content = end < 0 ? QByteArrayView() : content.sliced(end + 1);
        ++number;
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        if (isGroup(line)) {
            if (!line.endsWith(']')) {
                return faulty("is a group with no end");
            }
            isInGroup = true;
        } else if (keyOf(line).name.isEmpty() && deletedKeyOf(line).isEmpty()) {
            return faulty("is no comment, no group and no key with a value");
        } else if (!isInGroup) {
            return faulty("is a key before the first group");
        }
    }
    return {};
}

MimeAppsList parseMimeApps(QByteArrayView content)
{
    MimeAppsList list;
    QHash<QByteArray, QByteArrayList>* group = nullptr;
    while (!content.isEmpty()) {
        const qsizetype end = content.indexOf('\n');
        const QByteArrayView line = end < 0 ? content : content.first(end);
        content = end < 0 ? QByteArrayView() : content.sliced(end + 1);
        if (isGroup(line)) {
            const QByteArrayView name = line.trimmed();
            group = name == kDefaults ? &list.defaults
                : name == kAdded      ? &list.added
                : name == kRemoved    ? &list.removed
                                      : nullptr;
        } else if (const Key key = keyOf(line); group && !key.name.isEmpty()) {
            group->insert(key.name.toByteArray(), listItems(key.value));
        } else if (const QByteArrayView deleted = deletedKeyOf(line); group && !deleted.isEmpty()) {
            group->remove(deleted.toByteArray());
        }
    }
    return list;
}

QByteArray withDefaultApp(const QByteArray& content, const QByteArray& type, const QByteArray& app)
{
    Lines lines(content);
    const qsizetype line = lines.find(kDefaults, type);
    QByteArrayList items = lines.items(line);
    if (!items.isEmpty() && items.constFirst() == app) {
        return content;
    }
    items.removeAll(app);
    items.prepend(app);
    if (line < 0) {
        lines.add(kDefaults, type, items);
    } else {
        lines.setItems(line, items);
    }
    return lines.content();
}

QByteArray withAddedApp(const QByteArray& content, const QByteArray& type, const QByteArray& app)
{
    Lines lines(content);
    const qsizetype line = lines.find(kAdded, type);
    QByteArrayList items = lines.items(line);
    if (items.contains(app)) {
        return content;
    }
    items.append(app);
    if (line < 0) {
        lines.add(kAdded, type, items);
    } else {
        lines.setItems(line, items);
    }
    return lines.content();
}

QByteArray withoutRemovedApp(const QByteArray& content, const TypeNames& type, const QByteArray& app)
{
    Lines lines(content);
    bool isChanged = false;
    for (const QByteArray& name : type) {
        const qsizetype line = lines.find(kRemoved, name);
        QByteArrayList items = lines.items(line);
        if (items.removeAll(app) == 0) {
            continue;
        }
        // An empty line stays, because an older line of the same key would
        // count without it.
        lines.setItems(line, items);
        isChanged = true;
    }
    return isChanged ? lines.content() : content;
}

} // namespace PhosphorServiceFiles
