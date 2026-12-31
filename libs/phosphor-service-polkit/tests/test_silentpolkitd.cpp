// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The registration against a fake polkitd on a private bus: one that answers,
// one that refuses, and one that gives no answer. The private bus is the
// system bus of this process, so the real polkitd never gets a call.

#include <PhosphorServicePolkit/PolkitAgent.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QSocketNotifier>

#include <algorithm>
#include <memory>
#include <utility>

using namespace PhosphorServicePolkit;

/// polkit-qt 0.201 does not free the private data of an AsyncResult. The leak
/// check of the asan preset reads this function.
extern "C" __attribute__((visibility("default"))) const char* __lsan_default_suppressions();
const char* __lsan_default_suppressions()
{
    return "leak:PolkitQt1::Agent::AsyncResult::AsyncResult";
}

namespace {

constexpr auto kService = "org.freedesktop.PolicyKit1";
constexpr auto kPath = "/org/freedesktop/PolicyKit1/Authority";
/// Runs this binary as a program that ends while its registration waits. It ends
/// when its input closes.
constexpr auto kWaitingProgram = "--end-while-the-registration-waits";
/// Runs this binary as a program whose agent ends after its application.
constexpr auto kChildProgram = "--end-the-agent-after-the-application";
/// Far below the 25 s of a call without an answer, and long for a busy machine.
constexpr qint64 kNoWait = 10000;
constexpr auto kAgentInterface = "org.freedesktop.PolicyKit1.AuthenticationAgent";

QString agentPath()
{
    return QStringLiteral("/org/phosphor_works/test/AuthenticationAgent");
}

} // namespace

/// Lives in a thread of its own, as the real daemon is a program of its own.
class FakePolkitd : public QDBusVirtualObject
{
public:
    enum class Mode {
        Answer,
        Refuse,
        Silent,
        /// Answers all but the registrations.
        SilentRegistration,
        /// The registration works, but its caller gets an error, as after a timeout.
        LateRegistration
    };

    QString introspect(const QString&) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        const QMutexLocker lock(&m_mutex);
        const QString member = message.member();
        const bool registers = member.startsWith(QLatin1String("RegisterAuthenticationAgent"));
        if (registers) {
            ++m_registrations;
            m_agentService = message.service();
        } else if (member == QLatin1String("UnregisterAuthenticationAgent")) {
            ++m_unregistrations;
            if (m_owner == message.service())
                m_owner.clear();
        }
        if (m_mode == Mode::Silent || (m_mode == Mode::SilentRegistration && registers)) {
            message.setDelayedReply(true);
            m_held << message;
        } else {
            answer(message, connection);
        }
        return true;
    }

    void reset(Mode mode)
    {
        const QMutexLocker lock(&m_mutex);
        m_mode = mode;
        m_registrations = 0;
        m_unregistrations = 0;
        m_owner.clear();
        m_agentService.clear();
    }
    void setMode(Mode mode)
    {
        const QMutexLocker lock(&m_mutex);
        m_mode = mode;
    }
    /// Answers from now on, and also what waits.
    void wake(const QDBusConnection& connection)
    {
        const QMutexLocker lock(&m_mutex);
        m_mode = Mode::Answer;
        const QList<QDBusMessage> messages = std::exchange(m_held, {});
        for (const QDBusMessage& message : messages)
            answer(message, connection);
    }
    bool isAsked() const
    {
        const QMutexLocker lock(&m_mutex);
        return !m_held.isEmpty();
    }
    int registrations() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_registrations;
    }
    int unregistrations() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_unregistrations;
    }
    QString agentService() const
    {
        const QMutexLocker lock(&m_mutex);
        return m_agentService;
    }

private:
    void answer(const QDBusMessage& message, const QDBusConnection& connection)
    {
        const bool registers = message.member().startsWith(QLatin1String("RegisterAuthenticationAgent"));
        if (message.member() == QLatin1String("GetAll")) {
            connection.send(message.createReply(QVariantMap{}));
        } else if (registers && (m_mode == Mode::Refuse || !m_owner.isEmpty())) {
            connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"),
                                                     QStringLiteral("An authentication agent already exists")));
        } else if (registers && m_mode == Mode::LateRegistration) {
            m_owner = message.service();
            connection.send(message.createErrorReply(QDBusError::NoReply, QStringLiteral("Timeout was reached")));
        } else {
            connection.send(message.createReply());
        }
    }

    mutable QMutex m_mutex;
    Mode m_mode = Mode::Answer;
    int m_registrations = 0;
    int m_unregistrations = 0;
    /// The connection of a late registration, which has the session.
    QString m_owner;
    QString m_agentService;
    QList<QDBusMessage> m_held;
};

namespace {

/// The longest time that the event loop of this thread stood still.
class LoopWatch : public QObject
{
public:
    LoopWatch()
    {
        m_since.start();
        startTimer(5, Qt::PreciseTimer);
    }
    qint64 longest() const
    {
        return std::max(m_longest, m_since.elapsed());
    }

protected:
    void timerEvent(QTimerEvent*) override
    {
        m_longest = std::max(m_longest, m_since.restart());
    }

private:
    QElapsedTimer m_since;
    qint64 m_longest = 0;
};

struct Identity
{
    QString kind;
    QVariantMap details;
};

QDBusArgument& operator<<(QDBusArgument& argument, const Identity& identity)
{
    argument.beginStructure();
    argument << identity.kind << identity.details;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Identity& identity)
{
    argument.beginStructure();
    argument >> identity.kind >> identity.details;
    argument.endStructure();
    return argument;
}

} // namespace

Q_DECLARE_METATYPE(Identity)

class SilentPolkitdTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();
    void cleanupTestCase();
    void silentDaemonDoesNotStopTheEventLoop();
    void lateAnswerRegisters();
    void secondRegistrationWaitsWithTheFirst();
    void refusalIsReportedAndCanBeRepeated();
    void lateRegistrationDoesNotBlockTheNextOne();
    void failureKeepsTheAgentWithTheSamePath();
    void endWhileRegistrationWaits();
    void endWhileTheDaemonIsSilent();
    void restartedDaemonDoesNotStopTheEventLoop();
    void programEndsWhileRegistrationWaits();
    void agentThatEndsAfterTheApplicationUnregisters();
    void newAgentWhileAnOldRegistrationWaits();
    void endUnregisters();
    void requestAndAnswerCrossTheThread();
    void withdrawnRequestIsCancelled();
    void endAnswersTheOpenRequest();
    void newRequestAnswersTheOldOne();

private:
    QDBusPendingCall begin(const QString& cookie);

    QTemporaryDir m_dir;
    QProcess m_bus;
    QDBusConnection m_daemon{QString()};
    FakePolkitd m_polkitd;
    QThread m_thread;
};

void SilentPolkitdTest::initTestCase()
{
    QVERIFY(m_dir.isValid());
    const QString configuration = m_dir.filePath(QStringLiteral("bus.conf"));
    QFile file(configuration);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("<busconfig><type>session</type><listen>unix:dir=" + QFile::encodeName(m_dir.path())
               + "</listen><policy context=\"default\"><allow send_destination=\"*\" eavesdrop=\"true\"/>"
                 "<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>");
    file.close();
    m_bus.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_bus.start(QStringLiteral("dbus-daemon"),
                {QStringLiteral("--nofork"), QStringLiteral("--print-address"),
                 QStringLiteral("--config-file=") + configuration});
    QVERIFY(m_bus.waitForStarted());
    while (!m_bus.canReadLine())
        QVERIFY(m_bus.waitForReadyRead(5000));
    const QByteArray address = m_bus.readLine().trimmed();
    QVERIFY(!address.isEmpty());
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", address);

    qDBusRegisterMetaType<Identity>();
    qDBusRegisterMetaType<QList<Identity>>();
    qDBusRegisterMetaType<QMap<QString, QString>>();
    m_daemon = QDBusConnection::connectToBus(QString::fromLatin1(address), QStringLiteral("fake-polkitd"));
    QVERIFY(m_daemon.isConnected());
    m_polkitd.moveToThread(&m_thread);
    m_thread.start();
    QVERIFY(m_daemon.registerVirtualObject(QLatin1String(kPath), &m_polkitd));
}

void SilentPolkitdTest::init()
{
    m_polkitd.reset(FakePolkitd::Mode::Answer);
    QVERIFY(m_daemon.registerService(QLatin1String(kService)));
}

void SilentPolkitdTest::cleanup()
{
    // Nothing waits for the next case: all agents share one thread, so this one
    // registers after the calls of the agents before it.
    m_polkitd.wake(m_daemon);
    auto last = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    last->registerAgent();
    QTRY_VERIFY(last->registered());
    m_polkitd.reset(FakePolkitd::Mode::Answer);
    last.reset();
    QTRY_COMPARE(m_polkitd.unregistrations(), 1);
}

void SilentPolkitdTest::cleanupTestCase()
{
    QDBusConnection::disconnectFromBus(QStringLiteral("fake-polkitd"));
    m_thread.quit();
    QVERIFY(m_thread.wait());
    m_bus.terminate();
    QVERIFY(m_bus.waitForFinished());
}

QDBusPendingCall SilentPolkitdTest::begin(const QString& cookie)
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_polkitd.agentService(), agentPath(), QLatin1String(kAgentInterface), QStringLiteral("BeginAuthentication"));
    const Identity root{QStringLiteral("unix-user"), {{QStringLiteral("uid"), 0U}}};
    call << QStringLiteral("org.test.action") << QStringLiteral("A message") << QStringLiteral("icon")
         << QVariant::fromValue(QMap<QString, QString>{{QStringLiteral("key"), QStringLiteral("value")}}) << cookie
         << QVariant::fromValue(QList<Identity>{root});
    return m_daemon.asyncCall(call);
}

void SilentPolkitdTest::silentDaemonDoesNotStopTheEventLoop()
{
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    LoopWatch watch;
    agent.registerAgent();
    QTRY_VERIFY(m_polkitd.isAsked());
    QTest::qWait(300);
    QVERIFY(!agent.registered());
    QVERIFY2(watch.longest() < kNoWait, qPrintable(QStringLiteral("%1 ms").arg(watch.longest())));
}

void SilentPolkitdTest::lateAnswerRegisters()
{
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    QSignalSpy changed(&agent, &PolkitAgent::registeredChanged);
    QSignalSpy failed(&agent, &PolkitAgent::registrationFailed);
    agent.registerAgent();
    QTRY_VERIFY(m_polkitd.isAsked());
    m_polkitd.wake(m_daemon);
    QTRY_VERIFY(agent.registered());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(failed.count(), 0);
}

void SilentPolkitdTest::secondRegistrationWaitsWithTheFirst()
{
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    QSignalSpy changed(&agent, &PolkitAgent::registeredChanged);
    agent.registerAgent();
    QTRY_VERIFY(m_polkitd.isAsked());
    agent.registerAgent();
    m_polkitd.wake(m_daemon);
    QTRY_VERIFY(agent.registered());
    agent.registerAgent();
    QTest::qWait(100);
    QCOMPARE(m_polkitd.registrations(), 1);
    QCOMPARE(changed.count(), 1);
}

void SilentPolkitdTest::refusalIsReportedAndCanBeRepeated()
{
    m_polkitd.setMode(FakePolkitd::Mode::Refuse);
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    QSignalSpy changed(&agent, &PolkitAgent::registeredChanged);
    QSignalSpy failed(&agent, &PolkitAgent::registrationFailed);
    agent.registerAgent();
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(!agent.registered());
    QCOMPARE(changed.count(), 0);

    m_polkitd.setMode(FakePolkitd::Mode::Answer);
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());
    QCOMPARE(failed.count(), 1);
}

// The call timed out here, and polkitd accepted it after that.
void SilentPolkitdTest::lateRegistrationDoesNotBlockTheNextOne()
{
    m_polkitd.setMode(FakePolkitd::Mode::LateRegistration);
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    QSignalSpy failed(&agent, &PolkitAgent::registrationFailed);
    agent.registerAgent();
    QTRY_COMPARE(failed.count(), 1);
    m_polkitd.setMode(FakePolkitd::Mode::Answer);
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());
    QCOMPARE(failed.count(), 1);
}

void SilentPolkitdTest::failureKeepsTheAgentWithTheSamePath()
{
    PolkitAgent first(QStringLiteral("test-session"), agentPath());
    first.registerAgent();
    QTRY_VERIFY(first.registered());
    PolkitAgent second(QStringLiteral("test-session"), agentPath());
    QSignalSpy failed(&second, &PolkitAgent::registrationFailed);
    second.registerAgent();
    QTRY_COMPARE(failed.count(), 1);
    QTest::qWait(100);
    QCOMPARE(m_polkitd.unregistrations(), 0);
}

void SilentPolkitdTest::endWhileRegistrationWaits()
{
    m_polkitd.setMode(FakePolkitd::Mode::SilentRegistration);
    auto agent = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    agent->registerAgent();
    QTRY_COMPARE(m_polkitd.registrations(), 1);
    QElapsedTimer timer;
    timer.start();
    agent.reset();
    QVERIFY2(timer.elapsed() < kNoWait, qPrintable(QStringLiteral("%1 ms").arg(timer.elapsed())));

    // The answer comes after the end: nobody is the agent afterwards.
    m_polkitd.wake(m_daemon);
    QTRY_COMPARE(m_polkitd.unregistrations(), 1);
    QCOMPARE(m_polkitd.registrations(), 1);
}

void SilentPolkitdTest::endWhileTheDaemonIsSilent()
{
    auto agent = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    agent->registerAgent();
    QTRY_VERIFY(agent->registered());
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    QElapsedTimer timer;
    timer.start();
    agent.reset();
    QVERIFY2(timer.elapsed() < kNoWait, qPrintable(QStringLiteral("%1 ms").arg(timer.elapsed())));
}

void SilentPolkitdTest::restartedDaemonDoesNotStopTheEventLoop()
{
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());
    m_polkitd.setMode(FakePolkitd::Mode::SilentRegistration);
    LoopWatch watch;
    QVERIFY(m_daemon.unregisterService(QLatin1String(kService)));
    QVERIFY(m_daemon.registerService(QLatin1String(kService)));
    QTRY_COMPARE(m_polkitd.registrations(), 2);
    QTest::qWait(300);
    QVERIFY2(watch.longest() < kNoWait, qPrintable(QStringLiteral("%1 ms").arg(watch.longest())));

    // The agent gets the requests of the new daemon.
    m_polkitd.wake(m_daemon);
    const QDBusPendingCall call = begin(QStringLiteral("cookie"));
    QTRY_VERIFY(agent.activeRequest());
    agent.cancel();
    QTRY_VERIFY(call.isFinished());
}

void SilentPolkitdTest::programEndsWhileRegistrationWaits()
{
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    QProcess program;
    program.setProcessChannelMode(QProcess::ForwardedChannels);
    program.start(QCoreApplication::applicationFilePath(), {QLatin1String(kWaitingProgram)});
    QTRY_VERIFY(m_polkitd.isAsked());
    program.closeWriteChannel();
    QVERIFY(program.waitForFinished(kNoWait));
    QCOMPARE(program.exitStatus(), QProcess::NormalExit);
    QCOMPARE(program.exitCode(), 0);
}

// Qt delivers no more events to a thread when the application is gone.
void SilentPolkitdTest::agentThatEndsAfterTheApplicationUnregisters()
{
    QProcess program;
    program.setProcessChannelMode(QProcess::ForwardedChannels);
    program.start(QCoreApplication::applicationFilePath(), {QLatin1String(kChildProgram)});
    QVERIFY(program.waitForFinished(kNoWait));
    QCOMPARE(program.exitStatus(), QProcess::NormalExit);
    QCOMPARE(program.exitCode(), 0);
    QCOMPARE(m_polkitd.registrations(), 2);
    QTRY_COMPARE(m_polkitd.unregistrations(), 2);
}

void SilentPolkitdTest::newAgentWhileAnOldRegistrationWaits()
{
    m_polkitd.setMode(FakePolkitd::Mode::Silent);
    auto first = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    first->registerAgent();
    QTRY_VERIFY(m_polkitd.isAsked());
    first.reset();

    PolkitAgent second(QStringLiteral("test-session"), agentPath());
    second.registerAgent();
    QVERIFY(!second.registered());
    m_polkitd.wake(m_daemon);
    QTRY_VERIFY(second.registered());

    // The second agent gets the requests, not the one that is gone.
    const QDBusPendingCall call = begin(QStringLiteral("cookie"));
    QTRY_VERIFY(second.activeRequest());
    second.cancel();
    QTRY_VERIFY(call.isFinished());
    QVERIFY(!call.isError());
}

void SilentPolkitdTest::endUnregisters()
{
    auto agent = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    agent->registerAgent();
    QTRY_VERIFY(agent->registered());
    agent.reset();
    QTRY_COMPARE(m_polkitd.unregistrations(), 1);
}

void SilentPolkitdTest::requestAndAnswerCrossTheThread()
{
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());

    QThread* thread = nullptr;
    connect(&agent, &PolkitAgent::authenticationRequested, &agent, [&thread] {
        thread = QThread::currentThread();
    });
    const QDBusPendingCall call = begin(QStringLiteral("cookie"));
    QTRY_VERIFY(agent.activeRequest());
    QCOMPARE(thread, agent.thread());
    QCOMPARE(agent.activeRequest()->actionId(), QStringLiteral("org.test.action"));
    QCOMPARE(agent.activeRequest()->message(), QStringLiteral("A message"));
    QCOMPARE(agent.activeRequest()->details().value(QStringLiteral("key")).toString(), QStringLiteral("value"));
    QCOMPARE(agent.activeRequest()->identities().size(), 1);
    QTest::qWait(100);
    QVERIFY(!call.isFinished());

    agent.cancel();
    QVERIFY(!agent.activeRequest());
    QTRY_VERIFY(call.isFinished());
    QVERIFY(!call.isError());
}

void SilentPolkitdTest::withdrawnRequestIsCancelled()
{
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());
    QSignalSpy cancelled(&agent, &PolkitAgent::authenticationCancelled);
    const QDBusPendingCall call = begin(QStringLiteral("cookie"));
    QTRY_VERIFY(agent.activeRequest());

    QDBusMessage withdraw = QDBusMessage::createMethodCall(
        m_polkitd.agentService(), agentPath(), QLatin1String(kAgentInterface), QStringLiteral("CancelAuthentication"));
    withdraw << QStringLiteral("cookie");
    m_daemon.asyncCall(withdraw);
    QTRY_COMPARE(cancelled.count(), 1);
    QVERIFY(!agent.activeRequest());
    QTRY_VERIFY(call.isFinished());
}

void SilentPolkitdTest::endAnswersTheOpenRequest()
{
    auto agent = std::make_unique<PolkitAgent>(QStringLiteral("test-session"), agentPath());
    agent->registerAgent();
    QTRY_VERIFY(agent->registered());
    const QDBusPendingCall call = begin(QStringLiteral("cookie"));
    QTRY_VERIFY(agent->activeRequest());
    agent.reset();
    QTRY_VERIFY(call.isFinished());
    QVERIFY(!call.isError());
}

void SilentPolkitdTest::newRequestAnswersTheOldOne()
{
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    agent.registerAgent();
    QTRY_VERIFY(agent.registered());
    const QDBusPendingCall first = begin(QStringLiteral("first"));
    QTRY_VERIFY(agent.activeRequest());
    const QDBusPendingCall second = begin(QStringLiteral("second"));
    QTRY_VERIFY(first.isFinished());
    QTRY_VERIFY(agent.activeRequest() && agent.activeRequest()->cookie() == QLatin1String("second"));
    QVERIFY(!second.isFinished());
    agent.cancel();
    QTRY_VERIFY(second.isFinished());
}

namespace {

int runWaitingProgram(QCoreApplication& app)
{
    PolkitAgent agent(QStringLiteral("test-session"), agentPath());
    agent.registerAgent();
    const QSocketNotifier input(0, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    return app.exec();
}

int runChildProgram(QCoreApplication& app)
{
    // Two agents: the thread of the agents stops at the end of the last one.
    int waiting = 2;
    for (const QString& path : {agentPath(), QStringLiteral("/org/phosphor_works/test/SecondAgent")}) {
        auto* agent = new PolkitAgent(QStringLiteral("test-session"), path, &app);
        QObject::connect(agent, &PolkitAgent::registeredChanged, &app, [&waiting] {
            if (--waiting == 0)
                QCoreApplication::quit();
        });
        agent->registerAgent();
    }
    return app.exec();
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QLatin1String(kWaitingProgram)))
        return runWaitingProgram(app);
    if (app.arguments().contains(QLatin1String(kChildProgram)))
        return runChildProgram(app);
    SilentPolkitdTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_silentpolkitd.moc"
