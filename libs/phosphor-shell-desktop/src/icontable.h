// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "layout.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QDeadlineTimer>
#include <QHash>
#include <QList>
#include <QModelIndex>
#include <QPersistentModelIndex>
#include <QString>

#include <chrono>
#include <utility>
#include <vector>

namespace PhosphorShellDesktop {

/// One row of the source model.
using SourceRow = std::pair<QByteArray, QModelIndex>;

/// The known entries with their present and saved places. It gives no signal
/// and touches no file. DesktopPlaces owns it.
struct IconTable
{
    struct Entry
    {
        QByteArray name;
        Placement place;
        /// Not valid while the source does not show the entry.
        QPersistentModelIndex source;
        /// Until when expect() can still give it a place.
        QDeadlineTimer newUntil;
    };

    struct Rename
    {
        QByteArray to;
        QDeadlineTimer deadline;
        /// The row of the old name. A new file can have this name again, in
        /// another row.
        QPersistentModelIndex oldRow;
        /// `oldRow` was set, so another row is another file.
        bool sawOldRow = false;
        /// Both names have an icon. They stay two icons until the old name
        /// goes away.
        bool isReplace = false;
    };

    struct Expected
    {
        QString monitor;
        Cell cell;
        QDeadlineTimer deadline;
    };

    /// The last place of an entry that went away just now.
    struct Left
    {
        Placement place;
        QDeadlineTimer deadline;
    };

    /// Where each icon was with these monitors, for the time they come back.
    struct Picture
    {
        std::vector<DesktopMonitor> monitors;
        QHash<QByteArray, Placement> places;
    };

    explicit IconTable(PlaceBook saved = {}, std::chrono::milliseconds wait = std::chrono::seconds(5));

    /// How long a rename and an expected file wait for the source.
    std::chrono::milliseconds patience;

    PlaceBook book;
    /// The book has something that the file does not have.
    bool bookChanged = false;
    /// Each entry was compared with the book since the book was read.
    bool bookIsChecked = false;
    /// The number of the files that went away last.
    qint64 lastGone = 0;

    /// The monitors and the setting that `entries` stand for.
    std::vector<DesktopMonitor> monitors;
    bool align = true;
    /// In the sort order. With automatic arrangement too, these are the places
    /// without it.
    std::vector<Entry> entries;
    QHash<QByteArray, int> indexOf;
    std::vector<Picture> pictures;

    // What waits for the source.
    QHash<QByteArray, Rename> renames;
    QHash<QByteArray, Expected> expected;
    QHash<QByteArray, Left> left;

    // One update: these functions in this order.
    void dropExpired();
    /// True when the grids are not the same as before.
    bool takeGrids(const QList<DesktopMonitor>& given, bool alignToGrid);
    /// With `isComplete` false, no entry comes or goes. A source with no rows
    /// can be a folder that is not there, so it drops no saved place.
    void takeRows(std::vector<SourceRow> rows, bool isComplete);
    void placeAll(bool gridsChanged);
    /// The time until a rename is over, or -1.
    [[nodiscard]] qint64 nextUpdate() const;

    // What the user and the app do.
    /// True when an icon moved. `isComplete` as for takeRows().
    bool move(const QByteArrayList& names, Placement target, bool onlyFromOthers, bool isComplete);
    void sortOnce();
    void cleanUp();
    void rename(const QByteArray& from, const QByteArray& to);
    void expect(const QByteArray& name, const QString& monitor, Cell cell);

    /// The index of the monitor with this connector name, or -1.
    [[nodiscard]] int monitorNamed(const QString& name) const;

private:
    [[nodiscard]] std::vector<Placement> places() const;
    [[nodiscard]] bool isTaken(const Placement& place) const;
    void renumber();
    void savePlace(const Entry& entry);
    /// The files that are gone lose their saved place when one of these entries
    /// has the same cell now. Not those that a rename or expect() waits for.
    void dropGoneUnder(const std::vector<int>& moved);
    bool saveExpected(const QByteArray& name, const Expected& place);
    void want(const QByteArray& name, const Expected& wanted);
    void carry(const QByteArray& from, const QByteArray& to);
    [[nodiscard]] QByteArray renamed(QByteArray name) const;
    void settleRenames(const QHash<QByteArray, QModelIndex>& present);
    void takeEntries(const std::vector<SourceRow>& rows, bool isComplete);
    /// Marks a saved place whose file is gone.
    void markGone(SavedPlace& place, qint64 number);
};

} // namespace PhosphorShellDesktop
