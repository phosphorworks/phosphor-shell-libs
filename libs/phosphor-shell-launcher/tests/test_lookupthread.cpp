// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The thread that looks up an app. A semaphore takes the place of a disk that
// does not answer.

#include "lookupthread_p.h"

#include <QCoreApplication>
#include <QSemaphore>
#include <QTest>
#include <QTimer>

#include <memory>
#include <optional>
#include <vector>

using namespace PhosphorShellLauncher;
using namespace PhosphorShellLauncher::Private;

namespace {

/// A look-up that waits until the test lets it go on.
struct Gate
{
    QSemaphore open;
    QSemaphore ended;
};

QFuture<LookUpResult> lookUpBehind(const std::shared_ptr<Gate>& gate)
{
    return runInAThread([gate]() -> LookUpResult {
        gate->open.acquire();
        gate->ended.release();
        return std::unexpected(StartFailure{.reason = QStringLiteral("the look-up")});
    });
}

class App : public QCoreApplication
{
public:
    using QCoreApplication::QCoreApplication;

    [[nodiscard]] int watchers() const
    {
        return receivers(SIGNAL(aboutToQuit())) + receivers(SIGNAL(destroyed(QObject*)));
    }
};

/// What a look-up told when its application object was gone.
std::optional<QString> endWithoutApplication;

} // namespace

class LookUpThreadTest : public QObject
{
    Q_OBJECT

private:
    [[nodiscard]] static int watchers()
    {
        return static_cast<App*>(QCoreApplication::instance())->watchers();
    }

private Q_SLOTS:
    void theCallerDoesNotWait()
    {
        const int before = watchers();
        const auto gate = std::make_shared<Gate>();
        const QFuture<LookUpResult> future = lookUpBehind(gate);
        QVERIFY(!future.isFinished());
        QCOMPARE(watchers(), before + 2);
        gate->open.release();
        QTRY_VERIFY(future.isFinished());
        QCOMPARE(future.result().error().reason, QStringLiteral("the look-up"));
        // A shell starts many apps in its life.
        QCOMPARE(watchers(), before);
    }

    void quitEndsTheLookUp()
    {
        const auto gate = std::make_shared<Gate>();
        const QFuture<LookUpResult> future = lookUpBehind(gate);
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        QCoreApplication::exec();
        const bool isOver = future.isFinished();
        gate->open.release(); // the disk answers after all
        QVERIFY(isOver);
        QCOMPARE(future.result().error().reason, QStringLiteral("The program quits"));

        QVERIFY(gate->ended.tryAcquire(1, 10000));
        QTRY_COMPARE(gate.use_count(), 1L); // the thread has ended
        QCOMPARE(future.resultCount(), 1);
        QCOMPARE(future.result().error().reason, QStringLiteral("The program quits"));
    }

    /// A user who tries again and again must not fill the program with threads.
    void onlySomeLookUpsHang()
    {
        const auto gate = std::make_shared<Gate>();
        std::vector<QFuture<LookUpResult>> futures;
        while (futures.size() < 100 && (futures.empty() || !futures.back().isFinished())) {
            futures.push_back(lookUpBehind(gate));
        }
        gate->open.release(1000);
        QCOMPARE(futures.back().result().error().reason,
                 QStringLiteral("Too many apps wait for a disk that does not answer"));
        futures.pop_back();
        // A thread of another test can still be at its last step.
        QVERIFY(!futures.empty() && int(futures.size()) <= kMaxThreads);
        for (const QFuture<LookUpResult>& future : futures) {
            QCOMPARE(future.result().error().reason, QStringLiteral("the look-up"));
        }
        // Each place is free again.
        for (int i = 0; i < 2 * kMaxThreads; ++i) {
            QTRY_VERIFY(lookUpBehind(gate).result().error().reason == QStringLiteral("the look-up"));
        }
    }

    void endOfTheApplicationObjectEndsTheLookUp()
    {
        QVERIFY(endWithoutApplication);
        QCOMPARE(*endWithoutApplication, QStringLiteral("The program quits"));
    }
};

int main(int argc, char** argv)
{
    const auto gate = std::make_shared<Gate>();
    {
        std::optional<App> app(std::in_place, argc, argv);
        const QFuture<LookUpResult> future = lookUpBehind(gate);
        app.reset();
        if (future.isFinished()) {
            endWithoutApplication = future.result().error().reason;
        }
    }
    gate->open.release();
    const App app(argc, argv);
    LookUpThreadTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_lookupthread.moc"
