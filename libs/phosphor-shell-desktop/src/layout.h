// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/DesktopMonitor.h>

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>

#include <span>
#include <vector>

/// Where each icon stands: plain data, and functions with no state.
///
/// An icon takes the cell that is nearest to its place, so a place between
/// cells takes one cell too. No two icons take the same one.
namespace PhosphorShellDesktop {

/// The largest number of columns, and of rows, of a monitor.
inline constexpr int kMaxCells = 1000;
/// So many places are kept: those of files that are there, then those of the
/// files that went away last.
inline constexpr int kMaxSavedPlaces = 20000;
/// The largest number of a file that is gone. No program run comes near to it.
inline constexpr qint64 kMaxGoneNumber = 1'000'000'000'000;

/// A place in units of cells, with a fraction when it is between cells.
struct Cell
{
    double column = 0;
    double row = 0;

    bool operator==(const Cell&) const = default;
};

/// The place of an icon on one of the monitors that are there.
struct Placement
{
    int monitor = -1; ///< An index into the monitors, or -1 for no place.
    Cell cell;

    [[nodiscard]] bool isSet() const
    {
        return monitor >= 0;
    }
    bool operator==(const Placement&) const = default;
};

/// A monitor that saved places name. It need not be there now.
struct SavedMonitor
{
    QString identity;
    QString name;
    /// Two monitors had this identity at the same time. The name then tells
    /// which one it was, so it stays.
    bool hadTwin = false;

    bool operator==(const SavedMonitor&) const = default;
};

struct SavedPlace
{
    int monitor = 0; ///< An index into `PlaceBook::monitors`.
    Cell cell;
    /// 0 while the file is there. A file that goes away gets the next number,
    /// so the lowest one went away first. There is no date, because a clock can
    /// be wrong.
    qint64 goneNumber = 0;

    bool operator==(const SavedPlace&) const = default;
};

/// Each saved place, by the exact bytes of the file name.
struct PlaceBook
{
    std::vector<SavedMonitor> monitors;
    QHash<QByteArray, SavedPlace> places;

    bool operator==(const PlaceBook&) const = default;
};

/// The place to 1/1000 of a cell, so that it is the same after a save.
[[nodiscard]] Cell rounded(Cell cell);
/// The whole cell that a place takes.
[[nodiscard]] Cell wholeCell(Cell cell);

/// The monitors by name, after the primary one. When none is primary, the first
/// one is only a stand-in and is not marked. A monitor with no name, or with
/// the name of another one, is left out.
[[nodiscard]] std::vector<DesktopMonitor> orderedMonitors(const QList<DesktopMonitor>& monitors);
/// The index of the monitor that `known[number]` is now, or -1. The identity
/// decides when one monitor has it, but only for one known monitor: the one with
/// the name of that monitor, or else the first one with this identity.
[[nodiscard]] int findMonitor(std::span<const SavedMonitor> known, int number,
                              std::span<const DesktopMonitor> monitors);
/// The index of `monitor` in the book. Adds it when it is not there.
int recordMonitor(PlaceBook& book, std::span<const DesktopMonitor> monitors, int monitor);
/// Takes the present names of the monitors into the book, and marks those that
/// have the same identity now. True when the book changed.
bool refreshMonitors(PlaceBook& book, std::span<const DesktopMonitor> monitors);
/// The index in `after` of the monitor `before[monitor]`, or -1.
[[nodiscard]] int sameMonitor(std::span<const DesktopMonitor> before, int monitor,
                              std::span<const DesktopMonitor> after);

struct LayoutInput
{
    /// From orderedMonitors().
    std::span<const DesktopMonitor> monitors;
    /// The names in their sort order. No two are the same.
    std::span<const QByteArray> entries;
    const PlaceBook& book;
    /// The place that each entry has now. Empty, or one for each entry.
    std::span<const Placement> before;
    bool alignToGrid = true;
    /// False: each valid place of `before` stays, because only files came or
    /// went. True: the grids changed, so saved places come first.
    bool gridsChanged = true;
};

struct Layout
{
    /// One for each entry. An entry with no place does not fit on any monitor.
    std::vector<Placement> places;
    /// The new entries, whose place is to be saved. A saved place is never
    /// replaced here, also when another icon has the cell. A new entry is not
    /// here while the primary monitor or its grid is not known. Its cell is for
    /// this time.
    std::vector<int> toSave;
};

[[nodiscard]] Layout placeEntries(const LayoutInput& input);

/// Fills the columns of each monitor with its entries, in their order.
[[nodiscard]] std::vector<Placement> inOrder(std::span<const DesktopMonitor> monitors,
                                             std::span<const Placement> places);

/// Moves the entries `group` so that the first one goes to `target`. The
/// others keep their distance to it as far as the edges allow. When a cell is
/// taken, the group goes to the nearest place where it fits, or each entry to
/// the nearest free cell. The entries of each monitor are such a group of their
/// own, and the one with the first entry goes first. An entry that is not in
/// the group never moves.
[[nodiscard]] std::vector<Placement> moveGroup(std::span<const DesktopMonitor> monitors,
                                               std::span<const Placement> places, std::span<const int> group,
                                               Placement target, bool alignToGrid);

/// Drops places of files that are gone when there are too many places. The files
/// that went away first lose their place first. True when the book changed.
bool pruneGone(PlaceBook& book);

} // namespace PhosphorShellDesktop
