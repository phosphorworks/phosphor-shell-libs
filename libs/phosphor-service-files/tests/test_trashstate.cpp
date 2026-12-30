// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The number of the entries in the trash, in the temporary folder of
// FileTestGuard.

#include "filecalls.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/TrashState.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {
const FileTestGuard* s_guard = nullptr;
constexpr int kTimeoutMs = 30000;
/// The ids of entries of the desktop folder, as the model gives them.
QStringList idsOf(const QByteArrayList& names)
{
    return FileCalls::idsIn(desktop(), names);
}

} // namespace

#define COUNT_IS(state, expected) QTRY_COMPARE_WITH_TIMEOUT((state).count(), qint64(expected), kTimeoutMs)

class TrashStateTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(root() + "/home/.local");
        clear(root() + "/usb");
        s_guard->resetDesktop();
    }

    void cleanup()
    {
        FileCalls::end();
        s_guard->setDisks({});
    }

    void countsEntriesAndNotInfoFiles()
    {
        QVERIFY(putTrashed(trash(), "a") && putTrashed(trash(), ".hidden") && put(trash() + "/files/no info")
                && put(trash() + "/info/no entry.trashinfo") && putFolder(trash() + "/files/folder/inner"));
        TrashState state;
        QSignalSpy counts(&state, &TrashState::countChanged);
        QSignalSpy empties(&state, &TrashState::isEmptyChanged);
        QVERIFY(state.isEmpty());
        COUNT_IS(state, 4);
        QVERIFY(!state.isEmpty());
        QCOMPARE(counts.size(), 1);
        QCOMPARE(empties.size(), 1);
    }

    void countsEntriesWithNoInfoFolder()
    {
        QVERIFY(putFolder(trash() + "/files") && put(trash() + "/files/a"));
        TrashState state;
        COUNT_IS(state, 1);
        QVERIFY(!exists(trash() + "/info"));
    }

    void followsOtherPrograms()
    {
        QVERIFY(putTrashed(trash(), "a"));
        TrashState state;
        COUNT_IS(state, 1);
        QSignalSpy empties(&state, &TrashState::isEmptyChanged);
        QVERIFY(putTrashed(trash(), "b"));
        COUNT_IS(state, 2);
        clear(trash() + "/files/b");
        COUNT_IS(state, 1);
        QCOMPARE(empties.size(), 0);
        clear(trash());
        COUNT_IS(state, 0);
        QCOMPARE(empties.size(), 1);
        QVERIFY(putTrashed(trash(), "c"));
        COUNT_IS(state, 1);
    }

    /// Not even the folder for the data of the programs is there.
    void trashThatComesLater()
    {
        TrashState state;
        QTest::qWait(300);
        QCOMPARE(state.count(), qint64(0));
        QVERIFY(putTrashed(trash(), "a"));
        COUNT_IS(state, 1);
    }

    void disksComeAndGo()
    {
        const QByteArray top = root() + "/usb";
        const QByteArray user = QByteArray::number(::getuid());
        QVERIFY(putTrashed(top + "/.Trash-" + user, "a") && putTrashed(trash(), "home"));
        FileCalls::setDisks({{top, 902}});
        TrashState state;
        COUNT_IS(state, 1);
        s_guard->setDisks({{QFile::decodeName(top), 902}});
        COUNT_IS(state, 2);
        // The shared folder counts only with its sticky bit.
        QVERIFY(putFolder(top + "/.Trash") && putTrashed(top + "/.Trash/" + user, "b"));
        QTest::qWait(300);
        QCOMPARE(state.count(), qint64(2));
        QVERIFY(::chmod(QByteArray(top + "/.Trash").constData(), 01777) == 0);
        COUNT_IS(state, 3);
        s_guard->setDisks({});
        COUNT_IS(state, 1);
    }

    /// One disk with two mounts has one trash.
    void trashWithTwoPathsCountsOnce()
    {
        const QByteArray top = root() + "/usb";
        QVERIFY(putTrashed(top + "/.Trash-" + QByteArray::number(::getuid()), "a"));
        s_guard->setDisks({{QFile::decodeName(top), 902}, {QFile::decodeName(top), 903}});
        TrashState state;
        COUNT_IS(state, 1);
        QTest::qWait(200);
        QCOMPARE(state.count(), qint64(1));
    }

    void linksAreNotCounted()
    {
        const QByteArray other = root() + "/usb";
        QVERIFY(putTrashed(other, "a") && putFolder(root() + "/home/.local/share") && putLink(trash(), other));
        TrashState state;
        QTest::qWait(300);
        QCOMPARE(state.count(), qint64(0));
    }

    void followsTheActions()
    {
        TrashState state;
        Actions actions;
        QVERIFY(put(desktop() + "/a") && put(desktop() + "/b"));
        QCOMPARE(actions.wait(actions->moveToTrash({"a", "b"}, idsOf({"a", "b"}))).error, FileActionError::NoError);
        COUNT_IS(state, 2);
        QCOMPARE(actions.wait(actions->undo()).error, FileActionError::NoError);
        COUNT_IS(state, 0);
        QCOMPARE(actions.wait(actions->moveToTrash({"a", "b"}, idsOf({"a", "b"}))).error, FileActionError::NoError);
        COUNT_IS(state, 2);
        QCOMPARE(actions.empty().error, FileActionError::NoError);
        COUNT_IS(state, 0);
    }

    /// The disk hangs. The thread of the interface goes on.
    void readsInAThreadOfItsOwn()
    {
        QSemaphore started;
        QSemaphore goOn;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "openat") {
                started.release();
                goOn.acquire();
            }
            return 0;
        });
        QElapsedTimer timer;
        bool isStarted = false;
        {
            TrashState state;
            isStarted = started.tryAcquire(1, kTimeoutMs);
            timer.start();
        }
        const qint64 elapsed = timer.elapsed();
        goOn.release(10000);
        FileCalls::end(); // the thread uses the semaphores of this test
        QVERIFY(isStarted);
        QVERIFY2(elapsed < kTimeoutMs, qPrintable(QString::number(elapsed)));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TrashStateTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_trashstate.moc"
