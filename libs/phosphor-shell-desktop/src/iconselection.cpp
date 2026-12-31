// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/IconSelection.h>

#include "shownicons.h"

#include <QHash>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

QVariantList toVariants(const QByteArrayList& names)
{
    return {names.begin(), names.end()};
}

/// The name that the source has for this icon.
QByteArray sourceName(const DesktopPlaces& places, const QByteArray& icon)
{
    const QVariant bytes = places.iconData(icon, "fileName");
    return nameFrom(bytes.isValid() ? bytes : places.iconData(icon, "name"));
}

} // namespace

IconSelection::IconSelection(QObject* parent)
    : QObject(parent)
{
}

DesktopPlaces* IconSelection::places() const
{
    return m_places;
}

void IconSelection::setPlaces(DesktopPlaces* places)
{
    if (m_places == places) {
        return;
    }
    if (m_places) {
        m_places->disconnect(this);
    }
    m_places = places;
    if (places) {
        connect(places, &DesktopPlaces::renamed, this, &IconSelection::rename);
        connect(places, &DesktopPlaces::iconsChanged, this, &IconSelection::follow);
        // Another folder can have other files with the same names.
        connect(places, &DesktopPlaces::sourceChanged, this, &IconSelection::forget);
        connect(places, &QObject::destroyed, this, [this] {
            forget();
            Q_EMIT placesChanged();
        });
    }
    forget(); // last, because a slot can give other places
    Q_EMIT placesChanged();
}

void IconSelection::forget()
{
    m_icons.clear();
    m_current = {};
    m_standIn = {};
    m_renamed.clear();
    tell();
}

IconSelection::Icon IconSelection::choose(const QByteArray& name) const
{
    if (!m_places || !m_places->hasIcon(name) || !m_places->hasFile(name)) {
        return {};
    }
    Icon icon;
    icon.name = name;
    if (m_renamed.isEmpty()) {
        return icon;
    }
    const QByteArray id = nameFrom(m_places->iconData(name, "fileId"));
    for (const Renamed& file : m_renamed) {
        const bool isFile = !id.isEmpty() && file.fileId == id;
        if (!file.until.hasExpired() && isFile != (file.name == name)) {
            return {}; // the name is not the one of this file on the disk
        }
        if (isFile && file.name == name) {
            icon.id = id;
            icon.isEarly = true;
        }
    }
    return icon;
}

const QByteArrayList& IconSelection::names() const
{
    return m_names;
}

QVariantList IconSelection::namesForQml() const
{
    return toVariants(m_names);
}

int IconSelection::count() const
{
    return int(m_names.size());
}

const QByteArray& IconSelection::current() const
{
    return m_currentName;
}

QVariant IconSelection::currentForQml() const
{
    return m_currentName.isEmpty() ? QVariant() : QVariant(m_currentName);
}

void IconSelection::setCurrent(const QVariant& name)
{
    m_current = choose(nameFrom(name));
    m_standIn = {};
    tell();
}

void IconSelection::standIn(const QVariant& name)
{
    // The models can change just now, so `where` can be old.
    const bool isShown = m_current.where == Icon::Shown && m_places && m_places->hasIcon(m_current.name);
    if (isShown || m_current.isOver()) {
        setCurrent(name);
        return;
    }
    const QByteArray bytes = nameFrom(name);
    // The current icon or its stand-in waits for this name, and another file can have it now.
    const bool isAwaited = bytes == m_current.name || (bytes == m_standIn.name && m_standIn.where != Icon::Shown);
    if (const Icon icon = choose(bytes); !isAwaited && !icon.name.isEmpty()) {
        if (m_current.where == Icon::Shown) {
            m_current.where = Icon::Hidden;
        }
        m_standIn = icon;
        tell();
    }
}

bool IconSelection::isSameName(const QVariant& first, const QVariant& second) const
{
    return nameFrom(first) == nameFrom(second);
}

QString IconSelection::keyOf(const QVariant& name, const QString& id) const
{
    // Latin 1 keeps each byte. A file name has no "/", so the id cannot look like a part of the name.
    return QString::fromLatin1(nameFrom(name)) + u'/' + id;
}

QStringList IconSelection::keysOf(const QVariantList& names, const QStringList& ids) const
{
    QStringList keys;
    if (names.size() != ids.size()) {
        return keys;
    }
    keys.reserve(names.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        keys.append(keyOf(names[i], ids[i]));
    }
    return keys;
}

int IconSelection::revision() const
{
    return m_revision;
}

bool IconSelection::contains(const QVariant& name) const
{
    return m_has.contains(nameFrom(name));
}

bool IconSelection::isCurrent(const QVariant& name) const
{
    return !m_currentName.isEmpty() && m_currentName == nameFrom(name);
}

void IconSelection::select(const QVariantList& names)
{
    QByteArrayList list;
    list.reserve(names.size());
    for (const QVariant& name : names) {
        list.append(nameFrom(name));
    }
    set(list);
}

void IconSelection::add(const QVariant& name)
{
    set(m_names + QByteArrayList{nameFrom(name)}, true);
}

void IconSelection::toggle(const QVariant& name)
{
    const QByteArray bytes = nameFrom(name);
    if (!m_has.contains(bytes)) {
        add(bytes);
        return;
    }
    QByteArrayList names = m_names;
    names.removeOne(bytes);
    set(names, true);
}

void IconSelection::selectAll()
{
    set(m_places ? m_places->iconNames() : QByteArrayList());
}

void IconSelection::clear()
{
    set({});
}

QVariantList IconSelection::values(const QString& role) const
{
    return valuesOf(namesForQml(), role);
}

QVariantList IconSelection::valuesOf(const QVariantList& names, const QString& role) const
{
    QVariantList values;
    values.reserve(names.size());
    for (const QVariant& name : names) {
        values.append(m_places ? m_places->iconData(nameFrom(name), role.toUtf8()) : QVariant());
    }
    return values;
}

void IconSelection::set(const QByteArrayList& names, bool keep)
{
    // The user sees the stand-in, and works with it from now on.
    if (!m_standIn.name.isEmpty()) {
        m_current = std::exchange(m_standIn, {});
    }
    // The user selects something else, so no old icon comes back.
    QHash<QByteArray, Icon> before;
    const QList<Icon> icons = std::exchange(m_icons, {});
    for (const Icon& icon : icons) {
        if (keep && icon.where == Icon::Shown) {
            before.insert(icon.name, icon);
        }
    }
    QSet<QByteArray> has;
    for (const QByteArray& name : names) {
        const auto old = before.constFind(name);
        const Icon icon = old == before.cend() ? choose(name) : *old;
        if (!icon.name.isEmpty() && !has.contains(name)) {
            has.insert(name);
            m_icons.append(icon);
        }
    }
    tell();
}

template<typename Change>
void IconSelection::changeIcons(Change change)
{
    const QList<Icon> icons = std::exchange(m_icons, {});
    for (Icon icon : icons) {
        if (!icon.isOver() && change(icon)) {
            m_icons.append(icon);
        }
    }
    for (Icon* const icon : {&m_current, &m_standIn}) {
        if (icon->isOver() || !change(*icon)) {
            *icon = {};
        }
    }
    if (m_current.name.isEmpty()) {
        m_current = std::exchange(m_standIn, {});
    }
}

void IconSelection::rename(const QByteArray& from, const QByteArray& to, bool isSure, const QByteArray& fileId)
{
    changeIcons([&](Icon& icon) {
        if (icon.name != from) {
            return icon.name != to; // another file has this name now
        }
        if (!icon.id.isEmpty() && icon.id != fileId) {
            return false; // the name has another file than the one that waits for it
        }
        icon.name = to;
        icon.where = Icon::Hidden;
        icon.id = fileId;
        icon.isEarly = false;
        return isSure;
    });
    for (Renamed& file : m_renamed) {
        if (file.name == from && fileId.isEmpty()) {
            file.name = to;
        } else if (file.name == from || file.name == to) {
            file.name.clear();
        } else if (file.fileId == fileId) {
            file.fileId.clear(); // another program renamed it in the meantime
        }
    }
    m_renamed.removeIf([&fileId](const Renamed& file) {
        return file.name.isEmpty() && (file.fileId.isEmpty() || file.fileId == fileId);
    });
    if (!fileId.isEmpty()) {
        m_renamed.append({fileId, to, QDeadlineTimer(m_places->patience())});
    }
}

void IconSelection::dropRenames()
{
    if (m_renamed.isEmpty()) {
        return;
    }
    QMultiHash<QByteArray, QByteArray> shown; // the names of each file
    for (const QByteArrayList names = m_places->iconNames(); const QByteArray& name : names) {
        shown.insert(nameFrom(m_places->iconData(name, "fileId")), name);
    }
    m_renamed.removeIf([this, &shown](const Renamed& file) {
        // A late source can still show another file with the name, or the file with its old name too.
        return file.until.hasExpired()
            || (shown.contains(file.fileId, file.name) && shown.count(file.fileId) == 1
                && sourceName(*m_places, file.name) == file.name);
    });
}

void IconSelection::follow()
{
    dropRenames();
    changeIcons([this](Icon& icon) {
        const bool isThere = m_places->hasFile(icon.name);
        if (icon.where == Icon::Gone) {
            return !isThere; // a new file has the name
        }
        if (isThere) {
            bool isShown = m_places->hasIcon(icon.name);
            if (isShown && !icon.id.isEmpty()) {
                const bool isFile = nameFrom(m_places->iconData(icon.name, "fileId")) == icon.id;
                // An icon has its new name before the source shows it. The keys stay on it.
                const bool hasName = sourceName(*m_places, icon.name) == icon.name;
                const bool isForKeys = &icon == &m_current || &icon == &m_standIn;
                if (icon.isEarly && hasName && !isFile && !isForKeys) {
                    return false; // the user chose the renamed file, and not this one
                }
                const bool isNameShown = isFile && hasName;
                isShown = isNameShown || (isFile && (icon.isEarly || isForKeys));
                if (isNameShown) {
                    icon.id.clear();
                    icon.isEarly = false;
                }
            }
            icon.where = isShown ? Icon::Shown : Icon::Hidden;
        } else {
            icon.where = Icon::Gone;
            icon.until = QDeadlineTimer(m_places->patience());
        }
        return true;
    });
    if (m_current.where == Icon::Shown) {
        m_standIn = {}; // or else it would come back later
    }
    tell();
}

void IconSelection::tell()
{
    QByteArrayList names;
    for (const Icon& icon : std::as_const(m_icons)) {
        if (icon.where == Icon::Shown) {
            names.append(icon.name);
        }
    }
    const Icon& current = m_current.where == Icon::Shown ? m_current : m_standIn;
    const QByteArray currentName = current.where == Icon::Shown ? current.name : QByteArray();
    if (m_names == names && m_currentName == currentName) {
        return;
    }
    m_has = QSet<QByteArray>(names.cbegin(), names.cend());
    m_names = std::move(names);
    m_currentName = currentName;
    ++m_revision;
    Q_EMIT changed();
}

} // namespace PhosphorShellDesktop
