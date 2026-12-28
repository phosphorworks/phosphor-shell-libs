// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "placewriter.h"
#include "testhome.h"

#include <QElapsedTimer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <atomic>

using namespace PhosphorShellDesktop;
using namespace std::chrono_literals;

/// A disk that hangs until the test lets a write go on. The thread of the
/// writer can live longer than a test, so both own it.
struct SlowDisk
{
    QSemaphore started;
    QSemaphore mayEnd;
    QSemaphore ended;
    std::atomic<int> running = 0;
    std::atomic<int> most = 0;
    std::atomic<int> last = -1;

    static PlaceWriter::Save save(const std::shared_ptr<SlowDisk>& disk)
    {
        return [disk](PlaceFile& file, const PlaceBook& book) -> std::expected<QString, QString> {
            disk->most = std::max(disk->most.load(), ++disk->running);
            disk->started.release();
            disk->mayEnd.acquire();
            disk->last = int(book.places.size());
            --disk->running;
            disk->ended.release();
            return file.path;
        };
    }
};

class TestPlaceWriter : public QObject
{
    Q_OBJECT

private:
    TestHome m_home;

    static PlaceBook bookOf(int count)
    {
        PlaceBook book{{{QStringLiteral("A"), QStringLiteral("DP-1")}}, {}};
        for (int i = 0; i < count; ++i) {
            book.places.insert("f" + QByteArray::number(i), {0, {double(i), 0}});
        }
        return book;
    }

    static std::shared_ptr<PlaceFile> fileAt(const QString& path)
    {
        auto file = std::make_shared<PlaceFile>();
        file->path = path;
        return file;
    }

private Q_SLOTS:
    void writesAndTells()
    {
        const auto file = fileAt(m_home.path(QStringLiteral("p.json")));
        PlaceWriter writer;
        QSignalSpy spy(&writer, &PlaceWriter::ended);
        QVERIFY(writer.wait(0ms));
        writer.write(file, bookOf(2));
        QTRY_COMPARE(spy.size(), 1);
        QVERIFY(writer.wait(10s));
        const std::vector<PlaceWriter::Result> results = writer.takeResults();
        QCOMPARE(results.size(), 1U);
        QVERIFY(results[0].outcome);
        QCOMPARE(parsePlaces(readPlaceFile(file->path).value()).book, bookOf(2));
        // A second write starts a thread again.
        writer.write(file, bookOf(3));
        QVERIFY(writer.wait(10s));
        QCOMPARE(parsePlaces(readPlaceFile(file->path).value()).book, bookOf(3));
        QVERIFY(writer.takeResults()[0].file == file);
        QVERIFY(writer.takeResults().empty());
    }

    void theNewestPlacesAreTheLastOnes()
    {
        const auto disk = std::make_shared<SlowDisk>();
        PlaceWriter writer(SlowDisk::save(disk));
        const auto one = fileAt(QStringLiteral("one"));
        const auto two = fileAt(QStringLiteral("two"));
        writer.write(one, bookOf(1));
        disk->started.acquire();
        writer.write(one, bookOf(2));
        writer.write(two, bookOf(9));
        writer.write(one, bookOf(3));
        writer.write(two, bookOf(5));
        disk->mayEnd.release(3);
        QVERIFY(writer.wait(10s));
        const std::vector<PlaceWriter::Result> results = writer.takeResults();
        QCOMPARE(results.size(), 3U); // the older places that waited are left out
        QCOMPARE(results[1].outcome.value(), QStringLiteral("one"));
        QCOMPARE(results[2].outcome.value(), QStringLiteral("two"));
        QCOMPARE(disk->last.load(), 5);
        QCOMPARE(disk->most.load(), 1);
    }

    void aDiskThatHangsDoesNotStopTheProgram()
    {
        const auto disk = std::make_shared<SlowDisk>();
        QElapsedTimer timer;
        {
            PlaceWriter writer(SlowDisk::save(disk));
            const auto file = fileAt(QStringLiteral("one"));
            timer.start();
            writer.write(file, bookOf(1));
            disk->started.acquire();
            writer.write(file, bookOf(2));
            QVERIFY(timer.elapsed() < 400); // a write does not wait
            timer.start();
            QVERIFY(!writer.wait(PlaceWriter::patience));
            QVERIFY(!writer.wait(PlaceWriter::patience));
        }
        // One wait of 500 ms for all of it.
        const qint64 took = timer.elapsed();
        QVERIFY2(took >= 450 && took < 950, QByteArray::number(took).constData());
        // The thread goes on alone, with the newest places last.
        disk->mayEnd.release(2);
        disk->ended.acquire(2);
        QCOMPARE(disk->last.load(), 2);
    }

    void shortWaitsAreNotTheLongOne()
    {
        const auto disk = std::make_shared<SlowDisk>();
        PlaceWriter writer(SlowDisk::save(disk));
        writer.write(fileAt(QStringLiteral("one")), bookOf(1));
        QVERIFY(!writer.wait(0ms));
        QVERIFY(!writer.wait(50ms));
        {
            const std::jthread later([disk] {
                std::this_thread::sleep_for(100ms);
                disk->mayEnd.release();
            });
            QVERIFY(writer.wait(PlaceWriter::patience));
        }
        // Short waits for one write add up to a long one.
        writer.write(fileAt(QStringLiteral("one")), bookOf(2));
        for (int i = 0; i < 6; ++i) {
            QVERIFY(!writer.wait(PlaceWriter::patience / 5));
        }
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!writer.wait(PlaceWriter::patience));
        QVERIFY(timer.elapsed() < 250);
        disk->mayEnd.release();
        QTRY_VERIFY(writer.wait(PlaceWriter::patience));
    }

    void aDiskThatWorksAgainIsWaitedForAgain()
    {
        const auto disk = std::make_shared<SlowDisk>();
        PlaceWriter writer(SlowDisk::save(disk));
        const auto file = fileAt(QStringLiteral("one"));
        writer.write(file, bookOf(1));
        QVERIFY(!writer.wait(PlaceWriter::patience));
        disk->mayEnd.release();
        disk->ended.acquire();
        QTRY_VERIFY(writer.wait(0ms));
        writer.write(file, bookOf(2));
        std::jthread later([disk] {
            std::this_thread::sleep_for(50ms);
            disk->mayEnd.release();
        });
        QVERIFY(writer.wait(10s));
        QCOMPARE(disk->last.load(), 2);
    }
};

QTEST_GUILESS_MAIN(TestPlaceWriter)
#include "test_placewriter.moc"
