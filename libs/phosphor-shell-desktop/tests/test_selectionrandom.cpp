// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/IconSelection.h>

#include "desk.h"

#include <QRandomGenerator>
#include <QTest>

#include <cstdio>
#include <deque>
#include <set>

using namespace Qt::StringLiterals;

namespace {

using Files = std::map<QByteArray, int>;

/// A folder with a number for each file, the source model that shows it later,
/// and the files that the user chose. It knows which file has which name.
class World
{
public:
    World(quint32 seed, std::chrono::milliseconds wait)
        : random(seed)
        , patience(wait)
    {
        for (const char* const name : {"a", "b", "c", "d"}) {
            disk[name] = ++lastFile;
        }
        source = disk;
        known = disk;
        held = disk;
        QByteArrayList names;
        for (const auto& [name, file] : disk) {
            names.append(name);
        }
        files.replaceAll(names);
        desk = std::make_unique<Desk>(&files, QList{kLaptop, kScreen});
        desk->places->setPatience(patience);
        selection.setPlaces(desk->places.get());
    }

    /// One step. Empty, or what is wrong.
    QByteArray step()
    {
        const int operations = 1 + random.bounded(3);
        for (int i = 0; i < operations; ++i) {
            change();
        }
        if (random.bounded(4) == 0) {
            tellAll();
        }
        // The source can follow later.
        if (random.bounded(5) != 0) {
            show();
        }
        if (random.bounded(4) == 0) {
            tellAll();
        }
        takePicture();
        Desk::settle();
        choose();
        return fault();
    }

    /// The renames that a selected file came through.
    int followed = 0;

private:
    [[nodiscard]] QByteArray anyName()
    {
        return QByteArray(1, char('a' + random.bounded(8)));
    }

    /// A name with a file, or without one. Empty when none was found.
    [[nodiscard]] QByteArray pick(bool isThere)
    {
        for (int i = 0; i < 20; ++i) {
            if (const QByteArray name = anyName(); disk.contains(name) == isThere) {
                return name;
            }
        }
        return {};
    }

    void change()
    {
        const int what = random.bounded(100);
        if (what < 45) {
            rename();
        } else if (what < 60) {
            if (const QByteArray name = pick(true); !name.isEmpty()) {
                tellAbout(name);
                log += " -" + name;
                disk.erase(name);
            }
        } else if (what < 85) {
            if (const QByteArray name = pick(false); !name.isEmpty()) {
                tellAbout(name);
                log += " +" + name;
                disk[name] = ++lastFile;
            }
        } else if (what < 95) {
            const QList<QList<DesktopMonitor>> screens{{},
                                                       {kLaptop},
                                                       {kLaptop, kScreen},
                                                       {resized(kLaptop, 1, 2)},
                                                       {kScreen}};
            const int number = int(random.bounded(screens.size()));
            log += " screens" + QByteArray::number(number);
            desk->places->setMonitors(screens[number]);
        } else if (what < 98) {
            log += " load";
            desk->places->setEntriesComplete(!desk->places->entriesComplete());
        } else if (patience < 1s && random.bounded(2) == 0) {
            log += " wait";
            takePicture();
            QTest::qWait(int(patience.count()) + 2);
            // A renamed file that did not come is not expected any more.
            for (const auto& [name, oldName] : std::exchange(unseen, {})) {
                if (desk->places->entriesComplete()) {
                    held.erase(name);
                }
            }
        }
    }

    void rename()
    {
        const QByteArray from = pick(true);
        const QByteArray to = pick(false);
        if (from.isEmpty() || to.isEmpty()) {
            return;
        }
        tellAbout(from);
        tellAbout(to);
        const int file = disk[from];
        // The app knows only the files that it saw. Another program tells
        // nothing.
        const bool isByApp = known.contains(from) && known[from] == file && random.bounded(5) != 0;
        disk.erase(from);
        disk[to] = file;
        if (!isByApp) {
            log += " ?" + from + to;
            return;
        }
        log += " " + from + to;
        known.erase(from);
        known[to] = file;
        waiting.push_back({from, to, file, ++time});
        if (random.bounded(3) != 0) {
            tellAll();
        }
    }

    struct Rename
    {
        QByteArray from;
        QByteArray to;
        int file = 0;
        int time = 0;
    };

    /// Nobody can tell a file from the one that had its name before.
    struct Double
    {
        int other = 0;
        QByteArray name;
        int time = 0;
    };

    /// The app tells a rename before something else happens to the file.
    void tellAbout(const QByteArray& name)
    {
        if (std::ranges::contains(waiting, name, &Rename::to)) {
            tellAll();
        }
    }

    void tellAll()
    {
        for (const Rename& rename : std::exchange(waiting, {})) {
            log += " !" + rename.from + rename.to;
            // Now it can be known which file is which.
            std::erase_if(looksLike, [&rename](const auto& file) {
                const Double& twin = file.second;
                return twin.time > rename.time
                    && ((twin.other == rename.file && twin.name == rename.from)
                        || (file.first == rename.file && twin.name == rename.to));
            });
            // The icon of the old name stays while a late source still has it
            // and the new name has an icon too.
            const auto late = source.find(rename.from);
            const bool stays = held.contains(rename.to) && late != source.end() && late->second == rename.file;
            if (const auto file = held.find(rename.from); !stays && file != held.end() && file->second == rename.file) {
                held.erase(file);
            }
            held[rename.to] = rename.file;
            toldNames.erase(rename.from);
            toldNames[rename.to] = rename.file;
            if (const auto shown = source.find(rename.to); shown == source.end() || shown->second != rename.file) {
                const auto first = unseen.find(rename.from);
                unseen[rename.to] = first == unseen.end() ? rename.from : first->second;
            }
            unseen.erase(rename.from);
            // The old name of another rename is the name of this file now.
            for (auto& [name, oldName] : unseen) {
                if (name != rename.to && oldName == rename.to) {
                    oldName.clear();
                }
            }
            desk->places->rename(rename.from, rename.to);
        }
    }

    /// The source shows the folder as it is now.
    void show()
    {
        log += " |";
        for (const auto& [name, file] : source) {
            const auto now = disk.find(name);
            // A new file can have the row of the old one.
            if (now == disk.end() || (now->second != file && random.bounded(2) == 0)) {
                files.remove(name);
            }
        }
        for (const auto& [name, file] : disk) {
            if (!files.names().contains(name)) {
                files.add(name);
            }
        }
        // The user chose the icon of an old name, after the app told the
        // rename. Another file with this name looks the same.
        std::erase_if(lateChoices, [this](const auto& choice) {
            const auto& [name, file] = choice;
            const auto now = disk.find(name);
            if (now == disk.end()) {
                return desk->places->entriesComplete(); // or else the icon stays
            }
            if (now->second != file) {
                looksLike.emplace(now->second, Double{file, name, ++time});
            }
            return true;
        });
        source = disk;
        known = disk;
        toldNames.clear();
    }

    /// The places see the source now.
    void takePicture()
    {
        // A name that the source does not show any more is free.
        for (auto& [name, oldName] : unseen) {
            if (!source.contains(oldName)) {
                oldName.clear();
            }
        }
        Files now;
        for (const auto& [name, file] : source) {
            const auto before = held.find(name);
            const bool stays = before != held.end() && before->second == file;
            // A told rename hides the old name until the source follows.
            const bool isLate = !stays && std::ranges::any_of(unseen, [&](const auto& other) {
                return other.second == name && held.at(other.first) == file;
            });
            if (!isLate) {
                now[name] = file;
            }
        }
        for (const auto& [name, file] : now) {
            if (const auto before = held.find(name); before != held.end() && before->second != file) {
                looksLike.emplace(file, Double{before->second, name, ++time});
            }
            unseen.erase(name);
        }
        for (const auto& [name, file] : held) {
            // While the folder loads, no file is gone.
            if (unseen.contains(name) || !desk->places->entriesComplete()) {
                now.emplace(name, file);
            }
        }
        held = std::move(now);
    }

    /// The files that the user can mean with an icon.
    void chooseFile(std::set<int>& chosen, const QByteArray& name)
    {
        if (const auto file = disk.find(name); file != disk.end()) {
            chosen.insert(file->second);
        }
        for (const Files& names : {held, toldNames}) {
            if (const auto file = names.find(name); file != names.end()) {
                chosen.insert(file->second);
            }
        }
        const QByteArray shown = desk->places->iconData(name, "fileName").toByteArray();
        if (const auto file = source.find(shown); file != source.end()) {
            chosen.insert(file->second);
            if (shown == name && !held.contains(name) && !toldNames.contains(name)) {
                lateChoices[name] = file->second;
            }
        }
    }

    void choose()
    {
        const QByteArrayList names = desk->places->iconNames();
        if (names.isEmpty()) {
            return;
        }
        const QByteArray name = names[random.bounded(names.size())];
        const int what = random.bounded(12);
        if (what < 2) {
            // The user works with the stand-in from now on.
            current.merge(standIns);
            standIns.clear();
        }
        if (what == 0) {
            log += " select" + name;
            selected.clear();
            chooseFile(selected, name);
            selection.select({name});
        } else if (what == 1) {
            log += " add" + name;
            chooseFile(selected, name);
            selection.add(name);
        } else if (what == 2) {
            log += " current" + name;
            current.clear();
            standIns.clear();
            chooseFile(current, name);
            selection.setCurrent(name);
        } else if (what == 3) {
            log += " standin" + name;
            chooseFile(standIns, name);
            selection.standIn(name);
        }
    }

    [[nodiscard]] bool isChosen(const std::set<int>& chosen, int file) const
    {
        std::set<int> seen{file};
        std::vector<int> open{file};
        while (!open.empty()) {
            const int next = open.back();
            open.pop_back();
            if (chosen.contains(next)) {
                return true;
            }
            const auto [first, last] = looksLike.equal_range(next);
            for (auto twin = first; twin != last; ++twin) {
                if (seen.insert(twin->second.other).second) {
                    open.push_back(twin->second.other);
                }
            }
        }
        return false;
    }

    [[nodiscard]] QByteArray fault()
    {
        // While the source is late, its names can stand for other files.
        if (source != disk || !waiting.empty()) {
            return {};
        }
        for (const QByteArray& name : selection.names()) {
            const auto file = disk.find(name);
            if (file == disk.end()) {
                // A told rename can show the new name for a moment.
                continue;
            }
            if (!isChosen(selected, file->second)) {
                return "the selection has " + name + " after" + log;
            }
            followed += startNames.emplace(file->second, name).first->second != name ? 1 : 0;
            startNames[file->second] = name;
        }
        if (const auto file = disk.find(selection.current()); file != disk.end()) {
            if (!isChosen(current, file->second) && !isChosen(standIns, file->second)) {
                return "the current icon is " + selection.current() + " after" + log;
            }
            if (current.contains(file->second) && !standIns.contains(file->second)) {
                standIns.clear(); // the current icon is there again
            }
        }
        return {};
    }

    QRandomGenerator random;
    std::chrono::milliseconds patience;
    int lastFile = 0;
    Files disk;
    /// What the source model shows.
    Files source;
    /// What the app knows, with its own renames.
    Files known;
    /// The names that the app told since the source changed last.
    Files toldNames;
    /// The chosen icons whose file has another name already.
    Files lateChoices;
    std::deque<Rename> waiting;
    /// The file that each name stands for, as far as the source and the told
    /// renames show it.
    Files held;
    /// The told names that the source did not show yet, with the old names that
    /// it can still show.
    std::map<QByteArray, QByteArray> unseen;
    std::multimap<int, Double> looksLike;
    int time = 0;
    std::set<int> selected;
    std::set<int> current;
    std::set<int> standIns;
    std::map<int, QByteArray> startNames;
    QByteArray log;

    FilesModel files;
    std::unique_ptr<Desk> desk;
    IconSelection selection;
};

} // namespace

/// The selection against a simple model that knows each file.
class TestSelectionRandom : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// PHOSPHOR_SELECTION_SEEDS gives another number of worlds, and
    /// PHOSPHOR_SELECTION_FIRST another first seed.
    void noOtherFileIsSelected()
    {
        bool isGiven = false;
        const int given = qEnvironmentVariableIntValue("PHOSPHOR_SELECTION_SEEDS", &isGiven);
        const int seeds = isGiven ? given : 100;
        const int first = qEnvironmentVariableIntValue("PHOSPHOR_SELECTION_FIRST");
        int followed = 0;
        for (int seed = first; seed < first + seeds; ++seed) {
            World world(quint32(seed), seed % 2 == 0 ? 5000ms : 5ms);
            for (int step = 0; step < 60; ++step) {
                const QByteArray fault = world.step();
                QVERIFY2(fault.isEmpty(),
                         qPrintable(
                             QStringLiteral("seed %1, step %2: %3").arg(seed).arg(step).arg(QString::fromUtf8(fault))));
            }
            followed += world.followed;
        }
        std::fprintf(stderr, "%d worlds, a selected file got another name %d times\n", seeds, followed);
        // A selection that is always empty has no fault, and is of no use.
        QVERIFY(followed >= seeds);
    }
};

QTEST_MAIN(TestSelectionRandom)
#include "test_selectionrandom.moc"
