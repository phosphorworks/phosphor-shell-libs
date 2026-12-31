// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The files of a drag for browsers in a sandbox. The portal of these tests is a fake one, on a bus
// of its own: the program starts itself again there. That bus can start no service.

#include "fakeportal.h"
#include "fileids.h"
#include "filetestguard.h"

#include <PhosphorServiceFiles/FileShare.h>

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <chrono>
#include <cstdio>
#include <memory>
#include <stop_token>
#include <thread>

#include <dirent.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace Qt::StringLiterals;

namespace {

constexpr int kTimeoutMs = 30000;
constexpr std::chrono::milliseconds kTestLimit(kTimeoutMs);
/// For a portal that does not answer.
constexpr std::chrono::milliseconds kShortLimit(5000);
/// The bus of the second process has its socket here.
constexpr const char* kSocket = "FILE_SHARE_BUS";

const QString kStart = u"StartTransfer"_s;
const QString kAdd = u"AddFiles"_s;
const QString kStop = u"StopTransfer"_s;

/// Starts this program again on a bus of its own, and gives its exit code.
int runOnOwnBus(const QStringList& arguments)
{
    const QString runner = QStandardPaths::findExecutable(u"dbus-run-session"_s);
    if (runner.isEmpty()) {
        std::puts("SKIP: needs dbus-run-session");
        return 77;
    }
    // The path of a socket must be short.
    const QTemporaryDir folder(u"/tmp/bus-XXXXXX"_s);
    const QString socket = folder.path() + "/bus"_L1;
    QFile settings(folder.path() + "/bus.conf"_L1);
    if (!folder.isValid() || !settings.open(QIODevice::WriteOnly)) {
        return 1;
    }
    settings.write("<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
                   "\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
                   "<busconfig><type>session</type><listen>unix:path="
                   + QFile::encodeName(socket)
                   + "</listen><auth>EXTERNAL</auth>\n"
                     "<policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
                     "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n");
    settings.close();
    qputenv(kSocket, QFile::encodeName(socket));
    return QProcess::execute(
        runner,
        QStringList{"--config-file="_L1 + settings.fileName(), u"--"_s, QCoreApplication::applicationFilePath()}
            + arguments);
}

/// How many files of the folder this program has open.
int openFilesBelow(const QString& folder)
{
    int count = 0;
    const QFileInfoList all =
        QDir(u"/proc/self/fd"_s).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::System);
    for (const QFileInfo& one : all) {
        count += one.symLinkTarget().startsWith(folder + u'/') ? 1 : 0;
    }
    return count;
}

} // namespace

class FileShareTest : public QObject
{
    Q_OBJECT

    const FileTestGuard& m_guard;

public:
    explicit FileShareTest(const FileTestGuard& guard)
        : m_guard(guard)
    {
    }

private:
    [[nodiscard]] QByteArray path(const QByteArray& name) const
    {
        return QFile::encodeName(m_guard.desktop()) + '/' + name;
    }
    void put(const QByteArray& name, const QByteArray& content = "text") const
    {
        m_guard.check(QFile::decodeName(path(name)));
        QFile file(QFile::decodeName(path(name)));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(content) == content.size());
    }
    [[nodiscard]] QStringList idsOf(const QByteArrayList& names) const
    {
        return FileIds::idsIn(QFile::encodeName(m_guard.desktop()), names);
    }

    /// The class with its signals.
    struct Scene
    {
        /// The portal has as much time as the test, so that a slow machine gives no failure.
        explicit Scene(const FileTestGuard& guard, std::chrono::milliseconds portalLimit = kTestLimit)
            : share(portalLimit)
        {
            share.setFolder(guard.desktop());
        }
        FileShare share;
        QSignalSpy keys{&share, &FileShare::keyReady};
        QSignalSpy faults{&share, &FileShare::failed};
    };

private Q_SLOTS:
    void init()
    {
        m_guard.resetDesktop();
        put("a.txt");
        put("b.txt");
    }

    void aDragToAnotherProgram()
    {
        const FakePortal portal;
        QVERIFY(portal.isReady);
        Scene scene(m_guard);
        const QByteArrayList names{"a.txt", "b.txt"};
        const quint64 id = scene.share.prepare(names, idsOf(names));
        QVERIFY(id != 0);
        // Only an empty transfer, with no name and no file.
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        const PortalCall start = portal.object->calls().constFirst();
        QCOMPARE(start.options, (QVariantMap{{u"writable"_s, false}, {u"autostop"_s, false}}));
        QCOMPARE(start.paths, QStringList());
        QCOMPARE(scene.keys.count(), 0);

        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        QCOMPARE(scene.keys.constFirst(), (QVariantList{id, start.key.toUtf8()}));
        QCOMPARE(portal.methods(), (QStringList{kStart, kAdd}));
        const PortalCall add = portal.object->calls().constLast();
        QCOMPARE(add.key, start.key);
        QCOMPARE(add.paths, (QStringList{QFile::decodeName(path("a.txt")), QFile::decodeName(path("b.txt"))}));
        for (const int flags : add.flags) {
            QCOMPARE(flags & (O_ACCMODE | O_PATH), O_RDONLY);
        }
        // The portal keeps the paths. This program keeps no file open.
        QTRY_COMPARE_WITH_TIMEOUT(openFilesBelow(m_guard.desktop()), 0, kTimeoutMs);

        scene.share.share(id); // a second time
        scene.share.end(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd, kStop}), kTimeoutMs);
        QCOMPARE(portal.object->calls().constLast().key, start.key);
        scene.share.end(id);
        // A call after it shows that nothing else was on its way.
        scene.share.prepare(names, idsOf(names));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd, kStop, kStart}), kTimeoutMs);
        QCOMPARE(scene.keys.count(), 1);
        QCOMPARE(scene.faults.count(), 0);
    }

    // The drop was on the own desktop, or the user canceled.
    void aDragThatNeverLeaves()
    {
        const FakePortal portal;
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        scene.share.end(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kStop}), kTimeoutMs);
        scene.share.share(id);
        scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kStop, kStart}), kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
    }

    // The portal is slow, and the drag ends before its first answer.
    void theAnswerComesAfterTheEnd()
    {
        const FakePortal portal;
        portal.object->setAnswers({kStart}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        scene.share.share(id);
        scene.share.end(id);
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kStop}), kTimeoutMs);
        QCOMPARE(portal.object->calls().constLast().key, portal.object->calls().constFirst().key);
        QCOMPARE(scene.keys.count(), 0);
        QCOMPARE(scene.faults.count(), 0);
    }

    // The drag leaves before the transfer is there. The files follow at once.
    void theDragLeavesBeforeTheAnswer()
    {
        const FakePortal portal;
        portal.object->setAnswers({kStart}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        QCOMPARE(portal.methods(), (QStringList{kStart, kAdd}));
    }

    // A key before the portal has all files could give a part of them.
    void noKeyBeforeTheFilesAreThere()
    {
        const FakePortal portal;
        portal.object->setAnswers({kAdd}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd}), kTimeoutMs);
        // The thread of this test goes on while the portal is held.
        QCoreApplication::processEvents();
        QCOMPARE(scene.keys.count(), 0);
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);

        // A key that comes too early would end this wait. The next drag is for it alone, because the wait ends the
        // drag.
        const quint64 next = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(next);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods().count(kAdd), 2, kTimeoutMs);
        QCOMPARE(scene.share.waitForKey(next, 200), QByteArray());
    }

    void theEndWhileThePortalTakesTheFiles()
    {
        const FakePortal portal;
        portal.object->setAnswers({kAdd}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd}), kTimeoutMs);
        scene.share.end(id);
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd, kStop}), kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
        QCOMPARE(scene.faults.count(), 0);
    }

    void thePortalRefuses_data()
    {
        QTest::addColumn<QString>("method");
        QTest::addColumn<QStringList>("calls");
        QTest::newRow("the transfer") << kStart << QStringList{kStart};
        // The files before the bad one are in the transfer, so it must end.
        QTest::newRow("a file") << kAdd << QStringList{kStart, kAdd, kStop};
    }
    void thePortalRefuses()
    {
        QFETCH(const QString, method);
        QFETCH(const QStringList, calls);
        const FakePortal portal;
        portal.object->setAnswers({}, {method});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(scene.faults.constFirst().constFirst().toULongLong(), id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(openFilesBelow(m_guard.desktop()), 0, kTimeoutMs);
        // The next drag is a new try.
        portal.object->setAnswers({}, {});
        scene.share.share(scene.share.prepare({"b.txt"}, idsOf({"b.txt"})));
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        QCOMPARE(portal.methods(), calls + (QStringList{kStart, kAdd}));
    }

    // Something is wrong with such a portal. The transfer must end all the same.
    void aKeyThatIsTooLong()
    {
        const FakePortal portal;
        portal.object->moreOfTheKey = 1024;
        Scene scene(m_guard);
        scene.share.share(scene.share.prepare({"a.txt"}, idsOf({"a.txt"})));
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kStop}), kTimeoutMs);
        QCOMPARE(portal.object->calls().constLast().key, portal.object->calls().constFirst().key);
        QCOMPARE(scene.keys.count(), 0);
    }

    void noPortal_data()
    {
        QTest::addColumn<bool>("isOld");
        QTest::newRow("no service") << false;
        QTest::newRow("an old one with no such interface") << true;
    }
    void noPortal()
    {
        QFETCH(const bool, isOld);
        const auto portal = isOld ? std::make_unique<FakePortal>(FakePortal::Kind::Old) : nullptr;
        Scene scene(m_guard);
        scene.share.share(scene.share.prepare({"a.txt"}, idsOf({"a.txt"})));
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
        QCOMPARE(openFilesBelow(m_guard.desktop()), 0);
    }

    void aPortalThatDoesNotAnswer_data()
    {
        QTest::addColumn<QString>("method");
        QTest::addColumn<QStringList>("calls");
        QTest::newRow("the transfer") << kStart << QStringList{kStart, kStop};
        QTest::newRow("the files") << kAdd << QStringList{kStart, kAdd, kStop};
    }
    void aPortalThatDoesNotAnswer()
    {
        QFETCH(const QString, method);
        QFETCH(const QStringList, calls);
        const FakePortal portal;
        portal.object->setAnswers({method}, {});
        Scene scene(m_guard, kShortLimit);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        // It wakes up while the drag still runs.
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(openFilesBelow(m_guard.desktop()), 0, kTimeoutMs);
        scene.share.end(id);
        scene.share.prepare({"b.txt"}, idsOf({"b.txt"}));
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls + QStringList{kStart}, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
        QCOMPARE(scene.faults.count(), 1);
    }

    void thePortalGoesDuringTheDrag()
    {
        auto portal = std::make_unique<FakePortal>();
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal->methods(), QStringList{kStart}, kTimeoutMs);
        portal.reset();
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
        // It is there again for the next drag.
        portal = std::make_unique<FakePortal>();
        scene.share.share(scene.share.prepare({"a.txt"}, idsOf({"a.txt"})));
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
    }

    // The portal drops the transfers of a program that has left the bus.
    void theOwnerGoes()
    {
        const FakePortal portal;
        auto scene = std::make_unique<Scene>(m_guard);
        scene->share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        const QString sender = portal.object->calls().constFirst().sender;
        const QDBusConnectionInterface* const bus = QDBusConnection::sessionBus().interface();
        QVERIFY(bus->isServiceRegistered(sender));
        scene.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!bus->isServiceRegistered(sender), kTimeoutMs);
    }

    void theNextDragEndsTheLastOne()
    {
        const FakePortal portal;
        portal.object->setAnswers({kStart}, {});
        Scene scene(m_guard);
        const quint64 first = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(first);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        const quint64 second = scene.share.prepare({"b.txt"}, idsOf({"b.txt"}));
        QVERIFY(second != first);
        scene.share.share(second);
        portal.object->gate.release(2);
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        QCOMPARE(scene.keys.constFirst().constFirst().toULongLong(), second);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods().size(), 4, kTimeoutMs);
        const QList<PortalCall> calls = portal.object->calls();
        for (const PortalCall& call : calls) {
            // The first transfer gets no file, and it ends.
            if (call.method == kAdd) {
                QCOMPARE(call.paths, QStringList{QFile::decodeName(path("b.txt"))});
            } else if (call.method == kStop) {
                QCOMPARE(call.key, calls.constFirst().key);
            }
        }
    }

    // The name or the number tells it, so the drag does not offer the format.
    void refusedAtOnce_data()
    {
        QTest::addColumn<QByteArrayList>("names");
        QTest::addColumn<bool>("hasIds");
        QTest::newRow("no file") << QByteArrayList() << true;
        QTest::newRow("not UTF-8") << QByteArrayList{"a.txt", "b\xff"} << true;
        QTest::newRow("an app link") << QByteArrayList{"a.txt", "app.desktop"} << true;
        QTest::newRow("an app link in capitals") << QByteArrayList{"APP.DESKTOP"} << true;
        QTest::newRow("no id") << QByteArrayList{"a.txt"} << false;
        QTest::newRow("a path") << QByteArrayList{"../a.txt"} << true;
        QTest::newRow("the folder") << QByteArrayList{"."} << true;
        QTest::newRow("NUL") << QByteArrayList{QByteArray("a.txt\0b", 7)} << true;
    }
    void refusedAtOnce()
    {
        QFETCH(const QByteArrayList, names);
        QFETCH(const bool, hasIds);
        for (const QByteArray& name : names) {
            if (!name.contains('/') && !name.contains('\0') && name != ".") {
                put(name);
            }
        }
        const FakePortal portal;
        Scene scene(m_guard);
        const QString id = idsOf({"a.txt"}).constFirst();
        const quint64 last = scene.share.prepare({"a.txt"}, {id});
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        QCOMPARE(scene.share.prepare(names, QStringList(names.size(), hasIds ? id : QString())), quint64(0));
        // The drag before it has ended all the same.
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kStop}), kTimeoutMs);
        scene.share.share(last);
        scene.share.share(0);
        scene.share.end(0);
        QCOMPARE(scene.share.prepare({"a.txt", "b.txt"}, {id}), quint64(0));
        QCOMPARE(scene.keys.count() + scene.faults.count(), 0);
    }

    void theMostFiles()
    {
        QByteArrayList names;
        for (int i = 0; i < kMaxSharedFiles; ++i) {
            names.append("file " + QByteArray::number(i));
            put(names.constLast());
        }
        const FakePortal portal;
        Scene scene(m_guard);
        scene.share.share(scene.share.prepare(names, idsOf(names)));
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        // The normal bus lets a message have 16 open files. The key waits for the last message.
        QCOMPARE(portal.methods(), QStringList{kStart} + QStringList(13, kAdd));
        QByteArrayList paths;
        const QList<PortalCall> calls = portal.object->calls();
        for (const PortalCall& call : calls) {
            QVERIFY(call.paths.size() <= 16);
            for (const QString& one : call.paths) {
                paths.append(QFileInfo(one).fileName().toUtf8());
            }
        }
        QCOMPARE(paths, names);
        names.append("a.txt");
        QCOMPARE(scene.share.prepare(names, idsOf(names)), quint64(0));
    }

    // The files need two messages, and the portal has only those of the first one. That is no transfer.
    void theSecondMessage_data()
    {
        QTest::addColumn<QByteArray>("what");
        for (const char* const what : {"refused", "no answer", "the drag ends before it"}) {
            QTest::newRow(what) << QByteArray(what);
        }
    }
    void theSecondMessage()
    {
        QFETCH(const QByteArray, what);
        QByteArrayList names;
        for (int i = 0; i < 20; ++i) {
            names.append("file " + QByteArray::number(i));
            put(names.constLast());
        }
        const FakePortal portal;
        portal.object->setAnswers({kAdd}, {});
        Scene scene(m_guard, what == "no answer" ? kShortLimit : kTestLimit);
        const quint64 id = scene.share.prepare(names, idsOf(names));
        scene.share.share(id);
        // The portal holds the first message.
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd}), kTimeoutMs);
        QCOMPARE(portal.object->calls().constLast().paths.size(), 16);
        QCOMPARE(scene.keys.count(), 0);
        const bool ends = what == "the drag ends before it";
        if (ends) {
            scene.share.end(id);
        } else if (what == "refused") {
            portal.object->setAnswers({}, {kAdd});
        }
        portal.object->gate.release();
        if (what == "refused") {
            // The first message gives no key to a program that asks.
            QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        } else if (what == "no answer") {
            QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd, kAdd}), kTimeoutMs);
            QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
            portal.object->gate.release();
        }
        const QStringList calls = ends ? QStringList{kStart, kAdd, kStop} : QStringList{kStart, kAdd, kAdd, kStop};
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls, kTimeoutMs);
        QCOMPARE(portal.object->calls().constLast().key, portal.object->calls().constFirst().key);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), ends ? 0 : 1, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(openFilesBelow(m_guard.desktop()), 0, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
    }

    // Another program asks for the key while the files are on their way.
    void theWaitForTheKey()
    {
        const FakePortal portal;
        portal.object->setAnswers({kStart, kAdd}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), QStringList{kStart}, kTimeoutMs);
        QElapsedTimer time;
        time.start();
        // The files are not on their way yet, so nothing waits.
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        QVERIFY(time.elapsed() < kTimeoutMs);
        scene.share.share(id);
        portal.object->gate.release(2);
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), portal.object->calls().constFirst().key.toUtf8());
        QCOMPARE(portal.methods(), (QStringList{kStart, kAdd}));
        QCOMPARE(scene.share.waitForKey(id, 0), portal.object->calls().constFirst().key.toUtf8());
        QCOMPARE(scene.share.waitForKey(id + 1, kTimeoutMs), QByteArray());
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        scene.share.end(id);
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        QVERIFY(time.elapsed() < kTimeoutMs);
    }

    // The answer comes after the limit. The drag has no key any more, and the transfer ends.
    void theWaitIsTooLong_data()
    {
        QTest::addColumn<QString>("method");
        QTest::addColumn<QStringList>("calls");
        QTest::newRow("the transfer") << kStart << QStringList{kStart, kStop};
        QTest::newRow("the files") << kAdd << QStringList{kStart, kAdd, kStop};
    }
    void theWaitIsTooLong()
    {
        QFETCH(const QString, method);
        QFETCH(const QStringList, calls);
        const FakePortal portal;
        portal.object->setAnswers({method}, {});
        // Longer than the second wait below, so that a time limit of the portal cannot end that one.
        Scene scene(m_guard, 2 * kTestLimit);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls.first(calls.size() - 1), kTimeoutMs);
        QElapsedTimer time;
        time.start();
        QCOMPARE(scene.share.waitForKey(id, 20), QByteArray());
        QVERIFY(time.durationElapsed() >= std::chrono::milliseconds(20));
        // Only one wait for each drag.
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        QVERIFY(time.elapsed() < kTimeoutMs);
        portal.object->gate.release();
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), calls, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(scene.faults.constFirst().constFirst().toULongLong(), id);
        scene.share.end(id);
        // The next drag tries again.
        portal.object->setAnswers({}, {});
        const quint64 next = scene.share.prepare({"b.txt"}, idsOf({"b.txt"}));
        scene.share.share(next);
        QVERIFY(!scene.share.waitForKey(next, kTimeoutMs).isEmpty());
        QCOMPARE(portal.methods(), calls + (QStringList{kStart, kAdd}));
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
        QCOMPARE(scene.faults.count(), 1);
    }

    // No signal comes for a drag that has ended, also when the signal was on its way.
    void theEndAfterTheWait_data()
    {
        QTest::addColumn<bool>("isNext");
        QTest::newRow("the end") << false;
        QTest::newRow("the next drag") << true;
    }
    void theEndAfterTheWait()
    {
        QFETCH(const bool, isNext);
        const FakePortal portal;
        portal.object->setAnswers({kStart}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QCOMPARE(scene.share.waitForKey(id, 1), QByteArray());
        if (isNext) {
            QVERIFY(scene.share.prepare({"b.txt"}, idsOf({"b.txt"})) != 0);
        } else {
            scene.share.end(id);
        }
        QCoreApplication::processEvents();
        QCOMPARE(scene.faults.count(), 0);
    }

    // The portal hangs in a call with files, for example at a disk that is gone. The next drag closes these files.
    void aPortalThatKeepsTheFiles()
    {
        const FakePortal portal;
        portal.object->setAnswers({kAdd}, {});
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(portal.methods(), (QStringList{kStart, kAdd}), kTimeoutMs);
        // The files of the call are open here and in the portal, which is in this program too.
        const int before = openFilesBelow(m_guard.desktop());
        scene.share.end(id);
        // This drag opens no file, so only those of the portal stay.
        put("link");
        const QStringList ids = idsOf({"link"});
        QVERIFY(QFile::remove(QFile::decodeName(path("link"))));
        scene.share.prepare({"link"}, ids);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(openFilesBelow(m_guard.desktop()) < before, kTimeoutMs);
        // The drag after it works again.
        portal.object->setAnswers({}, {});
        portal.object->gate.release();
        scene.share.share(scene.share.prepare({"b.txt"}, idsOf({"b.txt"})));
        QTRY_COMPARE_WITH_TIMEOUT(scene.keys.count(), 1, kTimeoutMs);
    }

    // The wait ends with the error, and not with the limit.
    void theFailureEndsTheWait_data()
    {
        QTest::addColumn<bool>("hasPortal");
        QTest::newRow("no portal") << false;
        QTest::newRow("the portal refuses the files") << true;
    }
    void theFailureEndsTheWait()
    {
        QFETCH(const bool, hasPortal);
        const auto portal = hasPortal ? std::make_unique<FakePortal>() : nullptr;
        if (portal) {
            portal->object->setAnswers({}, {kAdd});
        }
        Scene scene(m_guard);
        const quint64 id = scene.share.prepare({"a.txt"}, idsOf({"a.txt"}));
        scene.share.share(id);
        QElapsedTimer time;
        time.start();
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        QCOMPARE(scene.share.waitForKey(id, kTimeoutMs), QByteArray());
        QVERIFY(time.elapsed() < kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(scene.keys.count(), 0);
    }

    // Only the look at the file tells it. One such file, and nothing goes to the portal.
    void refusedOnTheDisk_data()
    {
        QTest::addColumn<QByteArray>("what");
        for (const char* const what :
             {"link", "folder", "pipe", "socket", "gone", "another file", "a link in its place", "no right"}) {
            QTest::newRow(what) << QByteArray(what);
        }
    }
    void refusedOnTheDisk()
    {
        QFETCH(const QByteArray, what);
        const QByteArray at = path("x");
        m_guard.check(QFile::decodeName(at));
        if (what == "link") {
            QCOMPARE(::symlink("a.txt", at.constData()), 0);
        } else if (what == "folder") {
            QCOMPARE(::mkdir(at.constData(), 0700), 0);
        } else if (what == "pipe") {
            QCOMPARE(::mkfifo(at.constData(), 0600), 0);
        } else if (what == "socket") {
            const int server = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            // The path of a socket must be short, so the name is relative.
            const QString before = QDir::currentPath();
            QVERIFY(QDir::setCurrent(m_guard.desktop()));
            sockaddr_un address{.sun_family = AF_UNIX, .sun_path = "x"};
            const int bound = ::bind(server, reinterpret_cast<const sockaddr*>(&address), sizeof address);
            QVERIFY(QDir::setCurrent(before));
            ::close(server);
            QCOMPARE(bound, 0);
        } else if (what != "gone") {
            put("x");
        }
        const FakePortal portal;
        Scene scene(m_guard);
        // The id that the model had.
        const QStringList ids = idsOf({"a.txt", what == "gone" || what == "another file" ? "b.txt" : "x"});
        if (what == "a link in its place") {
            QCOMPARE(::rename(at.constData(), path("y").constData()), 0);
            QCOMPARE(::symlink("y", at.constData()), 0);
        } else if (what == "no right") {
            if (::geteuid() == 0) {
                QSKIP("root can read each file");
            }
            QCOMPARE(::chmod(at.constData(), 0), 0);
        }
        const quint64 id = scene.share.prepare({"a.txt", "x"}, ids);
        QVERIFY(id != 0);
        scene.share.share(id);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QVERIFY2(scene.faults.constFirst().at(1).toString().contains(u"\"x\""_s),
                 qPrintable(scene.faults.constFirst().at(1).toString()));
        QCOMPARE(portal.methods(), QStringList());
        QCOMPARE(openFilesBelow(m_guard.desktop()), 0);
    }

    // Two files change their names the whole time, also between the look at a file and its open.
    void twoFilesChangeTheirNames()
    {
        put("a.txt", "mine");
        put("b.txt", "other");
        const FakePortal portal;
        Scene scene(m_guard);
        const QStringList ids = idsOf({"a.txt"});
        // Two times, so that each file has its name again.
        for (int i = 0; i < 2; ++i) {
            if (::renameat2(AT_FDCWD, path("a.txt").constData(), AT_FDCWD, path("b.txt").constData(), RENAME_EXCHANGE)
                != 0) {
                QSKIP("the file system cannot exchange two files");
            }
        }
        const std::jthread changes([a = path("a.txt"), b = path("b.txt")](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                ::renameat2(AT_FDCWD, a.constData(), AT_FDCWD, b.constData(), RENAME_EXCHANGE);
            }
        });
        int shared = 0;
        QElapsedTimer time;
        time.start();
        while (shared < 100 && time.elapsed() < kTimeoutMs) {
            const quint64 id = scene.share.prepare({"a.txt"}, ids);
            scene.share.share(id);
            shared += scene.share.waitForKey(id, kTimeoutMs).isEmpty() ? 0 : 1;
        }
        QCOMPARE(shared, 100);
        const QList<PortalCall> calls = portal.object->calls();
        for (const PortalCall& call : calls) {
            QVERIFY(call.method != kAdd || call.starts == QByteArrayList{"mine"});
        }
    }

    void theHomeFolder()
    {
        const FakePortal portal;
        Scene scene(m_guard);
        scene.share.setFolder(m_guard.home());
        QVERIFY(scene.share.prepare({"a.txt"}, idsOf({"a.txt"})) != 0);
        QTRY_COMPARE_WITH_TIMEOUT(scene.faults.count(), 1, kTimeoutMs);
        QCOMPARE(portal.methods(), QStringList());
    }
};

int main(int argc, char** argv)
{
    if (!qEnvironmentVariableIsSet(kSocket)) {
        const QCoreApplication application(argc, argv);
        return runOnOwnBus(QCoreApplication::arguments().sliced(1));
    }
    const QByteArray socket = qgetenv(kSocket);
    // It must be the bus from above, and never the one of a user.
    if (!socket.startsWith("/tmp/bus-")
        || !qgetenv("DBUS_SESSION_BUS_ADDRESS").startsWith(QByteArray("unix:path=" + socket))) {
        return 1;
    }
    const FileTestGuard guard;
    // Before the bus gets its place, which is outside of the folder of the guard.
    guard.checkEnvironment();
    const QByteArray link = qgetenv("DBUS_SESSION_BUS_ADDRESS").sliced(qstrlen("unix:path="));
    guard.check(QFile::decodeName(link));
    if (::symlink(socket.constData(), link.constData()) != 0) {
        return 1;
    }
    QCoreApplication application(argc, argv);
    FileShareTest test(guard);
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileshare.moc"
