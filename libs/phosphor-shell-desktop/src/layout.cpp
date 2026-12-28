// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

/// The cells of the monitors, and which entry has each one.
class Board
{
public:
    Board(std::span<const DesktopMonitor> monitors, std::vector<Placement>& places, bool alignToGrid)
        : m_monitors(monitors)
        , m_places(places)
        , m_alignToGrid(alignToGrid)
    {
        m_grids.reserve(monitors.size());
        for (const DesktopMonitor& monitor : monitors) {
            const int cells = monitor.columns * monitor.rows;
            m_grids.push_back({std::vector<int>(std::size_t(cells), -1), cells, 0, 0});
        }
    }

    [[nodiscard]] bool fits(const Placement& place) const
    {
        return place.isSet() && place.cell.column >= 0 && place.cell.row >= 0
            && place.cell.column <= m_monitors[place.monitor].columns - 1
            && place.cell.row <= m_monitors[place.monitor].rows - 1;
    }

    /// `place` must fit.
    [[nodiscard]] bool isFree(const Placement& place) const
    {
        const Cell cell = wholeCell(place.cell);
        return ownerAt(place.monitor, int(cell.column), int(cell.row)) < 0;
    }

    /// Gives the entry its place, when it fits and is free.
    bool put(int entry, const Placement& place)
    {
        if (!fits(place) || !isFree(place)) {
            return false;
        }
        const Cell cell = wholeCell(place.cell);
        Grid& grid = m_grids[place.monitor];
        grid.owners[indexOf(place.monitor, int(cell.column), int(cell.row))] = entry;
        --grid.free;
        m_places[entry] = place;
        return true;
    }

    bool putNearest(int entry, int monitor, const Cell& target)
    {
        const std::optional<Cell> cell = nearest(monitor, target);
        return cell && put(entry, {monitor, *cell});
    }

    [[nodiscard]] int freeOn(int monitor) const
    {
        return m_grids[monitor].free;
    }

    /// The first free cell from the top left, column by column.
    bool putFirst(int entry, int monitor)
    {
        Grid& grid = m_grids[monitor];
        const int rows = m_monitors[monitor].rows;
        const auto cellAt = [rows](int index) {
            return Cell{double(index / rows), double(index % rows)};
        };
        const int count = int(grid.owners.size());
        // Cells only fill up, so the search goes on where the last one ended.
        while (grid.firstClear < count && !isClear(monitor, cellAt(grid.firstClear))) {
            ++grid.firstClear;
        }
        if (grid.firstClear < count) {
            return put(entry, {monitor, cellAt(grid.firstClear)});
        }
        while (grid.firstFree < count && grid.owners[std::size_t(grid.firstFree)] >= 0) {
            ++grid.firstFree;
        }
        return grid.firstFree < count && put(entry, {monitor, cellAt(grid.firstFree)});
    }

private:
    struct Grid
    {
        std::vector<int> owners; ///< Column by column. -1 is a free cell.
        int free = 0;
        int firstClear = 0;
        int firstFree = 0;
    };

    [[nodiscard]] std::size_t indexOf(int monitor, int column, int row) const
    {
        return std::size_t(column) * std::size_t(m_monitors[monitor].rows) + std::size_t(row);
    }

    [[nodiscard]] int ownerAt(int monitor, int column, int row) const
    {
        return m_grids[monitor].owners[indexOf(monitor, column, row)];
    }

    /// Tells if the whole cell is free and no icon between cells covers a part
    /// of it.
    [[nodiscard]] bool isClear(int monitor, const Cell& cell) const
    {
        const int column = int(cell.column);
        const int row = int(cell.row);
        if (ownerAt(monitor, column, row) >= 0) {
            return false;
        }
        if (m_alignToGrid) {
            return true;
        }
        const DesktopMonitor& grid = m_monitors[monitor];
        for (int c = std::max(0, column - 1); c <= std::min(grid.columns - 1, column + 1); ++c) {
            for (int r = std::max(0, row - 1); r <= std::min(grid.rows - 1, row + 1); ++r) {
                const int owner = ownerAt(monitor, c, r);
                if (owner >= 0 && std::abs(m_places[owner].cell.column - column) < 1
                    && std::abs(m_places[owner].cell.row - row) < 1) {
                    return false;
                }
            }
        }
        return true;
    }

    /// The nearest clear cell, or else the nearest free one. For the same
    /// distance, the one further left, then the one further up.
    [[nodiscard]] std::optional<Cell> nearest(int monitor, const Cell& wanted) const
    {
        const DesktopMonitor& grid = m_monitors[monitor];
        if (m_grids[monitor].free == 0) {
            return std::nullopt;
        }
        const Cell target{std::clamp(wanted.column, 0.0, double(grid.columns - 1)),
                          std::clamp(wanted.row, 0.0, double(grid.rows - 1))};
        const Cell center = wholeCell(target);
        const int middleColumn = int(center.column);
        const int middleRow = int(center.row);

        struct Best
        {
            double distance = std::numeric_limits<double>::infinity();
            Cell cell;

            void offer(double newDistance, const Cell& newCell)
            {
                if (newDistance < distance
                    || (newDistance == distance
                        && std::pair(newCell.column, newCell.row) < std::pair(cell.column, cell.row))) {
                    distance = newDistance;
                    cell = newCell;
                }
            }
        };
        Best clear;
        Best free;
        const auto look = [&](int column, int row) {
            if (row < 0 || row >= grid.rows || ownerAt(monitor, column, row) >= 0) {
                return;
            }
            const Cell cell{double(column), double(row)};
            const double x = cell.column - target.column;
            const double y = cell.row - target.row;
            const double distance = x * x + y * y;
            free.offer(distance, cell);
            if (distance <= clear.distance && isClear(monitor, cell)) {
                clear.offer(distance, cell);
            }
        };
        // Ring after ring. A cell of ring n is n - 0.5 cells away or more.
        const int rings = std::max(grid.columns, grid.rows);
        for (int ring = 0; ring < rings; ++ring) {
            const double least = std::max(0.0, ring - 0.5);
            if (least * least > clear.distance) {
                break;
            }
            for (int column = std::max(0, middleColumn - ring);
                 column <= std::min(grid.columns - 1, middleColumn + ring); ++column) {
                if (std::abs(column - middleColumn) == ring) {
                    for (int row = middleRow - ring; row <= middleRow + ring; ++row) {
                        look(column, row);
                    }
                } else {
                    look(column, middleRow - ring);
                    look(column, middleRow + ring);
                }
            }
        }
        return std::isfinite(clear.distance) ? clear.cell : free.cell;
    }

    std::span<const DesktopMonitor> m_monitors;
    std::vector<Placement>& m_places;
    std::vector<Grid> m_grids;
    bool m_alignToGrid;
};

qsizetype countIdentity(std::span<const DesktopMonitor> monitors, const QString& identity)
{
    return std::ranges::count(monitors, identity, &DesktopMonitor::identity);
}

} // namespace

Cell rounded(Cell cell)
{
    return {std::round(cell.column * 1000) / 1000, std::round(cell.row * 1000) / 1000};
}

Cell wholeCell(Cell cell)
{
    return {std::floor(cell.column + 0.5), std::floor(cell.row + 0.5)};
}

std::vector<DesktopMonitor> orderedMonitors(const QList<DesktopMonitor>& monitors)
{
    std::vector<DesktopMonitor> ordered;
    ordered.reserve(std::size_t(monitors.size()));
    for (DesktopMonitor monitor : monitors) {
        if (monitor.name.isEmpty() || std::ranges::contains(ordered, monitor.name, &DesktopMonitor::name)) {
            continue;
        }
        monitor.columns = std::clamp(monitor.columns, 0, kMaxCells);
        monitor.rows = std::clamp(monitor.rows, 0, kMaxCells);
        ordered.push_back(std::move(monitor));
    }
    std::ranges::sort(ordered, [](const DesktopMonitor& a, const DesktopMonitor& b) {
        return a.primary != b.primary ? a.primary : a.name < b.name;
    });
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        ordered[i].primary = ordered[i].primary && i == 0;
    }
    return ordered;
}

int findMonitor(std::span<const SavedMonitor> known, int number, std::span<const DesktopMonitor> monitors)
{
    const SavedMonitor& saved = known[number];
    const auto named = std::ranges::find(monitors, saved.name, &DesktopMonitor::name);
    const int byName = named == monitors.end() ? -1 : int(named - monitors.begin());
    if (saved.identity.isEmpty()) {
        return byName;
    }
    if (byName >= 0 && named->identity == saved.identity) {
        return byName;
    }
    const qsizetype count = countIdentity(monitors, saved.identity);
    if (count == 0) {
        // The monitor can be there and not tell its identity.
        return byName >= 0 && named->identity.isEmpty() ? byName : -1;
    }
    const auto same = std::ranges::find(monitors, saved.identity, &DesktopMonitor::identity);
    if (count > 1) {
        return -1;
    }
    // Two known monitors on one would give two icons the same cell.
    auto owner = std::ranges::find_if(known, [&same](const SavedMonitor& other) {
        return other.identity == same->identity && other.name == same->name;
    });
    if (owner == known.end()) {
        owner = std::ranges::find(known, saved.identity, &SavedMonitor::identity);
    }
    return owner - known.begin() == number ? int(same - monitors.begin()) : -1;
}

int recordMonitor(PlaceBook& book, std::span<const DesktopMonitor> monitors, int monitor)
{
    const DesktopMonitor& present = monitors[monitor];
    for (int i = 0; i < int(book.monitors.size()); ++i) {
        if (book.monitors[i].identity == present.identity && findMonitor(book.monitors, i, monitors) == monitor) {
            return i;
        }
    }
    const bool hasTwin = !present.identity.isEmpty() && countIdentity(monitors, present.identity) > 1;
    book.monitors.push_back({present.identity, present.name, hasTwin});
    return int(book.monitors.size()) - 1;
}

bool refreshMonitors(PlaceBook& book, std::span<const DesktopMonitor> monitors)
{
    bool changed = false;
    for (int i = 0; i < int(book.monitors.size()); ++i) {
        SavedMonitor& saved = book.monitors[i];
        const int monitor = findMonitor(book.monitors, i, monitors);
        if (monitor < 0 || saved.identity.isEmpty() || monitors[monitor].identity != saved.identity) {
            continue;
        }
        const SavedMonitor present{saved.identity, saved.hadTwin ? saved.name : monitors[monitor].name,
                                   saved.hadTwin || countIdentity(monitors, saved.identity) > 1};
        if (present != saved) {
            saved = present;
            changed = true;
        }
    }
    return changed;
}

int sameMonitor(std::span<const DesktopMonitor> before, int monitor, std::span<const DesktopMonitor> after)
{
    if (monitor < 0) {
        return -1;
    }
    std::vector<SavedMonitor> known;
    known.reserve(before.size());
    for (const DesktopMonitor& old : before) {
        known.push_back({old.identity, old.name});
    }
    return findMonitor(known, monitor, after);
}

Layout placeEntries(const LayoutInput& input)
{
    const int count = int(input.entries.size());
    Layout layout;
    layout.places.resize(std::size_t(count));
    Board board(input.monitors, layout.places, input.alignToGrid);

    std::vector<int> presentOf(input.book.monitors.size());
    for (int i = 0; i < int(presentOf.size()); ++i) {
        presentOf[i] = findMonitor(input.book.monitors, i, input.monitors);
    }
    const bool isPrimaryKnown = !input.monitors.empty() && input.monitors[0].primary && input.monitors[0].columns > 0
        && input.monitors[0].rows > 0;
    enum class Home : quint8 {
        None, ///< No place is saved.
        Away, ///< The monitor is not there, or the cell is outside of it.
        Here,
    };
    std::vector<Home> homes(std::size_t(count), Home::None);
    std::vector<Placement> saved; // the cell is set for Away too
    saved.resize(std::size_t(count));
    for (int i = 0; i < count; ++i) {
        const auto place = input.book.places.constFind(input.entries[i]);
        if (place != input.book.places.cend()) {
            saved[i] = {presentOf[place->monitor], input.alignToGrid ? wholeCell(place->cell) : place->cell};
            homes[i] = board.fits(saved[i]) ? Home::Here : Home::Away;
        }
    }

    const auto forEachWithout = [&](auto&& give) {
        for (int i = 0; i < count; ++i) {
            if (!layout.places[i].isSet()) {
                give(i);
            }
        }
    };
    const auto isAtHome = [&](int i) {
        const Placement& now = input.before[i];
        return homes[i] == Home::Here && now.monitor == saved[i].monitor
            && wholeCell(now.cell) == wholeCell(saved[i].cell);
    };
    const auto goHome = [&](int i) {
        if (homes[i] == Home::Here) {
            board.put(i, saved[i]);
        }
    };
    const auto stay = [&](int i) {
        // A cell from the time with no primary monitor does not last.
        if (!input.before.empty() && (homes[i] != Home::None || !isPrimaryKnown)) {
            const Placement& now = input.before[i];
            board.put(i, {now.monitor, input.alignToGrid ? wholeCell(now.cell) : now.cell});
        }
    };

    // Two icons can have the same saved cell, so the one that has it now is
    // the first.
    if (!input.before.empty()) {
        forEachWithout([&](int i) {
            if (isAtHome(i)) {
                goHome(i);
            }
        });
    }
    if (input.gridsChanged) {
        forEachWithout(goHome);
        forEachWithout(stay);
    } else {
        forEachWithout(stay);
        forEachWithout(goHome);
    }
    forEachWithout([&](int i) {
        if (homes[i] == Home::None) {
            return;
        }
        const int own = saved[i].monitor;
        bool found = own >= 0 && board.putNearest(i, own, saved[i].cell);
        for (int monitor = 0; !found && monitor < int(input.monitors.size()); ++monitor) {
            found = board.putNearest(i, monitor, saved[i].cell);
        }
    });
    forEachWithout([&](int i) {
        if (homes[i] != Home::None) {
            return;
        }
        for (int monitor = 0; monitor < int(input.monitors.size()); ++monitor) {
            if (board.putFirst(i, monitor)) {
                if (isPrimaryKnown) {
                    layout.toSave.push_back(i);
                }
                return;
            }
        }
    });
    return layout;
}

std::vector<Placement> inOrder(std::span<const DesktopMonitor> monitors, std::span<const Placement> places)
{
    std::vector<int> next(monitors.size());
    std::vector<Placement> ordered(places.begin(), places.end());
    for (Placement& place : ordered) {
        if (place.isSet()) {
            const int index = next[place.monitor]++;
            const int rows = monitors[place.monitor].rows;
            place.cell = {double(index / rows), double(index % rows)};
        }
    }
    return ordered;
}

namespace {

/// Moves entries that come from one monitor. They are not on the board, and it
/// has a free cell for each one.
void movePart(Board& board, const DesktopMonitor& grid, std::span<const Placement> places, std::span<const int> part,
              const Placement& target)
{
    // The shape of the part, with the first entry at 0, 0.
    const Cell lead = places[part.front()].cell;
    std::vector<Cell> shape;
    shape.reserve(part.size());
    Cell low;
    Cell high;
    for (const int entry : part) {
        const Cell offset{places[entry].cell.column - lead.column, places[entry].cell.row - lead.row};
        shape.push_back(offset);
        low = {std::min(low.column, offset.column), std::min(low.row, offset.row)};
        high = {std::max(high.column, offset.column), std::max(high.row, offset.row)};
    }

    if (high.column - low.column <= grid.columns - 1 && high.row - low.row <= grid.rows - 1) {
        // The limits can cross by a rounding error, which std::clamp() forbids.
        const auto inside = [](double value, double least, double most) {
            return std::max(least, std::min(value, most));
        };
        const Cell anchor{inside(target.cell.column, -low.column, grid.columns - 1 - high.column),
                          inside(target.cell.row, -low.row, grid.rows - 1 - high.row)};
        const auto wishAt = [&](std::size_t i, int column, int row) {
            return Placement{target.monitor,
                             rounded({anchor.column + shape[i].column + column, anchor.row + shape[i].row + row})};
        };
        double best = std::numeric_limits<double>::infinity();
        int bestColumn = 0;
        int bestRow = 0;
        for (int column = -grid.columns; column <= grid.columns; ++column) {
            for (int row = -grid.rows; row <= grid.rows; ++row) {
                const double distance = double(column) * column + double(row) * row;
                if (distance >= best) {
                    continue;
                }
                bool isFree = true;
                for (std::size_t i = 0; isFree && i < shape.size(); ++i) {
                    const Placement wish = wishAt(i, column, row);
                    isFree = board.fits(wish) && board.isFree(wish);
                }
                if (isFree) {
                    best = distance;
                    bestColumn = column;
                    bestRow = row;
                }
            }
        }
        if (std::isfinite(best)) {
            for (std::size_t i = 0; i < shape.size(); ++i) {
                // Two icons between cells can come to one cell by the shift.
                const Placement wish = wishAt(i, bestColumn, bestRow);
                if (!board.put(part[i], wish)) {
                    board.putNearest(part[i], wish.monitor, wish.cell);
                }
            }
            return;
        }
    }

    // The shape does not fit, so each entry finds a cell of its own.
    for (std::size_t i = 0; i < shape.size(); ++i) {
        const Placement wish{target.monitor,
                             rounded({std::clamp(target.cell.column + shape[i].column, 0.0, double(grid.columns - 1)),
                                      std::clamp(target.cell.row + shape[i].row, 0.0, double(grid.rows - 1))})};
        if (!board.put(part[i], wish)) {
            board.putNearest(part[i], wish.monitor, wish.cell);
        }
    }
}

} // namespace

std::vector<Placement> moveGroup(std::span<const DesktopMonitor> monitors, std::span<const Placement> places,
                                 std::span<const int> group, Placement target, bool alignToGrid)
{
    std::vector<Placement> moved(places.begin(), places.end());
    if (group.empty() || target.monitor < 0 || target.monitor >= int(monitors.size())
        || !std::isfinite(target.cell.column) || !std::isfinite(target.cell.row)) {
        return moved;
    }
    const DesktopMonitor& grid = monitors[target.monitor];
    if (grid.columns == 0 || grid.rows == 0) {
        return moved;
    }
    target.cell = {std::clamp(target.cell.column, 0.0, double(grid.columns - 1)),
                   std::clamp(target.cell.row, 0.0, double(grid.rows - 1))};
    if (alignToGrid) {
        target.cell = wholeCell(target.cell);
    }

    std::vector<bool> inGroup(places.size());
    int own = 0;
    for (const int entry : group) {
        inGroup[entry] = true;
        moved[entry] = {};
        own += places[entry].monitor == target.monitor ? 1 : 0;
    }
    Board board(monitors, moved, alignToGrid);
    for (int i = 0; i < int(places.size()); ++i) {
        if (!inGroup[i]) {
            board.put(i, places[i]);
        }
    }

    // The entries of each monitor, in the order of the group. The entries of
    // the target always have a cell. Of the others, only so many move as the
    // target has room for.
    int room = board.freeOn(target.monitor) - own;
    std::vector<std::pair<int, std::vector<int>>> parts;
    for (const int entry : group) {
        const int monitor = places[entry].monitor;
        if (monitor != target.monitor && room-- <= 0) {
            moved[entry] = places[entry];
            continue;
        }
        auto part = std::ranges::find(parts, monitor, &std::pair<int, std::vector<int>>::first);
        if (part == parts.end()) {
            part = parts.insert(part, {monitor, {}});
        }
        part->second.push_back(entry);
    }
    for (const auto& [monitor, part] : parts) {
        movePart(board, grid, places, part, target);
    }
    return moved;
}

bool pruneGone(PlaceBook& book)
{
    if (book.places.size() <= kMaxSavedPlaces) {
        return false;
    }
    std::vector<std::pair<qint64, QByteArray>> gone;
    for (auto place = book.places.cbegin(); place != book.places.cend(); ++place) {
        if (place->goneNumber != 0) {
            gone.emplace_back(place->goneNumber, place.key());
        }
    }
    const std::size_t tooMany = std::min(gone.size(), std::size_t(book.places.size() - kMaxSavedPlaces));
    // With the same number, the same names stay as in placesToText().
    std::ranges::sort(gone, [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first < b.first : a.second > b.second;
    });
    for (std::size_t i = 0; i < tooMany; ++i) {
        book.places.remove(gone[i].second);
    }
    return tooMany > 0;
}

} // namespace PhosphorShellDesktop
