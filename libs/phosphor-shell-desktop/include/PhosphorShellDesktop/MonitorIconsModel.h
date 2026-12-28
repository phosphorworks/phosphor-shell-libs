// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QPersistentModelIndex>
#include <QString>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <utility>
#include <vector>

namespace PhosphorShellDesktop {

struct ShownIcons;

/// The icons on one monitor. DesktopPlaces makes it (`iconsOn()`).
///
/// A row has each role of the source model, and the roles `column`, `row` and
/// `placeName`. A role of the source with one of these names is hidden.
///
/// The order of the rows has no meaning, and a row never changes its number
/// because of a sort. An icon that moves gives `dataChanged`, so a view keeps
/// its selection and its focus. After `DesktopPlaces.rename()`, the row stays and
/// gets the new name. Only a new source model gives a reset.
class MonitorIconsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MonitorIconsModel)
    QML_ELEMENT
    QML_UNCREATABLE("DesktopPlaces.iconsOn() gives it.")
    /// The name of the connector.
    Q_PROPERTY(QString monitor READ monitor CONSTANT)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        /// Where the icon stands, in cells. With a fraction between cells.
        ColumnRole = 0x7fff0000,
        RowRole,
        /// The name for the functions of DesktopPlaces, as exact bytes.
        PlaceNameRole,
    };
    Q_ENUM(Roles)

    /// A step from one icon to another, for the keys.
    enum Step {
        /// The next icon in the order of the columns, from the top left. Thus
        /// these two steps reach each icon.
        Up,
        Down,
        /// The nearest icon in the columns on that side. A step to another row
        /// counts double.
        Left,
        Right,
        /// The two ends of the order of the columns.
        First,
        Last,
    };
    Q_ENUM(Step)

    [[nodiscard]] QString monitor() const;
    /// The row of the icon with this name, or -1. `name` is `placeName`, or
    /// text.
    Q_INVOKABLE [[nodiscard]] int rowOf(const QVariant& name) const;
    /// `placeName` of a row. Undefined for a row that is not there.
    Q_INVOKABLE [[nodiscard]] QVariant nameAt(int row) const;
    /// The row of the icon that a step from `row` reaches, or -1. `Up` and
    /// `Down` stay at the ends. `First` and `Last` need no `row`.
    Q_INVOKABLE [[nodiscard]] int rowBeside(int row, PhosphorShellDesktop::MonitorIconsModel::Step step) const;
    /// The row of the icon that is nearest to this place, or -1.
    Q_INVOKABLE [[nodiscard]] int rowNear(double column, double row) const;
    /// The names of the icons whose place is inside these limits, and not on
    /// them.
    Q_INVOKABLE [[nodiscard]] QVariantList namesBetween(double left, double top, double right, double bottom) const;

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void countChanged();

private:
    friend class DesktopPlaces;

    struct Icon
    {
        QByteArray name;
        double column = 0;
        double row = 0;
        QPersistentModelIndex source;
    };

    MonitorIconsModel(const QString& monitor, const QHash<int, QByteArray>& sourceRoles, QObject* parent);

    /// Removes each row, and takes the roles of another source model.
    void reset(const QHash<int, QByteArray>& sourceRoles);
    /// Gives the icons their new names. Each pair is the old and the new name,
    /// in the order in which the names changed.
    void rename(const QList<std::pair<QByteArray, QByteArray>>& changes);
    /// Removes the icons that are not on this monitor.
    void removeOthers(const ShownIcons& shown, int monitor);
    /// Moves the icons that are here, and adds the new ones.
    void take(const ShownIcons& shown, int monitor);
    /// Gives a change of the source rows from `first` to `last` to the views.
    void sourceChanged(int first, int last, const QList<int>& roles);
    [[nodiscard]] const QHash<QByteArray, int>& rowNumbers() const;

    QString m_monitor;
    QHash<int, QByteArray> m_roles;
    std::vector<Icon> m_icons;
    /// The row of each name. Empty while rows go away.
    mutable QHash<QByteArray, int> m_rowOf;
};

} // namespace PhosphorShellDesktop
