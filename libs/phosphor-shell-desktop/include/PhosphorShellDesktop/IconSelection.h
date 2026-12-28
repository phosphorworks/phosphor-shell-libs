// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/DesktopPlaces.h>

#include <QByteArray>
#include <QByteArrayList>
#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellDesktop {

/// The selected icons and the current icon of the desktop, on all monitors.
/// The keys start from the current icon.
///
/// The exact name of an icon (`placeName`) is its identity. An icon that moves
/// to another cell or monitor stays selected. One with a new name stays selected
/// when the app tells `DesktopPlaces.rename()`, before or up to 5 s after the
/// file goes. A file with no icon for a while is selected again when it has one,
/// for example after a time with no monitor.
///
/// When in doubt, the selection loses an icon. It never takes another file: a
/// Delete would hit that one. So a file that went away does not come back by its
/// old name, because a file that has this name later is another one. And when both
/// names of a rename had an icon at the same time, both leave the selection.
///
/// A name in a function is bytes (`placeName` of a row) or text. A name with no
/// icon on a monitor is ignored.
class IconSelection : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(IconSelection)
    QML_ELEMENT
    Q_PROPERTY(PhosphorShellDesktop::DesktopPlaces* places READ places WRITE setPlaces NOTIFY placesChanged)
    /// The names of the selected icons as bytes, in the order of the selection.
    Q_PROPERTY(QVariantList names READ namesForQml NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// The name of the current icon as bytes. Undefined when there is none.
    Q_PROPERTY(QVariant current READ currentForQml WRITE setCurrent NOTIFY changed)
    /// Counts the changes. A binding that calls `contains()` or `isCurrent()`
    /// reads it, so that it follows.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit IconSelection(QObject* parent = nullptr);

    [[nodiscard]] DesktopPlaces* places() const;
    void setPlaces(DesktopPlaces* places);
    [[nodiscard]] const QByteArrayList& names() const;
    [[nodiscard]] QVariantList namesForQml() const;
    [[nodiscard]] int count() const;
    [[nodiscard]] const QByteArray& current() const;
    [[nodiscard]] QVariant currentForQml() const;
    void setCurrent(const QVariant& name);
    [[nodiscard]] int revision() const;

    Q_INVOKABLE [[nodiscard]] bool contains(const QVariant& name) const;
    Q_INVOKABLE [[nodiscard]] bool isCurrent(const QVariant& name) const;
    /// Selects these icons and no others.
    Q_INVOKABLE void select(const QVariantList& names);
    Q_INVOKABLE void add(const QVariant& name);
    /// Selects the icon, or takes it out of the selection.
    Q_INVOKABLE void toggle(const QVariant& name);
    /// Selects each icon on each monitor.
    Q_INVOKABLE void selectAll();
    /// Selects no icon. The current icon stays.
    Q_INVOKABLE void clear();
    /// The keys start from this icon while the current one is away. When the
    /// current icon comes back with a new name, it is the current one again.
    Q_INVOKABLE void standIn(const QVariant& name);
    /// True when both are the same name, as bytes or text.
    Q_INVOKABLE [[nodiscard]] bool isSameName(const QVariant& first, const QVariant& second) const;
    /// The data of each selected icon in a role of the source, such as `kind`,
    /// in the order of `names`.
    Q_INVOKABLE [[nodiscard]] QVariantList values(const QString& role) const;

Q_SIGNALS:
    void placesChanged();
    void changed();

private:
    /// A selected or current icon. The names of these are always different.
    struct Icon
    {
        enum Where {
            /// A monitor shows it.
            Shown,
            /// The file is there and has no icon now. It waits without a limit.
            Hidden,
            /// The file went away. Only a rename brings it back, until `until`.
            Gone,
        };

        /// The present name. Empty for no icon.
        QByteArray name;
        Where where = Shown;
        QDeadlineTimer until;

        [[nodiscard]] bool isOver() const
        {
            return name.isEmpty() || (where == Gone && until.hasExpired());
        }
    };

    void set(const QByteArrayList& names);
    /// The places tell a rename. `follow()` comes next.
    void rename(const QByteArray& from, const QByteArray& to, bool isSure);
    /// Finds each icon in the new picture of the places.
    void follow();
    /// Changes each icon with `change`, and drops it when that returns false.
    template<typename Change>
    void changeIcons(Change change);
    /// Drops all icons.
    void forget();
    /// Tells what is different for the user.
    void tell();

    QPointer<DesktopPlaces> m_places;
    /// In the order of the selection, also those that the user does not see now.
    QList<Icon> m_icons;
    Icon m_current;
    /// Takes the place of `m_current` while that one is not shown.
    Icon m_standIn;

    // What the user sees of them.
    QByteArrayList m_names;
    QSet<QByteArray> m_has;
    QByteArray m_currentName;
    int m_revision = 0;
};

} // namespace PhosphorShellDesktop
