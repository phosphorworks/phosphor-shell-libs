// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The worker of the external monitors and the hosts that share it, with a fake
// backend that hangs on request. No test here opens a real monitor.

#include "brightnesshost_p.h"
#include "monitorworker.h"

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QElapsedTimer>
#include <QMap>
#include <QMutex>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>
#include <thread>

using namespace PhosphorServiceBrightness;

namespace {

constexpr auto kExitInInitialize = "--exit-in-initialize";
constexpr auto kExitInCall = "--exit-in-call";
constexpr auto kExitInHangingCall = "--exit-in-hanging-call";
// Far above the time of a close, and far below the time of a hang.
constexpr qint64 kCloseLimitMs = 1000;
// A hang ends by itself after this time, so that a host that waits for the
// worker fails the test and does not hang it.
constexpr int kHangMs = 5000;

struct FakeState
{
    // Each call that hangs takes one of these.
    QSemaphore release;
    std::atomic_bool hangInInitialize = false;
    std::atomic_bool hangInProbe = false;
    std::atomic_bool initializeFails = false;
    std::atomic_bool hanging = false;
    std::atomic_int initializeCalls = 0;
    std::atomic_int probeCalls = 0;
    std::atomic_int setCalls = 0;
    QMutex mutex;
    QMap<QString, int> brightness{{QStringLiteral("i2c-1"), 40}, {QStringLiteral("i2c-2"), 60}};

    int brightnessOf(const QString& id)
    {
        const QMutexLocker locker(&mutex);
        return brightness.value(id, -1);
    }
};

class FakeBackend : public MonitorBackend
{
public:
    FakeBackend(std::shared_ptr<FakeState> state, int hangMs)
        : m_state(std::move(state))
        , m_hangMs(hangMs)
    {
    }

    bool initialize() override
    {
        ++m_state->initializeCalls;
        hang(m_state->hangInInitialize);
        return !m_state->initializeFails;
    }

    QList<MonitorReading> probe(const std::atomic_bool&) override
    {
        ++m_state->probeCalls;
        QList<MonitorReading> monitors;
        {
            const QMutexLocker locker(&m_state->mutex);
            for (auto it = m_state->brightness.cbegin(); it != m_state->brightness.cend(); ++it) {
                monitors.append(MonitorReading{it.key(), QStringLiteral("Fake"), it.value(), 100});
            }
        }
        hang(m_state->hangInProbe);
        return monitors;
    }

    std::optional<int> setBrightness(const QString& id, int value) override
    {
        ++m_state->setCalls;
        const QMutexLocker locker(&m_state->mutex);
        m_state->brightness[id] = value;
        return value;
    }

private:
    void hang(const std::atomic_bool& wanted)
    {
        if (!wanted) {
            return;
        }
        m_state->hanging = true;
        (void)m_state->release.tryAcquire(1, m_hangMs);
        m_state->hanging = false;
    }

    const std::shared_ptr<FakeState> m_state;
    const int m_hangMs;
};

MonitorWorker* createWorker(const std::shared_ptr<FakeState>& state, int hangMs = kHangMs)
{
    // The process keeps every worker, so a leak check must find them all.
    static auto* const workers = new QList<MonitorWorker*>;
    MonitorWorker* worker = MonitorWorker::create(std::make_unique<FakeBackend>(state, hangMs));
    workers->append(worker);
    return worker;
}

std::unique_ptr<BrightnessHost> createHost(const QString& sysfsRoot, MonitorWorker* worker)
{
    auto host = std::make_unique<BrightnessHost>(sysfsRoot, QDBusConnection(QStringLiteral("none")),
                                                 QStringLiteral("none"), QStringLiteral("/none"));
    BrightnessHostInternal::startMonitors(host.get(), worker);
    return host;
}

// The child processes of exitWhileTheWorkerIsBusy. Returns 0 when the end of the
// application took the time that it may take.
int exitWhileBusy(const QByteArray& mode, int argc, char** argv)
{
    const auto state = std::make_shared<FakeState>();
    const bool inInitialize = mode == kExitInInitialize;
    const bool callEnds = mode == kExitInCall;
    (inInitialize ? state->hangInInitialize : state->hangInProbe) = true;
    QElapsedTimer timer;
    std::thread releaser;
    {
        QCoreApplication app(argc, argv);
        const QTemporaryDir root;
        // -1: without a release, the call does not end in the life of the process.
        const auto host = createHost(root.path(), createWorker(state, -1));
        while (!state->hanging) {
            QThread::msleep(1);
        }
        if (callEnds) {
            releaser = std::thread([state] {
                QThread::msleep(300);
                state->release.release();
            });
        }
        timer.start();
    }
    const qint64 elapsed = timer.elapsed();
    const bool hangs = state->hanging;
    if (releaser.joinable()) {
        releaser.join();
    }
    if (inInitialize) {
        return elapsed < 500 ? 0 : 2;
    }
    if (callEnds) {
        // A call that the exit handlers of a library could break has ended.
        return hangs ? 3 : 0;
    }
    return elapsed < 3000 ? 0 : 4;
}

} // namespace

class TestMonitorWorker : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void closeWhileTheWorkerHangs();
    void brightnessAskedBeforeTheCloseStillHappens();
    void onlyTheNewestBrightnessOfAQueueHappens();
    void aHandlerCanDestroyTheHost();
    void nextHostGetsTheMonitorsWithNoSecondInitialize();
    void aProbeOfAGoneHostDoesNotReachTheNextHost();
    void requestsBeforeAProbeShareIt();
    void aFailedInitializeIsNotRepeated();
    void hostsSeeTheBrightnessThatAnotherHostSet();
    void exitWhileTheWorkerIsBusy_data();
    void exitWhileTheWorkerIsBusy();

private:
    QTemporaryDir m_root;
};

void TestMonitorWorker::closeWhileTheWorkerHangs()
{
    const auto state = std::make_shared<FakeState>();
    state->hangInInitialize = true;
    MonitorWorker* worker = createWorker(state);

    auto host = createHost(m_root.path(), worker);
    QTRY_VERIFY(state->hanging);
    QElapsedTimer timer;
    timer.start();
    host.reset();
    QVERIFY2(timer.elapsed() < kCloseLimitMs, "the close of a host waited for the worker");
    QVERIFY(state->hanging);

    // A new host during the hang does not wait either, and gets the monitors
    // when the hang ends.
    timer.start();
    host = createHost(m_root.path(), worker);
    QVERIFY(timer.elapsed() < kCloseLimitMs);
    QCOMPARE(host->deviceCount(), 0);
    state->release.release();
    QTRY_COMPARE(host->deviceCount(), 2);
    QCOMPARE(state->initializeCalls.load(), 1);
}

void TestMonitorWorker::brightnessAskedBeforeTheCloseStillHappens()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);

    // Something else holds the worker while the user moves the slider.
    state->hangInProbe = true;
    (void)worker->requestProbe();
    QTRY_VERIFY(state->hanging);
    host->deviceAt(0)->setBrightness(25);
    QElapsedTimer timer;
    timer.start();
    host.reset();
    QVERIFY2(timer.elapsed() < kCloseLimitMs, "the close of a host waited for the worker");
    QCOMPARE(state->brightnessOf(QStringLiteral("i2c-1")), 40);

    state->hangInProbe = false;
    state->release.release();
    QTRY_COMPARE(state->brightnessOf(QStringLiteral("i2c-1")), 25);
    QCOMPARE(state->brightnessOf(QStringLiteral("i2c-2")), 60);
    QCOMPARE(state->setCalls.load(), 1);
}

void TestMonitorWorker::onlyTheNewestBrightnessOfAQueueHappens()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    state->hangInProbe = true;
    (void)worker->requestProbe();
    QTRY_VERIFY(state->hanging);
    for (int value = 1; value <= 30; ++value) {
        host->deviceAt(0)->setBrightness(value);
        host->deviceAt(1)->setBrightness(100 - value);
    }
    state->hangInProbe = false;
    state->release.release();
    QTRY_COMPARE(host->deviceAt(0)->brightness(), 30);
    QTRY_COMPARE(host->deviceAt(1)->brightness(), 70);
    QCOMPARE(state->setCalls.load(), 2);
    // A later request is a new one.
    host->deviceAt(0)->setBrightness(31);
    QTRY_COMPARE(host->deviceAt(0)->brightness(), 31);
}

void TestMonitorWorker::aHandlerCanDestroyTheHost()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    auto host = createHost(m_root.path(), worker);
    connect(host.get(), &BrightnessHost::deviceAdded, this, [&host] {
        host.reset();
    });
    QTRY_VERIFY(!host);

    host = createHost(m_root.path(), worker);
    connect(host.get(), &BrightnessHost::deviceCountChanged, this, [&host] {
        host.reset();
    });
    QTRY_VERIFY(!host);

    host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    // The host owns its devices, so the handler destroys the sender later.
    connect(host->deviceAt(0), &BrightnessDevice::brightnessChanged, this, [&host] {
        host.release()->deleteLater();
    });
    host->deviceAt(0)->setBrightness(5);
    QTRY_VERIFY(!host);
}

void TestMonitorWorker::nextHostGetsTheMonitorsWithNoSecondInitialize()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    for (int i = 0; i < 3; ++i) {
        const auto host = createHost(m_root.path(), worker);
        QTRY_COMPARE(host->deviceCount(), 2);
        QCOMPARE(host->deviceAt(0)->id(), QStringLiteral("i2c-1"));
        QCOMPARE(host->deviceAt(0)->brightness(), 40 + i);
        host->deviceAt(0)->setBrightness(41 + i);
        QTRY_COMPARE(host->deviceAt(0)->brightness(), 41 + i);
    }
    QCOMPARE(state->initializeCalls.load(), 1);
}

void TestMonitorWorker::aProbeOfAGoneHostDoesNotReachTheNextHost()
{
    const auto state = std::make_shared<FakeState>();
    state->hangInProbe = true;
    MonitorWorker* worker = createWorker(state);
    auto host = createHost(m_root.path(), worker);
    QTRY_VERIFY(state->hanging);
    host = createHost(m_root.path(), worker);
    // Counts on this thread, after the host got the signal.
    int probed = 0;
    connect(worker, &MonitorWorker::probed, this, [&probed] {
        ++probed;
    });
    {
        // The probe in progress has the old value of this monitor.
        const QMutexLocker locker(&state->mutex);
        state->brightness[QStringLiteral("i2c-1")] = 75;
    }
    state->release.release(); // the probe of the first host ends
    QTRY_COMPARE(state->probeCalls.load(), 2);
    QTRY_COMPARE(probed, 1);
    QCOMPARE(host->deviceCount(), 0);

    state->release.release(); // the probe of the second host ends
    QTRY_COMPARE(host->deviceCount(), 2);
    QCOMPARE(host->deviceAt(0)->brightness(), 75);
    worker->disconnect(this);
}

void TestMonitorWorker::requestsBeforeAProbeShareIt()
{
    const auto state = std::make_shared<FakeState>();
    state->hangInInitialize = true;
    MonitorWorker* worker = createWorker(state);
    (void)worker->requestProbe();
    QTRY_VERIFY(state->hanging);
    for (int i = 0; i < 20; ++i) {
        (void)createHost(m_root.path(), worker);
    }
    const auto host = createHost(m_root.path(), worker);
    state->release.release();
    QTRY_COMPARE(host->deviceCount(), 2);
    // The one that hung, and one for all the hosts.
    QCOMPARE(state->probeCalls.load(), 2);
}

void TestMonitorWorker::aFailedInitializeIsNotRepeated()
{
    const auto state = std::make_shared<FakeState>();
    state->initializeFails = true;
    MonitorWorker* worker = createWorker(state);
    const auto first = createHost(m_root.path(), worker);
    QTRY_COMPARE(state->initializeCalls.load(), 1);
    const auto second = createHost(m_root.path(), worker);
    // The answer to a call that the worker gets after the probe.
    bool reached = false;
    QMetaObject::invokeMethod(
        worker,
        [&reached] {
            reached = true;
        },
        Qt::BlockingQueuedConnection);
    QVERIFY(reached);
    QCOMPARE(state->initializeCalls.load(), 1);
    QCOMPARE(state->probeCalls.load(), 0);
    QCOMPARE(second->deviceCount(), 0);
}

void TestMonitorWorker::hostsSeeTheBrightnessThatAnotherHostSet()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto first = createHost(m_root.path(), worker);
    const auto second = createHost(m_root.path(), worker);
    QTRY_COMPARE(first->deviceCount(), 2);
    QTRY_COMPARE(second->deviceCount(), 2);
    first->deviceAt(1)->setBrightness(10);
    QTRY_COMPARE(first->deviceAt(1)->brightness(), 10);
    QTRY_COMPARE(second->deviceAt(1)->brightness(), 10);
}

void TestMonitorWorker::exitWhileTheWorkerIsBusy_data()
{
    QTest::addColumn<QString>("mode");
    QTest::newRow("initialize hangs") << QString::fromLatin1(kExitInInitialize);
    QTest::newRow("a call is in progress") << QString::fromLatin1(kExitInCall);
    QTest::newRow("a call hangs") << QString::fromLatin1(kExitInHangingCall);
}

void TestMonitorWorker::exitWhileTheWorkerIsBusy()
{
    QFETCH(const QString, mode);
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedChannels);
    child.start(QCoreApplication::applicationFilePath(), {mode});
    QVERIFY2(child.waitForFinished(20000), "the process waited for the worker at its end");
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QCOMPARE(child.exitCode(), 0);
}

int main(int argc, char** argv)
{
    const QByteArray mode = argc > 1 ? QByteArray(argv[1]) : QByteArray();
    if (mode == kExitInInitialize || mode == kExitInCall || mode == kExitInHangingCall) {
        return exitWhileBusy(mode, argc, argv);
    }
    QCoreApplication app(argc, argv);
    TestMonitorWorker test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_monitorworker.moc"
