// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Which folder icons are on the disk of the desktop, also while a disk hangs.

#include "testmounts.h"
#include "transfertest.h"

#include <PhosphorServiceFiles/SameDiskFolders.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QSocketNotifier>
#include <QTimer>

#include <linux/magic.h>
#include <sys/mount.h>
#include <sys/stat.h>

using namespace PhosphorServiceFiles;
using namespace TestMounts;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;
bool s_hasNamespace = false;

/// Another disk, or a folder on the disk of the desktop.
QByteArray other(const QByteArray& name = {})
{
    return root() + "/other" + (name.isEmpty() ? "" : "/") + name;
}
QByteArray near()
{
    return root() + "/near";
}

quint64 inodeOf(const QByteArray& path)
{
    struct stat info{};
    return ::lstat(path.constData(), &info) == 0 ? info.st_ino : 0;
}

/// Long enough for a loaded computer, and short enough for some failed checks in one run of CTest.
constexpr int kAnswerMs = 20000;

/// Where a disk hangs in the look at an icon.
enum class Hold : quint8 {
    Open, ///< before the look
    LastCheck, ///< after the answer, before the check that the icon is still the same
};

/// Holds each look at some icons, as a disk that hangs. A thread that waits after a failed check goes on at its end.
class Hang
{
    struct Stop
    {
        QSemaphore reached;
        QSemaphore goOn;

        void wait()
        {
            reached.release();
            goOn.acquire();
        }
    };
    const std::shared_ptr<Stop> m_stop = std::make_shared<Stop>();

public:
    Hang() = default;
    Q_DISABLE_COPY_MOVE(Hang)
    ~Hang()
    {
        letGo();
    }

    void hold(const List& icons, Hold where = Hold::Open)
    {
        const QByteArray function = where == Hold::Open ? "openat" : "statx";
        FileCalls::setHook([stop = m_stop, icons, function](const Call& call) {
            if (call.function == function && icons.contains(call.from)) {
                stop->wait();
            }
            return 0;
        });
    }
    /// The first look at the open desktop folder itself.
    void holdFolder(const QByteArray& path)
    {
        FileCalls::setStatError([stop = m_stop, path](const QByteArray& opened, int) {
            if (opened == path) {
                stop->wait();
            }
            return 0;
        });
    }
    /// The next look that hangs is there.
    [[nodiscard]] bool isReached()
    {
        return QTest::qWaitFor(
            [this] {
                return m_stop->reached.tryAcquire();
            },
            kAnswerMs);
    }
    /// The looks that came and that `isReached()` did not count.
    [[nodiscard]] int others() const
    {
        return m_stop->reached.available();
    }
    void letOneGo()
    {
        m_stop->goOn.release();
    }
    void letGo()
    {
        m_stop->goOn.release(1000);
    }
};

/// A mount on a folder that is there.
bool mountOver(const QByteArray& path)
{
    return ::mount("test", path.constData(), "tmpfs", MS_NOSUID | MS_NODEV, "mode=0700") == 0;
}
bool takeMountAway(const QByteArray& path)
{
    return ::umount(path.constData()) == 0;
}

/// Real mounts in the namespace of this process.
int followMounts()
{
    const QByteArray disk = root() + "/disk";
    const QByteArray far = disk + "/far"; // the target of the link
    const QByteArray top = disk + "/top"; // the desktop folder
    const QByteArray mounted = top + "/mounted";
    const auto end = qScopeGuard([&disk] {
        ::umount2(disk.constData(), MNT_DETACH);
        ::umount2(other().constData(), MNT_DETACH);
    });
    CHECK(putFolder(disk) && mountOver(disk) && mountOver(other()) && putFolder(far) && putFolder(mounted)
          && putFolder(top + "/plain"));
    CHECK(putFolder(top + "/bind")
          && ::mount(far.constData(), QByteArray(top + "/bind").constData(), nullptr, MS_BIND, nullptr) == 0);
    CHECK(putLink(top + "/link", far) && putLink(top + "/far link", other()) && listMounts());
    const List all{"bind", "far link", "link", "mounted", "plain"};
    const QStringList ids = FileCalls::idsIn(top, all);
    SameDiskFolders folders;
    folders.setFolder(QFile::decodeName(top));
    const auto comes = [&folders](const List& expected) {
        return QTest::qWaitFor(
            [&] {
                return folders.names() == expected;
            },
            kAnswerMs);
    };
    folders.look(all, ids);
    CHECK(comes({"link", "mounted", "plain"}));

    // It agrees with what a move really does.
    {
        const Actions actions;
        actions->setFolder(QFile::decodeName(top));
        for (const QByteArray& name : all) {
            CHECK(put(top + "/file", "text"));
            const QString id = FileCalls::idAt(top + "/file");
            CHECK(actions.wait(actions->moveInto({"file"}, {id}, name, ids[all.indexOf(name)])).error
                  == FileActionError::NoError);
            const QByteArray moved = top + '/' + name + "/file";
            CHECK(content(moved) == "text" && !exists(top + "/file"));
            CHECK((FileCalls::idAt(moved) == id) == folders.names().contains(name));
            clear(moved);
        }
    }

    // Nobody calls look() here. The target of the link is another disk, and then the old one again.
    CHECK(mountOver(far) && comes({"mounted", "plain"}));
    CHECK(takeMountAway(far) && comes({"link", "mounted", "plain"}));

    // A disk comes to the icon during the look. The answer for the folder below it never counts.
    folders.setFolder(QFile::decodeName(disk));
    folders.setFolder(QFile::decodeName(top));
    CHECK(folders.names().isEmpty());
    Hang hang;
    hang.hold({"mounted"}, Hold::LastCheck);
    bool wasListed = false;
    const auto watch = QObject::connect(&folders, &SameDiskFolders::namesChanged, &folders, [&] {
        wasListed = wasListed || folders.names().contains("mounted");
    });
    folders.look(all, ids);
    CHECK(hang.isReached() && mountOver(mounted));
    hang.letGo();
    CHECK(comes({"link", "plain"}) && !wasListed);
    QObject::disconnect(watch);
    CHECK(takeMountAway(mounted) && comes({"link", "mounted", "plain"}));

    // A disk comes behind the link after the look at it. The object gets the answer and the news of the mount in either
    // order, and the answer never counts.
    for (const bool isToldFirst : {true, false}) {
        folders.setFolder(QFile::decodeName(disk));
        folders.setFolder(QFile::decodeName(top));
        Hang early;
        early.hold({"link"}, Hold::LastCheck);
        folders.look(all, ids);
        CHECK(early.isReached());
        wasListed = false;
        const auto watchLink = QObject::connect(&folders, &SameDiskFolders::namesChanged, &folders, [&] {
            wasListed = wasListed || folders.names().contains("link");
        });
        QFile list(QStringLiteral("/proc/self/mountinfo"));
        CHECK(list.open(QIODevice::ReadOnly));
        QSocketNotifier told(list.handle(), QSocketNotifier::Exception);
        bool isTold = false;
        QObject::connect(&told, &QSocketNotifier::activated, &folders, [&] {
            isTold = true;
            told.setEnabled(false);
        });
        CHECK(mountOver(far));
        if (isToldFirst) {
            CHECK(QTest::qWaitFor(
                [&isTold] {
                    return isTold;
                },
                kAnswerMs));
        }
        early.letGo();
        FileCalls::waitUntilThreadWaits("disk-look"); // the answer is in the queue of this thread now
        CHECK(comes({"mounted", "plain"}) && !wasListed);
        QObject::disconnect(watchLink);
        CHECK(takeMountAway(far) && comes({"link", "mounted", "plain"}));
    }

    // The disk behind the link goes during the look. The answer is old then, and the next look comes by itself.
    CHECK(mountOver(far) && comes({"mounted", "plain"}));
    Hang gone;
    gone.hold({"plain"}, Hold::LastCheck); // the look at the link is before that
    folders.look(all, ids);
    CHECK(gone.isReached() && takeMountAway(far));
    gone.letGo();
    CHECK(comes({"link", "mounted", "plain"}));

    // A disk comes behind the link while the answer for the link is late. The late answer does not count.
    Hang late;
    late.hold({"link"}, Hold::LastCheck);
    folders.look(all, ids);
    CHECK(late.isReached() && comes({"mounted", "plain"}));
    CHECK(mountOver(far) && mountOver(mounted) && comes({"plain"})); // so the new look has begun
    late.hold({"link"}); // the next look finds another disk, so it makes no last check
    late.letOneGo();
    CHECK(late.isReached()); // the next look at the link, so the object has the late answer
    CHECK(folders.names() == List{"plain"});
    late.letGo();
    CHECK(comes({"plain"}));
    return 0;
}

} // namespace

#define NAMES_ARE(expected) QTRY_COMPARE_WITH_TIMEOUT(m_folders->names(), (expected), kAnswerMs)
/// Each look has ended, and the object has each answer.
#define ALL_END() QTRY_VERIFY_WITH_TIMEOUT(!FileCalls::isBusy(), kAnswerMs)

class SameDiskFoldersTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<SameDiskFolders> m_folders;

    void look(const List& icons)
    {
        m_folders->look(icons, idsOf(icons));
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(other());
        clear(near());
        s_guard->resetDesktop();
        QVERIFY(putFolder(other()) && putFolder(near()));
        m_folders = std::make_unique<SameDiskFolders>();
        m_folders->setFolder(QFile::decodeName(desktop()));
    }

    void cleanup()
    {
        m_folders.reset();
        FileCalls::end();
        clear(other());
        clear(near());
    }

    void agreesWithTheMove_data()
    {
        QTest::addColumn<QByteArray>("target"); // empty for a folder on the desktop
        QTest::addColumn<bool>("isSubvolume");
        QTest::addColumn<bool>("isSame");
        QTest::newRow("folder") << QByteArray() << false << true;
        QTest::newRow("link") << near() << false << true;
        QTest::newRow("relative link") << QByteArray("../../near") << false << true;
        QTest::newRow("link to another disk") << other() << false << false;
        QTest::newRow("link to a subvolume") << other() << true << false;
        QTest::newRow("disk mounted on the folder") << QByteArray("mounted") << false << false;
        QTest::newRow("subvolume on the desktop") << QByteArray("mounted") << true << false;
    }

    /// The view says "Move" for a folder of the list. A move there is a rename, and to each other folder it is a copy.
    void agreesWithTheMove()
    {
        QFETCH(QByteArray, target);
        QFETCH(bool, isSubvolume);
        QFETCH(bool, isSame);
        const bool isMounted = target == "mounted";
        QVERIFY(target.isEmpty() || isMounted ? putFolder(at("Icon")) : putLink(at("Icon"), target));
        QVERIFY(put(at("file"), "text"));
        FileCalls::setDisks({{isMounted ? at("Icon") : other(), 77, isSubvolume}});
        QSignalSpy changes(m_folders.get(), &SameDiskFolders::namesChanged);
        QVERIFY(putFolder(at("last")));
        look({"Icon", "last"}); // the answer for "last" comes after the one for the icon
        NAMES_ARE((isSame ? List{"Icon", "last"} : List{"last"}));
        QCOMPARE(changes.size(), isSame ? 2 : 1);

        const quint64 inode = inodeOf(at("file"));
        const Actions actions;
        ENDS(actions.wait(actions->moveInto({"file"}, idsOf({"file"}), "Icon", idOf("Icon"))), NoError);
        QCOMPARE(content(at("Icon/file")), QByteArray("text"));
        QVERIFY(!exists(at("file")));
        QCOMPARE(inodeOf(at("Icon/file")) == inode, isSame);
    }

    void whatIsNoFolder()
    {
        QVERIFY(put(at("file")) && putLink(at("file link"), "file") && putLink(at("dead link"), "nothing")
                && putLink(at("ring"), "ring") && putFolder(at("old")) && putFolder(at("no id"))
                && putFolder(at("last")));
        const List icons{"file", "file link", "dead link", "ring", "old", "no id", "missing", "..", "", "last"};
        QStringList ids;
        for (const QByteArray& name : icons) {
            ids.append(exists(at(name)) && name != "no id" ? idOf(name) : QString());
        }
        ids[4] = idOf("file");
        m_folders->look(icons, ids);
        NAMES_ARE(List{"last"});
        // A list with too few ids is no reason for a crash.
        m_folders->look({"last", "old"}, {idOf("last")});
        ALL_END();
        QCOMPARE(m_folders->names(), List{"last"});
    }

    void sameIconTwice()
    {
        QVERIFY(putFolder(at("a")));
        look({"a", "a"});
        NAMES_ARE((List{"a", "a"}));
    }

    void homeFolderHasNone()
    {
        QVERIFY(putFolder(root() + "/home/a") && putFolder(at("a")));
        look({"a"});
        NAMES_ARE(List{"a"});
        m_folders->setFolder(QDir::homePath());
        QCOMPARE(m_folders->names(), List());
        std::atomic_bool isOpened = false;
        FileCalls::setHook([&isOpened](const Call& call) {
            isOpened = isOpened || (call.function == "openat" && call.from == "a");
            return 0;
        });
        m_folders->look({"a"}, {FileCalls::idAt(root() + "/home/a")});
        FileCalls::waitUntilThreadWaits("disk-look");
        ALL_END();
        QVERIFY(!isOpened);
        QCOMPARE(m_folders->names(), List());
    }

    /// No call waits for the disk. The other icons get their answer, and the late one counts too.
    void oneDiskHangs()
    {
        QVERIFY(putFolder(at("a")) && putFolder(at("hangs")) && putFolder(at("z")));
        Hang hang;
        hang.hold({"hangs"});
        look({"a", "hangs", "z"});
        QCOMPARE(m_folders->names(), List());
        QVERIFY(hang.isReached());
        NAMES_ARE((List{"a", "z"}));
        // A new look does not ask that disk again, and takes no other thread for it.
        look({"a", "hangs", "z"});
        QCOMPARE(m_folders->names(), (List{"a", "z"}));
        QVERIFY(putFolder(at("new")));
        look({"a", "hangs", "new", "z"});
        NAMES_ARE((List{"a", "new", "z"}));
        QCOMPARE(hang.others(), 0);
        hang.letGo();
        NAMES_ARE((List{"a", "hangs", "new", "z"}));
    }

    /// The disk answered before. Now it hangs, so the view must not count on it.
    void anOldAnswerEnds()
    {
        QVERIFY(putFolder(at("a")) && putFolder(at("hangs")));
        look({"hangs", "a"});
        NAMES_ARE((List{"hangs", "a"}));
        Hang hang;
        hang.hold({"hangs"});
        look({"hangs", "a"});
        QCOMPARE(m_folders->names(), (List{"hangs", "a"})); // until the new answer
        NAMES_ARE(List{"a"});
        QVERIFY(hang.isReached());
        hang.letGo();
        NAMES_ARE((List{"hangs", "a"}));
        ALL_END();
        QCOMPARE(hang.others(), 0); // the late answer counts, so there is no second look
    }

    void manyIconsHang_data()
    {
        QTest::addColumn<int>("count");
        QTest::addColumn<bool>("hasOthers");
        QTest::newRow("three") << 3 << true;
        QTest::newRow("four") << 4 << false;
        QTest::newRow("six") << 6 << false;
    }

    /// Each icon that hangs has a thread. With four of them, nothing looks at the others.
    void manyIconsHang()
    {
        QFETCH(int, count);
        QFETCH(bool, hasOthers);
        List icons;
        for (int i = 0; i < count; ++i) {
            icons.append("hangs " + QByteArray::number(i));
            QVERIFY(putFolder(at(icons.last())));
        }
        QVERIFY(putFolder(at("a")));
        look(icons + List{"a"});
        NAMES_ARE(icons + List{"a"});
        Hang hang;
        hang.hold(icons);
        look(icons + List{"a"});
        for (int i = 0; i < qMin(count, 4); ++i) {
            QVERIFY(hang.isReached());
        }
        // Two more looks that hang are the clock: they began later, so the time of the last look above is over.
        SameDiskFolders clock;
        clock.setFolder(m_folders->folder());
        const List hands{"hand 1", "hand 2", "b"};
        for (const QByteArray& name : hands) {
            QVERIFY(putFolder(at(name)));
        }
        hang.hold(icons + List{"hand 1", "hand 2"});
        clock.look(hands, idsOf(hands));
        QTRY_COMPARE_WITH_TIMEOUT(clock.names(), List{"b"}, kAnswerMs);
        QCOMPARE(hang.others(), 2); // the clock has them
        QCOMPARE(m_folders->names(), (hasOthers ? List{"a"} : List()));
        hang.letGo();
        NAMES_ARE(icons + List{"a"});
    }

    /// All old answers end together, also those of the icons whose turn has not come.
    void oldAnswersEndTogether()
    {
        const List icons{"hangs 1", "hangs 2", "z"};
        for (const QByteArray& name : icons) {
            QVERIFY(putFolder(at(name)));
        }
        look(icons);
        NAMES_ARE(icons);
        Hang hang;
        hang.hold(icons);
        QSignalSpy changes(m_folders.get(), &SameDiskFolders::namesChanged);
        look(icons);
        QTimer more; // more calls give no more time
        connect(&more, &QTimer::timeout, this, [this, icons] {
            look(icons);
        });
        more.start(100);
        NAMES_ARE(List());
        more.stop();
        QCOMPARE(changes.size(), 1);
        hang.letGo();
        NAMES_ARE(icons);
    }

    /// Nothing can be known then, and one thread is enough.
    void theDesktopHangs()
    {
        QVERIFY(putFolder(at("a")) && putFolder(at("b")));
        look({"a", "b"});
        NAMES_ARE((List{"a", "b"}));
        Hang hang;
        hang.holdFolder(desktop());
        look({"a", "b"});
        QVERIFY(hang.isReached());
        NAMES_ARE(List());
        look({"b", "a"});
        QCOMPARE(m_folders->names(), List());
        // Two looks that hang in another folder are the clock: they began later, so the limit of the look above is
        // over.
        const List hands{"hand 1", "hand 2", "c"};
        for (const QByteArray& name : hands) {
            QVERIFY(putFolder(near() + '/' + name));
        }
        Hang hand;
        hand.hold({"hand 1", "hand 2"});
        SameDiskFolders clock;
        clock.setFolder(QFile::decodeName(near()));
        clock.look(hands, FileCalls::idsIn(near(), hands));
        QTRY_COMPARE_WITH_TIMEOUT(clock.names(), List{"c"}, kAnswerMs);
        QCOMPARE(hang.others(), 0); // neither the limit nor the second call started a thread
        QCOMPARE(m_folders->names(), List());
        hand.letGo();
        hang.letGo();
        NAMES_ARE((List{"b", "a"}));
    }

    void changeDuringTheLook_data()
    {
        QTest::addColumn<bool>("isLink");
        QTest::addColumn<QByteArray>("change");
        QTest::addColumn<Hold>("where");
        for (const auto& [where, when] : {std::pair(Hold::Open, "before the look"), {Hold::LastCheck, "after it"}}) {
            QTest::addRow("gone, %s", when) << false << QByteArray("gone") << where;
            QTest::addRow("another folder, %s", when) << false << QByteArray("folder") << where;
            QTest::addRow("link to another disk, %s", when) << false << QByteArray("link") << where;
            QTest::addRow("link with another target, %s", when) << true << QByteArray("link") << where;
        }
    }

    /// The answer is for the icon that the user saw. Another one with its name does not get it.
    void changeDuringTheLook()
    {
        QFETCH(bool, isLink);
        QFETCH(QByteArray, change);
        QFETCH(Hold, where);
        FileCalls::setDisks({{other(), 77}});
        QVERIFY((isLink ? putLink(at("Icon"), near()) : putFolder(at("Icon"))) && putFolder(at("last")));
        Hang hang;
        hang.hold({"Icon"}, where);
        bool wasListed = false;
        const auto watch = connect(m_folders.get(), &SameDiskFolders::namesChanged, this, [&] {
            wasListed = wasListed || m_folders->names().contains("Icon");
        });
        look({"Icon", "last"});
        QVERIFY(hang.isReached());
        QVERIFY(::rename(at("Icon").constData(), QByteArray(near() + "/Icon").constData()) == 0);
        QVERIFY(change == "gone" || (change == "link" ? putLink(at("Icon"), other()) : putFolder(at("Icon"))));
        hang.letGo();
        NAMES_ARE(List{"last"});
        ALL_END();
        QVERIFY(!wasListed);
        disconnect(watch);
        // Then the app gives the new row.
        const List icons = change == "gone" ? List{"last"} : List{"Icon", "last"};
        look(icons);
        ALL_END();
        QCOMPARE(m_folders->names(), (change == "folder" ? icons : List{"last"}));
    }

    /// The answer was "same disk". Then another disk came to the target of the link, and the app asked again.
    void lateAnswerAfterANewLook()
    {
        QVERIFY(putLink(at("Icon"), near()) && putFolder(at("a")));
        Hang hang;
        hang.hold({"Icon"}, Hold::LastCheck);
        look({"Icon", "a"});
        QVERIFY(hang.isReached());
        NAMES_ARE(List{"a"}); // from the next thread, so the answer for the icon is late
        FileCalls::setDisks({{near(), 77}}); // the worker waits, so it does not read the list now
        hang.hold({"Icon"}); // the next look finds another disk, so it makes no last check
        look({"Icon", "a"});
        hang.letOneGo();
        QVERIFY(hang.isReached()); // the next look at the icon, so the object has the late answer
        QCOMPARE(m_folders->names(), List{"a"});
        hang.letGo();
        ALL_END();
        QCOMPARE(m_folders->names(), List{"a"});
    }

    /// The other folder has an entry with the same name, and the app gives the row of the old folder for it.
    void lateAnswerForAnotherFolder()
    {
        QVERIFY(putFolder(at("Icon")) && putFolder(at("a")) && putFolder(near() + "/Icon") && putFolder(near() + "/b"));
        Hang hang;
        hang.hold({"Icon"}, Hold::LastCheck);
        look({"Icon", "a"});
        QVERIFY(hang.isReached());
        NAMES_ARE(List{"a"});
        m_folders->setFolder(QFile::decodeName(near()));
        m_folders->look({"Icon", "b"}, {idOf("Icon"), FileCalls::idAt(near() + "/b")});
        NAMES_ARE(List{"b"});
        hang.letGo();
        ALL_END();
        QCOMPARE(m_folders->names(), List{"b"});
    }

    /// The answer "same disk" is of the old icon, and the app gives the row of the new one before it comes.
    void lateAnswerForAnOldIcon()
    {
        FileCalls::setDisks({{other(), 77}});
        QVERIFY(putFolder(at("Icon")) && putFolder(at("last")));
        look({"Icon", "last"});
        NAMES_ARE((List{"Icon", "last"}));
        ALL_END();
        look({"Icon", "last"});
        FileCalls::waitUntilThreadWaits("disk-look"); // the answers are in the queue of this thread now
        QVERIFY(::rename(at("Icon").constData(), QByteArray(near() + "/Icon").constData()) == 0
                && putLink(at("Icon"), other()));
        bool wasListed = false;
        const auto watch = connect(m_folders.get(), &SameDiskFolders::namesChanged, this, [&] {
            wasListed = wasListed || m_folders->names().contains("Icon");
        });
        look({"Icon", "last"});
        QCOMPARE(m_folders->names(), List{"last"}); // at once, because the id is another one
        ALL_END();
        disconnect(watch);
        QCOMPARE(m_folders->names(), List{"last"});
        QVERIFY(!wasListed);
    }

    /// A look mounts no disk. The flags of the calls tell that, because no test can mount on demand.
    void mountsNothing()
    {
        QVERIFY(putFolder(at("folder")) && putFolder(near() + "/in") && putLink(at("link"), near() + "/in"));
        std::atomic_int looks = 0;
        std::atomic_int mounts = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.from == "folder" || call.from == "link" || call.from == "near" || call.from == "in") {
                const bool mountsNone = call.function == "openat"
                    ? (call.flags & (O_PATH | O_NOFOLLOW | O_DIRECTORY)) == (O_PATH | O_NOFOLLOW)
                    : (call.flags & AT_NO_AUTOMOUNT) != 0;
                ++(mountsNone ? looks : mounts);
            }
            // The kernel mounts each disk on the way of a longer path.
            mounts += call.from.contains('/') && call.from != "/" ? 1 : 0;
            return 0;
        });
        look({"folder", "link"});
        NAMES_ARE((List{"folder", "link"}));
        ALL_END();
        QCOMPARE(mounts.load(), 0);
        QCOMPARE(looks.load(), 6); // two at each icon, and one at each folder on the way
    }

    void diskOnDemand_data()
    {
        QTest::addColumn<QByteArray>("target");
        QTest::addColumn<bool>("isAutofs"); // or a folder of a network disk with another disk below it
        for (const auto& [isAutofs, kind] : {std::pair(true, "autofs"), {false, "network disk"}}) {
            QTest::addRow("%s, target", kind) << near() << isAutofs;
            QTest::addRow("%s, on the way", kind) << near() + "/in" << isAutofs;
            QTest::addRow("%s, behind a second link", kind) << other("way") << isAutofs;
        }
    }

    /// The folder of the link needs a disk that is mounted only on demand. No call goes into it, because that mounts.
    void diskOnDemand()
    {
        QFETCH(QByteArray, target);
        QFETCH(bool, isAutofs);
        QVERIFY(putFolder(near() + "/in") && putLink(other("way"), near() + "/in"));
        QVERIFY(putLink(at("link"), target) && putFolder(at("last")) && putFolder(at("icon")));
        if (isAutofs) {
            FileCalls::setDiskKind(AUTOFS_SUPER_MAGIC, near());
        } else {
            FileCalls::setStat([](const QByteArray& path, struct statx& info) {
                info.stx_attributes |= path == near() || path == at("icon") ? STATX_ATTR_AUTOMOUNT : 0;
            });
        }
        std::atomic_int inside = 0;
        FileCalls::setHook([&](const Call& call) {
            inside += call.folder == near() && !call.from.isEmpty() ? 1 : 0;
            return 0;
        });
        const List expected = isAutofs ? List{"icon", "last"} : List{"last"};
        look({"link", "icon", "last"});
        NAMES_ARE(expected);
        ALL_END();
        QCOMPARE(m_folders->names(), expected);
        QCOMPARE(inside.load(), 0);
    }

    /// The path of a link can have links and ".." in it.
    void wayOfALink()
    {
        FileCalls::setDisks({{other("disk"), 77}});
        QVERIFY(putFolder(near() + "/in") && putFolder(other("disk/in")));
        QVERIFY(putLink(other("up"), "../near/./in/") && putLink(other("full"), near()));
        QVERIFY(putLink(near() + "/away", other("disk")));
        QVERIFY(putLink(at("1"), other("up")) && putLink(at("2"), other("full") + "/in/../in"));
        QVERIFY(putLink(at("3"), near() + "/away/in") && putLink(at("4"), near() + "/away/../up"));
        QVERIFY(putLink(at("5"), near() + "/nothing/..") && putLink(at("6"), "."));
        look({"1", "2", "3", "4", "5", "6"});
        NAMES_ARE((List{"1", "2", "4", "6"}));
    }

    /// The end waits for all threads together, and not for the disks.
    void endWhileDisksHang()
    {
        const List icons{"hangs 1", "hangs 2", "hangs 3", "hangs 4"};
        for (const QByteArray& name : icons) {
            QVERIFY(putFolder(at(name)));
        }
        Hang hang;
        hang.hold(icons);
        look(icons);
        for (int i = 0; i < icons.size(); ++i) {
            QVERIFY(hang.isReached());
        }
        QElapsedTimer timer;
        timer.start();
        m_folders.reset(); // it returns, and the threads still hang
        QVERIFY2(timer.elapsed() < 1500, "it waited for one thread after the other"); // each one has 500 ms
        QVERIFY(FileCalls::isBusy());
        QCOMPARE(hang.others(), 0);
        hang.letGo();
        QVERIFY(FileCalls::waitForThreads());
    }

    void anotherFolder()
    {
        QVERIFY(putFolder(at("a")));
        look({"a"});
        NAMES_ARE(List{"a"});
        QSignalSpy folders(m_folders.get(), &SameDiskFolders::folderChanged);
        m_folders->setFolder(QFile::decodeName(desktop()));
        QCOMPARE(m_folders->names(), List{"a"});
        m_folders->setFolder(QFile::decodeName(near()));
        QCOMPARE(m_folders->names(), List());
        QCOMPARE(m_folders->folder(), QFile::decodeName(near()));
        QCOMPARE(folders.size(), 1);
        QVERIFY(putFolder(near() + "/b"));
        m_folders->look({"b"}, {FileCalls::idAt(near() + "/b")});
        NAMES_ARE(List{"b"});
    }

    void realMounts()
    {
        if (!s_hasNamespace) {
            QSKIP("no user namespace here");
        }
        QCOMPARE(followMounts(), 0); // the line of the check is above
    }
};

int main(int argc, char** argv)
{
    // For the real mounts. The mounts of other programs are not seen here, so they start no look.
    s_hasNamespace = enterNamespace();
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    SameDiskFoldersTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_samediskfolders.moc"
