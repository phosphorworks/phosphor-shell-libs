// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The worker of the external monitors and the hosts that share it, with a fake
// backend that hangs on request. No test here opens a real monitor.

#include "brightnesshost_p.h"
#include "monitoroutputs.h"
#include "monitorworker.h"

#include <PhosphorServiceBrightness/BrightnessDevice.h>
#include <PhosphorServiceBrightness/BrightnessDeviceModel.h>
#include <PhosphorServiceBrightness/BrightnessHost.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QDBusConnection>
#include <QElapsedTimer>
#include <QMap>
#include <QMutex>
#include <QProcess>
#include <QPointer>
#include <QSemaphore>
#include <QSet>
#include <QSignalSpy>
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
constexpr auto kExitInSearch = "--exit-in-search";
constexpr auto kExitInHangingSearch = "--exit-in-hanging-search";
// Far above the time of a close, and far below the time of a hang.
constexpr qint64 kCloseLimitMs = 1000;
// A hang ends by itself after this time, so that a host that waits for the
// worker fails the test and does not hang it.
constexpr int kHangMs = 5000;
// Short, so that the tests do not wait for the real delays.
constexpr MonitorWorker::Delays kDelays{100, 100, 2500};

struct FakeState
{
    // Each call that hangs takes one of these.
    QSemaphore release;
    std::atomic_bool hangInInitialize = false;
    std::atomic_bool hangInProbe = false;
    std::atomic_bool hangInDetect = false;
    std::atomic_bool initializeFails = false;
    std::atomic_bool accessDenied = false;
    std::atomic_bool detectFails = false;
    std::atomic_bool refusesBrightness = false;
    std::atomic_bool hanging = false;
    std::atomic_int initializeCalls = 0;
    std::atomic_int detectCalls = 0;
    std::atomic_bool wrongThread = false;
    // The silent and the hidden monitors answer from the search with this number.
    std::atomic_int answersFromSearch = 1000;
    std::atomic_int probeCalls = 0;
    std::atomic_int setCalls = 0;
    QMutex mutex;
    // The connected monitors.
    QMap<QString, int> brightness{{QStringLiteral("i2c-1"), 40}, {QStringLiteral("i2c-2"), 60}};
    QMap<QString, QString> names;
    QSet<QString> silent; // connected, with no answer
    QSet<QString> hidden; // connected, but a search does not find them
    // The answer of each monitor at the last search, as libddcutil keeps it.
    QMap<QString, bool> found;

    int brightnessOf(const QString& id)
    {
        const QMutexLocker locker(&mutex);
        return brightness.value(id, -1);
    }

    void plug(const QString& id, int value, const QString& name = QStringLiteral("Fake"))
    {
        const QMutexLocker locker(&mutex);
        brightness[id] = value;
        names[id] = name;
    }

    void plugValue(const QString& id, int value)
    {
        const QMutexLocker locker(&mutex);
        brightness[id] = value;
    }

    void unplug(const QString& id)
    {
        const QMutexLocker locker(&mutex);
        brightness.remove(id);
    }

    void silence(const QString& id)
    {
        const QMutexLocker locker(&mutex);
        silent.insert(id);
    }

    void hide(const QString& id, bool isHidden)
    {
        const QMutexLocker locker(&mutex);
        if (isHidden) {
            hidden.insert(id);
        } else {
            hidden.remove(id);
        }
    }

    void search()
    {
        const QMutexLocker locker(&mutex);
        found.clear();
        for (auto it = brightness.cbegin(); it != brightness.cend(); ++it) {
            if (hidden.contains(it.key()) && detectCalls < answersFromSearch) {
                continue;
            }
            found.insert(it.key(), !silent.contains(it.key()) || detectCalls >= answersFromSearch);
        }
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

    BackendStart initialize() override
    {
        if (m_state->accessDenied) {
            return BackendStart::NotYet;
        }
        ++m_state->initializeCalls;
        hang(m_state->hangInInitialize);
        if (m_state->initializeFails) {
            return BackendStart::Failed;
        }
        m_state->search();
        return BackendStart::Started;
    }

    MonitorOutputs outputs() override
    {
        const QMutexLocker locker(&m_state->mutex);
        MonitorOutputs outputs;
        outputs.connected = static_cast<int>(m_state->brightness.size());
        for (auto it = m_state->brightness.cbegin(); it != m_state->brightness.cend(); ++it) {
            outputs.state += it.key().toUtf8() + m_state->names.value(it.key()).toUtf8() + '\n';
        }
        return outputs;
    }

    bool detect() override
    {
        ++m_state->detectCalls;
        if (QThread::currentThread() == QCoreApplication::instance()->thread()) {
            m_state->wrongThread = true;
        }
        hang(m_state->hangInDetect);
        if (m_state->detectFails) {
            return false;
        }
        m_state->search();
        return true;
    }

    std::optional<QList<MonitorReading>> probe(const std::atomic_bool&) override
    {
        ++m_state->probeCalls;
        QList<MonitorReading> monitors;
        {
            const QMutexLocker locker(&m_state->mutex);
            for (auto it = m_state->found.cbegin(); it != m_state->found.cend(); ++it) {
                const bool answers = it.value() && m_state->brightness.contains(it.key());
                monitors.append(MonitorReading{it.key(), m_state->names.value(it.key(), QStringLiteral("Fake")),
                                               answers ? m_state->brightness.value(it.key()) : 0, answers ? 100 : 0});
            }
        }
        hang(m_state->hangInProbe);
        return monitors;
    }

    std::optional<int> setBrightness(const QString& id, int value) override
    {
        ++m_state->setCalls;
        const QMutexLocker locker(&m_state->mutex);
        if (m_state->refusesBrightness) {
            return m_state->brightness.contains(id) ? std::optional(m_state->brightness.value(id)) : std::nullopt;
        }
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
    MonitorWorker* worker = MonitorWorker::create(std::make_unique<FakeBackend>(state, hangMs), kDelays);
    workers->append(worker);
    return worker;
}

void changeScreens()
{
    Q_EMIT qGuiApp->screenAdded(qGuiApp->primaryScreen());
}

// The thread that ends the application must give a search its time.
constexpr int kSearchMs = 1700;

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
    const bool searchHangs = mode == kExitInHangingSearch;
    const bool inSearch = mode == kExitInSearch || searchHangs;
    const bool callEnds = mode == kExitInCall || mode == kExitInSearch;
    if (!inSearch) {
        (inInitialize ? state->hangInInitialize : state->hangInProbe) = true;
    }
    QElapsedTimer timer;
    std::thread releaser;
    {
        QCoreApplication app(argc, argv);
        const QTemporaryDir root;
        // -1: without a release, the call does not end in the life of the process.
        MonitorWorker* worker = createWorker(state, -1);
        auto host = createHost(root.path(), worker);
        if (inSearch) {
            while (state->probeCalls == 0) {
                QThread::msleep(1);
            }
            state->hangInDetect = true;
            state->plug(QStringLiteral("i2c-3"), 10);
            host = createHost(root.path(), worker);
        }
        while (!state->hanging) {
            QThread::msleep(1);
        }
        if (callEnds) {
            releaser = std::thread([state, inSearch] {
                QThread::msleep(inSearch ? kSearchMs : 300);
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
    return elapsed < (searchHangs ? 5000 : 3000) ? 0 : 4;
}

} // namespace

class TestMonitorWorker : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void closeWhileTheWorkerHangs();
    void brightnessAskedBeforeTheCloseStillHappens();
    void onlyTheNewestBrightnessOfAQueueHappens();
    void aMonitorThatRefusesABrightnessTellsIt();
    void aHandlerCanDestroyTheHost();
    void nextHostGetsTheMonitorsWithNoSecondInitialize();
    void aProbeOfAGoneHostDoesNotReachTheNextHost();
    void requestsBeforeAProbeShareIt();
    void aFailedInitializeIsNotRepeated();
    void hostsSeeTheBrightnessThatAnotherHostSet();
    void aStartThatHadNoAccessHappensLater();
    void aScreenChangeFindsANewMonitor();
    void screenChangesShareOneSearch();
    void aNewHostFindsANewMonitor();
    void aNewHostDoesNotSearchTheSameOutputs();
    void aScreenChangeRemovesAGoneMonitor();
    void anotherMonitorOnTheSameBusIsAnotherDevice();
    void aMonitorThatAnswersLateIsFound();
    void aMonitorThatNeverAnswersEndsTheSearch();
    void aMonitorThatStopsToAnswerStays();
    void aSilentMonitorComesBackForANewHost();
    void aMonitorThatASearchMissesIsFoundLater();
    void aModelThatBindsDuringARemovalHasNoEmptyRow();
    void aSearchThatIsNotPossibleKeepsTheMonitors();
    void aSearchThatHangsHoldsNoHost();
    void aHandlerOfARemovalCanDestroyTheHost();
    void outputState();
    void deniedDevices();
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

void TestMonitorWorker::aMonitorThatRefusesABrightnessTellsIt()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    BrightnessDevice* device = host->deviceAt(0);
    QSignalSpy failures(device, &BrightnessDevice::writeFailed);
    QSignalSpy otherFailures(host->deviceAt(1), &BrightnessDevice::writeFailed);
    device->setBrightness(80);
    QTRY_COMPARE(device->brightness(), 80);
    QCOMPARE(failures.count(), 0);
    // The monitor answers with its old level.
    state->refusesBrightness = true;
    device->setBrightness(20);
    QTRY_COMPARE(failures.count(), 1);
    QCOMPARE(device->brightness(), 80);
    // The monitor gives no answer.
    {
        const QMutexLocker locker(&state->mutex);
        state->brightness.remove(QStringLiteral("i2c-1"));
    }
    device->setBrightness(30);
    QTRY_COMPARE(failures.count(), 2);
    QCOMPARE(device->brightness(), 80);
    QCOMPARE(otherFailures.count(), 0);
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
    // A disconnect does not drop a queued call, which would write to this stack.
    QTRY_COMPARE(probed, 2);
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

void TestMonitorWorker::aStartThatHadNoAccessHappensLater()
{
    const auto state = std::make_shared<FakeState>();
    state->accessDenied = true;
    MonitorWorker* worker = createWorker(state);
    const auto first = createHost(m_root.path(), worker);
    QTest::qWait(100);
    QCOMPARE(state->initializeCalls.load(), 0);
    QCOMPARE(first->deviceCount(), 0);

    state->accessDenied = false;
    const auto second = createHost(m_root.path(), worker);
    QTRY_COMPARE(second->deviceCount(), 2);
    QTRY_COMPARE(first->deviceCount(), 2);
    changeScreens();
    QTRY_COMPARE(state->detectCalls.load(), 1);
    QCOMPARE(state->initializeCalls.load(), 1);
}

void TestMonitorWorker::aScreenChangeFindsANewMonitor()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);

    state->plug(QStringLiteral("i2c-3"), 30);
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 3);
    QCOMPARE(host->deviceAt(2)->id(), QStringLiteral("i2c-3"));
    QCOMPARE(host->deviceAt(2)->brightness(), 30);
    host->deviceAt(2)->setBrightness(35);
    QTRY_COMPARE(state->brightnessOf(QStringLiteral("i2c-3")), 35);
    QCOMPARE(state->initializeCalls.load(), 1);
    QVERIFY(!state->wrongThread);
}

void TestMonitorWorker::screenChangesShareOneSearch()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    // The worker gets all the changes at once.
    state->hangInProbe = true;
    (void)worker->requestProbe();
    QTRY_VERIFY(state->hanging);
    for (int i = 0; i < 10; ++i) {
        changeScreens();
    }
    Q_EMIT qGuiApp->screenRemoved(qGuiApp->primaryScreen());
    state->hangInProbe = false;
    state->release.release();
    QTRY_COMPARE(state->detectCalls.load(), 1);
    QTest::qWait(4 * kDelays.settleMs);
    QCOMPARE(state->detectCalls.load(), 1);
}

void TestMonitorWorker::aNewHostFindsANewMonitor()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto first = createHost(m_root.path(), worker);
    QTRY_COMPARE(first->deviceCount(), 2);
    state->plug(QStringLiteral("i2c-3"), 30);
    const auto second = createHost(m_root.path(), worker);
    QTRY_COMPARE(second->deviceCount(), 3);
    QTRY_COMPARE(first->deviceCount(), 3);
    QCOMPARE(state->detectCalls.load(), 1);
    QCOMPARE(state->initializeCalls.load(), 1);
}

void TestMonitorWorker::aNewHostDoesNotSearchTheSameOutputs()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    for (int i = 0; i < 3; ++i) {
        const auto host = createHost(m_root.path(), worker);
        QTRY_COMPARE(host->deviceCount(), 2);
    }
    QCOMPARE(state->detectCalls.load(), 0);
}

void TestMonitorWorker::aScreenChangeRemovesAGoneMonitor()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    BrightnessDeviceModel model;
    model.setHost(host.get());
    QTRY_COMPARE(model.rowCount(), 2);
    const QPointer<BrightnessDevice> gone = host->deviceAt(0);
    const QPointer<BrightnessDevice> stays = host->deviceAt(1);
    int countInHandler = -1;
    int brightnessInHandler = -1;
    QString idInModel;
    connect(host.get(), &BrightnessHost::deviceRemoved, this, [&](BrightnessDevice* device) {
        QCOMPARE(device, gone.data());
        countInHandler = host->deviceCount();
        brightnessInHandler = device->brightness();
        device->setBrightness(5);
    });
    connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, this, [&](const QModelIndex&, int row) {
        idInModel = model.data(model.index(row), BrightnessDeviceModel::IdRole).toString();
    });
    QSignalSpy countSpy(host.get(), &BrightnessHost::deviceCountChanged);

    state->unplug(QStringLiteral("i2c-1"));
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 1);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(idInModel, QStringLiteral("i2c-1"));
    QCOMPARE(countInHandler, 1);
    QCOMPARE(brightnessInHandler, 40);
    QCOMPARE(countSpy.count(), 1);
    QCOMPARE(host->deviceAt(0), stays.data());
    QTRY_VERIFY(!gone);

    state->plug(QStringLiteral("i2c-1"), 45);
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 2);
    QCOMPARE(host->deviceAt(1)->brightness(), 45);
    QCOMPARE(state->setCalls.load(), 0);
}

void TestMonitorWorker::anotherMonitorOnTheSameBusIsAnotherDevice()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    const QPointer<BrightnessDevice> old = host->deviceAt(1);
    state->plug(QStringLiteral("i2c-2"), 80, QStringLiteral("Other"));
    changeScreens();
    QTRY_VERIFY(!old);
    QCOMPARE(host->deviceCount(), 2);
    QCOMPARE(host->deviceAt(1)->id(), QStringLiteral("i2c-2"));
    QCOMPARE(host->deviceAt(1)->name(), QStringLiteral("Other"));
    QCOMPARE(host->deviceAt(1)->brightness(), 80);
}

void TestMonitorWorker::aMonitorThatAnswersLateIsFound()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    state->silence(QStringLiteral("i2c-3"));
    state->plug(QStringLiteral("i2c-3"), 30);
    state->answersFromSearch = 2;
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 3);
    QCOMPARE(state->detectCalls.load(), 2);
}

void TestMonitorWorker::aMonitorThatNeverAnswersEndsTheSearch()
{
    const auto state = std::make_shared<FakeState>();
    state->silence(QStringLiteral("i2c-2"));
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 1);
    changeScreens();
    QTRY_COMPARE(state->detectCalls.load(), 3);
    QTest::qWait(4 * kDelays.retryMs);
    QCOMPARE(state->detectCalls.load(), 3);
    // A new host does not search for a monitor that never answered.
    const auto second = createHost(m_root.path(), worker);
    QTRY_COMPARE(second->deviceCount(), 1);
    QCOMPARE(state->detectCalls.load(), 3);

    // It was silent before, and still gets its retries after a change.
    state->answersFromSearch = 5;
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 2);
    QCOMPARE(state->detectCalls.load(), 5);
}

void TestMonitorWorker::aMonitorThatStopsToAnswerStays()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    state->silence(QStringLiteral("i2c-1"));
    changeScreens();
    QTRY_COMPARE(state->detectCalls.load(), 3);
    QTest::qWait(kDelays.retryMs);
    QCOMPARE(host->deviceCount(), 2);
    QCOMPARE(host->deviceAt(0)->brightness(), 40);
}

void TestMonitorWorker::aSilentMonitorComesBackForANewHost()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto first = createHost(m_root.path(), worker);
    QTRY_COMPARE(first->deviceCount(), 2);
    state->silence(QStringLiteral("i2c-1"));
    changeScreens();
    QTRY_COMPARE(state->detectCalls.load(), 3);
    QTest::qWait(4 * kDelays.retryMs);
    QCOMPARE(state->detectCalls.load(), 3);

    // The monitor wakes up with no change of the screens. The first search misses
    // it.
    QSignalSpy countSpy(first.get(), &BrightnessHost::deviceCountChanged);
    state->hide(QStringLiteral("i2c-1"), true);
    state->answersFromSearch = 5;
    state->plugValue(QStringLiteral("i2c-1"), 55);
    const auto second = createHost(m_root.path(), worker);
    QTRY_COMPARE(second->deviceCount(), 2);
    QTRY_COMPARE(first->deviceAt(0)->brightness(), 55);
    QCOMPARE(state->detectCalls.load(), 5);
    QCOMPARE(countSpy.count(), 0);
}

void TestMonitorWorker::aMonitorThatASearchMissesIsFoundLater()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    QSignalSpy countSpy(host.get(), &BrightnessHost::deviceCountChanged);

    // Neither the new monitor nor a known one gives its EDID to the first search.
    state->hide(QStringLiteral("i2c-1"), true);
    state->hide(QStringLiteral("i2c-3"), true);
    state->plug(QStringLiteral("i2c-3"), 30);
    state->answersFromSearch = 2;
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 3);
    QCOMPARE(countSpy.count(), 1); // the known one was never away

    // One that no search finds goes away after the last try.
    state->answersFromSearch = 1000;
    state->hide(QStringLiteral("i2c-3"), false);
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 2);
    QCOMPARE(state->detectCalls.load(), 5);
    QTest::qWait(4 * kDelays.retryMs);
    QCOMPARE(state->detectCalls.load(), 5);
}

void TestMonitorWorker::aModelThatBindsDuringARemovalHasNoEmptyRow()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    BrightnessDeviceModel first;
    BrightnessDeviceModel second;
    first.setHost(host.get());
    QTRY_COMPARE(first.rowCount(), 2);
    connect(&first, &QAbstractItemModel::rowsRemoved, this, [&first, &second, &host] {
        second.setHost(host.get());
        first.disconnect();
        first.setHost(nullptr);
        first.setHost(host.get());
    });
    state->unplug(QStringLiteral("i2c-1"));
    changeScreens();
    QTRY_COMPARE(host->deviceCount(), 1);
    QCOMPARE(first.rowCount(), 1);
    QCOMPARE(second.rowCount(), 1);
}

void TestMonitorWorker::aSearchThatIsNotPossibleKeepsTheMonitors()
{
    const auto state = std::make_shared<FakeState>();
    state->detectFails = true;
    MonitorWorker* worker = createWorker(state);
    const auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    state->plug(QStringLiteral("i2c-3"), 30);
    changeScreens();
    QTRY_COMPARE(state->probeCalls.load(), 2);
    QTest::qWait(4 * kDelays.retryMs);
    QCOMPARE(state->detectCalls.load(), 1);
    QCOMPARE(host->deviceCount(), 2);
    host->deviceAt(0)->setBrightness(20);
    QTRY_COMPARE(host->deviceAt(0)->brightness(), 20);
}

void TestMonitorWorker::aSearchThatHangsHoldsNoHost()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    state->hangInDetect = true;
    state->plug(QStringLiteral("i2c-3"), 30);
    changeScreens();
    QTRY_VERIFY(state->hanging);
    QElapsedTimer timer;
    timer.start();
    host = createHost(m_root.path(), worker);
    host.reset();
    QVERIFY2(timer.elapsed() < kCloseLimitMs, "a host waited for the search");
    QVERIFY(state->hanging);
    state->hangInDetect = false;
    state->release.release();
}

void TestMonitorWorker::aHandlerOfARemovalCanDestroyTheHost()
{
    const auto state = std::make_shared<FakeState>();
    MonitorWorker* worker = createWorker(state);
    auto host = createHost(m_root.path(), worker);
    QTRY_COMPARE(host->deviceCount(), 2);
    QVERIFY(host->deviceAt(0));
    connect(host.get(), &BrightnessHost::deviceRemoved, this, [&host] {
        host.reset();
    });
    state->unplug(QStringLiteral("i2c-1"));
    state->unplug(QStringLiteral("i2c-2"));
    changeScreens();
    QTRY_VERIFY(!host);
}

void TestMonitorWorker::outputState()
{
    const QTemporaryDir root;
    const auto write = [&root](const QString& path, const QByteArray& data) {
        const QString full = root.filePath(path);
        QVERIFY(QDir().mkpath(QFileInfo(full).path()));
        QFile file(full);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    };
    const auto read = [&root] {
        return readMonitorOutputs(root.filePath(QStringLiteral("drm")), root.filePath(QStringLiteral("dev")));
    };
    QCOMPARE(read(), MonitorOutputs());
    write(QStringLiteral("drm/card1/status"), "connected\n"); // a card is not an output
    write(QStringLiteral("drm/card1-DP-1/status"), "disconnected\n");
    write(QStringLiteral("drm/card1-DP-1/edid"), "");
    QCOMPARE(read(), MonitorOutputs());

    write(QStringLiteral("drm/card1-DP-1/status"), "connected\n");
    write(QStringLiteral("drm/card1-DP-1/edid"), "one");
    const MonitorOutputs one = read();
    QCOMPARE(one.connected, 1);
    QVERIFY(one.state.contains("card1-DP-1"));
    QCOMPARE(read(), one);
    write(QStringLiteral("drm/card1-DP-1/edid"), "two");
    const MonitorOutputs two = read();
    QVERIFY(two != one);
    write(QStringLiteral("dev/i2c-7"), "");
    QVERIFY(read() != two);
}

void TestMonitorWorker::deniedDevices()
{
    const QTemporaryDir root;
    const QString dev = root.filePath(QStringLiteral("dev"));
    const QString i2c = root.filePath(QStringLiteral("i2c"));
    const auto denied = [&dev, &i2c] {
        return monitorBusesDenied(i2c, dev);
    };
    QVERIFY(QDir().mkpath(dev) && QDir().mkpath(i2c));
    QVERIFY(!denied()); // no device, so no denied one
    const auto allow = [&dev](const QString& name, bool allowed) {
        return QFile::setPermissions(dev + QLatin1Char('/') + name,
                                     allowed ? QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                             : QFileDevice::Permissions(QFileDevice::ReadOwner));
    };
    for (const QString& name : {QStringLiteral("i2c-1"), QStringLiteral("i2c-2")}) {
        QFile file(dev + QLatin1Char('/') + name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(allow(name, false));
    }
    if (QFileInfo(dev + QStringLiteral("/i2c-1")).isWritable()) {
        QSKIP("this user can write each file");
    }
    QVERIFY(denied());
    QVERIFY(allow(QStringLiteral("i2c-1"), true));
    QVERIFY(!denied());

    // i2c-1 is on the mainboard and i2c-2 on the graphics card, as sysfs shows.
    const auto addBus = [&root, &i2c](const QString& name, const QByteArray& pciClass) {
        const QString card = root.filePath(QStringLiteral("devices/") + name);
        QVERIFY(QDir().mkpath(card + QLatin1Char('/') + name));
        QFile file(card + QStringLiteral("/class"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(pciClass), pciClass.size());
        QVERIFY(QFile::link(card + QLatin1Char('/') + name, i2c + QLatin1Char('/') + name));
    };
    addBus(QStringLiteral("i2c-1"), "0x0c0500\n");
    addBus(QStringLiteral("i2c-2"), "0x038000\n");
    QVERIFY(denied());
    QVERIFY(allow(QStringLiteral("i2c-2"), true));
    QVERIFY(!denied());
}

void TestMonitorWorker::exitWhileTheWorkerIsBusy_data()
{
    QTest::addColumn<QString>("mode");
    QTest::newRow("initialize hangs") << QString::fromLatin1(kExitInInitialize);
    QTest::newRow("a call is in progress") << QString::fromLatin1(kExitInCall);
    QTest::newRow("a search is in progress") << QString::fromLatin1(kExitInSearch);
    QTest::newRow("a search hangs") << QString::fromLatin1(kExitInHangingSearch);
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
    if (mode == kExitInInitialize || mode == kExitInCall || mode == kExitInHangingCall || mode == kExitInSearch
        || mode == kExitInHangingSearch) {
        return exitWhileBusy(mode, argc, argv);
    }
    // With Qt Gui, because the worker listens to the screens of the application.
    QGuiApplication app(argc, argv);
    TestMonitorWorker test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_monitorworker.moc"
