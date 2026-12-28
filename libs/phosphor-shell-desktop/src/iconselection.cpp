// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/IconSelection.h>

#include "shownicons.h"

#include <utility>

namespace PhosphorShellDesktop {

namespace {

QVariantList toVariants(const QByteArrayList& names)
{
    return {names.begin(), names.end()};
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
    tell();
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
    const QByteArray bytes = nameFrom(name);
    m_current = {};
    if (m_places && m_places->hasIcon(bytes)) {
        m_current.name = bytes;
    }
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
    if (m_places && m_places->hasIcon(bytes)) {
        if (m_current.where == Icon::Shown) {
            m_current.where = Icon::Hidden;
        }
        m_standIn = {bytes, Icon::Shown, {}};
        tell();
    }
}

bool IconSelection::isSameName(const QVariant& first, const QVariant& second) const
{
    return nameFrom(first) == nameFrom(second);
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
    set(m_names + QByteArrayList{nameFrom(name)});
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
    set(names);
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
    QVariantList values;
    values.reserve(m_names.size());
    for (const QByteArray& name : m_names) {
        values.append(m_places ? m_places->iconData(name, role.toUtf8()) : QVariant());
    }
    return values;
}

void IconSelection::set(const QByteArrayList& names)
{
    // The user sees the stand-in, and works with it from now on.
    if (!m_standIn.name.isEmpty()) {
        m_current = std::exchange(m_standIn, {});
    }
    // The user selects something else, so no old icon comes back.
    m_icons.clear();
    QSet<QByteArray> has;
    for (const QByteArray& name : names) {
        if (!has.contains(name) && m_places && m_places->hasIcon(name)) {
            has.insert(name);
            m_icons.append({name, Icon::Shown, {}});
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

void IconSelection::rename(const QByteArray& from, const QByteArray& to, bool isSure)
{
    changeIcons([&](Icon& icon) {
        if (icon.name != from) {
            return icon.name != to; // another file has this name now
        }
        icon.name = to;
        icon.where = Icon::Hidden;
        return isSure;
    });
}

void IconSelection::follow()
{
    changeIcons([this](Icon& icon) {
        const bool isThere = m_places->hasFile(icon.name);
        if (icon.where == Icon::Gone) {
            return !isThere; // a new file has the name
        }
        if (isThere) {
            icon.where = m_places->hasIcon(icon.name) ? Icon::Shown : Icon::Hidden;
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
