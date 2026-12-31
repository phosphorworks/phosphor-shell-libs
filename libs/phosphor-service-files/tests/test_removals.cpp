// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// An undo and a removal never have the same entry at once, and an undo never waits.

#include "removals.h"

#include <QByteArray>
#include <QSemaphore>
#include <QTest>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

using namespace PhosphorServiceFiles;

namespace {

constexpr int kLimitMs = 20000;

/// A `waitForUndo()` on a thread of its own, so that a wait with no end fails a check and does not
/// stop the test.
class UndoWait
{
public:
    UndoWait(const NodeId& entry, std::function<bool()> shouldStop)
    {
        std::packaged_task<bool()> task([entry, shouldStop = std::move(shouldStop)] {
            return Removals::shared().waitForUndo(entry, shouldStop);
        });
        m_isFree = task.get_future();
        m_thread = std::thread(std::move(task));
    }
    ~UndoWait()
    {
        if (m_thread.joinable()) {
            m_thread.detach(); // it ends with the mark
        }
    }
    Q_DISABLE_COPY_MOVE(UndoWait)

    /// "free", "stopped", or "no end" after the time limit.
    QByteArray end()
    {
        if (m_isFree.wait_for(std::chrono::milliseconds(kLimitMs)) != std::future_status::ready) {
            return "no end";
        }
        m_thread.join();
        return m_isFree.get() ? "free" : "stopped";
    }

private:
    std::future<bool> m_isFree;
    std::thread m_thread;
};

/// The end of a wait that must stop at once.
QByteArray waitOf(const NodeId& entry)
{
    return UndoWait(entry,
                    [] {
                        return true;
                    })
        .end();
}

} // namespace

class RemovalsTest : public QObject
{
    Q_OBJECT

    static NodeId idOf(int number)
    {
        NodeId id;
        id.inode = quint64(number);
        return id;
    }

private Q_SLOTS:
    void aMarkStopsEachRemoval()
    {
        Removals& removals = Removals::shared();
        const NodeId entry = idOf(1);
        {
            const UndoMark mark(entry);
            QVERIFY(mark.isSet());
            QVERIFY(!removals.begin(entry) && !removals.hide(entry));
            QVERIFY(!removals.isRunning(entry) && !removals.isHidden(entry));
            QCOMPARE(waitOf(entry), QByteArray("stopped"));
            QCOMPARE(waitOf(idOf(2)), QByteArray("free"));
            // Another entry is free.
            QVERIFY(removals.begin(idOf(2)));
            removals.end(idOf(2));
        }
        QCOMPARE(waitOf(entry), QByteArray("free"));
        QVERIFY(removals.begin(entry));
        removals.end(entry);
    }

    /// The user cancels while the wait runs, and the undo goes on.
    void aStopEndsTheWait()
    {
        struct Stop
        {
            QSemaphore asked;
            std::atomic<bool> isSet = false;
        };
        const auto stop = std::make_shared<Stop>(); // a wait with no end can be there after the test
        const NodeId entry = idOf(5);
        const UndoMark mark(entry);
        QVERIFY(mark.isSet());
        UndoWait wait(entry, [stop] {
            stop->asked.release();
            return stop->isSet.load();
        });
        const bool isAsked = stop->asked.tryAcquire(1, kLimitMs);
        stop->isSet = true;
        QVERIFY2(isAsked, "the wait for the undo does not ask for a stop");
        QCOMPARE(wait.end(), QByteArray("stopped"));
    }

    /// The end of the undo ends the wait.
    void theEndOfTheUndoEndsTheWait()
    {
        const auto asked = std::make_shared<QSemaphore>();
        const NodeId entry = idOf(6);
        std::optional<UndoMark> mark(entry);
        QVERIFY(mark->isSet());
        UndoWait wait(entry, [asked] {
            asked->release();
            return false;
        });
        const bool isAsked = asked->tryAcquire(1, kLimitMs);
        mark.reset();
        QVERIFY(isAsked);
        QCOMPARE(wait.end(), QByteArray("free"));
    }

    void aRemovalStopsTheMark()
    {
        Removals& removals = Removals::shared();
        const NodeId entry = idOf(3);
        QVERIFY(removals.begin(entry));
        {
            const UndoMark mark(entry);
            QVERIFY(!mark.isSet());
            QCOMPARE(waitOf(entry), QByteArray("free"));
        }
        removals.end(entry);
        QVERIFY(removals.hide(entry));
        {
            const UndoMark mark(entry);
            QVERIFY(!mark.isSet());
            QCOMPARE(waitOf(entry), QByteArray("free"));
        }
        removals.show(entry);
        QVERIFY(UndoMark(entry).isSet());
    }

    /// Two undos can have an entry with the same id. The end of one is not the end of the other.
    void twoMarks()
    {
        const NodeId entry = idOf(4);
        std::optional<UndoMark> first(entry);
        const UndoMark second(entry);
        first.reset();
        QCOMPARE(waitOf(entry), QByteArray("stopped"));
    }
};

QTEST_GUILESS_MAIN(RemovalsTest)
#include "test_removals.moc"
