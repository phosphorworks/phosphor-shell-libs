// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorServicePipeWire/PipeWireConnection.h>
#include <PhosphorServicePipeWire/PwAudioProbe.h>
#include <PhosphorServicePipeWire/PwNodeModel.h>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace PhosphorServicePipeWire;

// All writes and captured samples belong to a private PipeWire server. The
// policy-only WirePlumber profile never enumerates the host's audio hardware.
class TestAudioDetails : public QObject
{
    Q_OBJECT
    QTemporaryDir sandbox;
    QProcess server;
    QProcess policy;
    QProcess player;
    std::unique_ptr<PipeWireConnection> connection;

    static void stop(QProcess& process)
    {
        if (process.state() == QProcess::NotRunning)
            return;
        process.terminate();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished();
        }
    }
    QByteArray command(const QString& program, const QStringList& arguments)
    {
        QProcess process;
        process.start(program, arguments);
        if (!process.waitForFinished(5000) || process.exitCode() != 0) {
            QTest::qFail(qPrintable(program + QStringLiteral(": ") + QString::fromUtf8(process.readAllStandardError())),
                         __FILE__, __LINE__);
            return {};
        }
        return process.readAllStandardOutput();
    }
    PwNode* node(const QString& name) const
    {
        for (auto* node : connection->nodes())
            if (node->name() == name)
                return node;
        return nullptr;
    }
    bool linkedTo(quint32 stream, quint32 sink)
    {
        const auto objects = QJsonDocument::fromJson(command(QStringLiteral("pw-dump"), {})).array();
        for (const auto& value : objects) {
            const auto object = value.toObject();
            if (object.value(QStringLiteral("type")).toString() != QLatin1String("PipeWire:Interface:Link"))
                continue;
            const auto info = object.value(QStringLiteral("info")).toObject();
            if (info.value(QStringLiteral("output-node-id")).toInt() == static_cast<int>(stream)
                && info.value(QStringLiteral("input-node-id")).toInt() == static_cast<int>(sink))
                return true;
        }
        return false;
    }
private Q_SLOTS:
    void initTestCase()
    {
        for (const auto& executable : {"pipewire", "wireplumber", "pw-cli", "pw-cat", "pw-dump", "pw-link"})
            if (QStandardPaths::findExecutable(QString::fromLatin1(executable)).isEmpty())
                QSKIP("Private PipeWire integration requires PipeWire tools and WirePlumber");
        QVERIFY(sandbox.isValid());
        const auto config = sandbox.path() + QStringLiteral("/config");
        QVERIFY(QDir().mkpath(config));
        qputenv("PIPEWIRE_RUNTIME_DIR", sandbox.path().toUtf8());
        qputenv("PIPEWIRE_REMOTE", "pipewire-0");
        qputenv("XDG_CONFIG_HOME", config.toUtf8());
        qputenv("XDG_STATE_HOME", (sandbox.path() + QStringLiteral("/state")).toUtf8());
        qunsetenv("PIPEWIRE_CONFIG_DIR");
        qunsetenv("PIPEWIRE_CONFIG_NAME");
        server.start(QStringLiteral("pipewire"));
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(sandbox.path() + QStringLiteral("/pipewire-0")), 5000);
        policy.start(QStringLiteral("wireplumber"), {QStringLiteral("--profile=policy")});
        QVERIFY(policy.waitForStarted());
        for (const auto& name : {QStringLiteral("fixture_a"), QStringLiteral("fixture_b")}) {
            command(QStringLiteral("pw-cli"),
                    {QStringLiteral("create-node"), QStringLiteral("adapter"),
                     QStringLiteral("{ factory.name=support.null-audio-sink node.name=%1 media.class=Audio/Sink "
                                    "audio.position=[FL FR] object.linger=true }")
                         .arg(name)});
        }
        // Not each package of PipeWire has the plugin audiotestsrc. A virtual
        // source has the sound that a program plays into it.
        command(QStringLiteral("pw-cli"),
                {QStringLiteral("create-node"), QStringLiteral("adapter"),
                 QStringLiteral("{ factory.name=support.null-audio-sink node.name=fixture_mic "
                                "media.class=Audio/Source/Virtual "
                                "audio.position=[MONO] object.linger=true }")});
        connection = std::make_unique<PipeWireConnection>();
        connection->connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(connection->isConnected(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(node(QStringLiteral("fixture_a")) && node(QStringLiteral("fixture_b"))
                                     && node(QStringLiteral("fixture_mic")),
                                 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!connection->defaultSinkName().isEmpty(), 5000);
        player.start(QStringLiteral("pw-cat"),
                     {QStringLiteral("--playback"), QStringLiteral("--raw"), QStringLiteral("--format=f32"),
                      QStringLiteral("--target=fixture_a"), QStringLiteral("--properties"),
                      QStringLiteral("{ node.name=fixture_player application.name=FixturePlayer "
                                     "application.icon-name=audio-headphones media.name=FixtureMusic }"),
                      QStringLiteral("/dev/zero")});
        QVERIFY(player.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(
            node(QStringLiteral("fixture_player")) && node(QStringLiteral("fixture_player"))->running(), 5000);
    }
    void defaultsVolumeAndMuteFollowServerEcho()
    {
        QSignalSpy errors(connection.get(), &PipeWireConnection::operationFailed);
        connection->setDefaultSink(QStringLiteral("fixture_b"));
        QTRY_COMPARE(connection->defaultSinkName(), QStringLiteral("fixture_b"));
        connection->setDefaultSource(QStringLiteral("fixture_mic"));
        QTRY_COMPARE(connection->defaultSourceName(), QStringLiteral("fixture_mic"));
        auto* sink = node(QStringLiteral("fixture_b"));
        QTRY_VERIFY(!sink->volumes().isEmpty());
        sink->setVolume(0.37);
        QTRY_VERIFY(qAbs(sink->volumes().first() - 0.37) < 0.001);
        // The level is the scale that wpctl shows: an amplitude of 0.14 is 52 %.
        sink->setVolume(0.14);
        QTRY_COMPARE(qRound(sink->volumeLevel() * 100), 52);
        sink->setVolumeLevel(0.5);
        QTRY_VERIFY(qAbs(sink->volumes().first() - 0.125) < 0.001);
        QCOMPARE(qRound(sink->volumeLevel() * 100), 50);
        sink->setVolumeLevel(-1);
        QTRY_COMPARE(sink->volumeLevel(), 0.0);
        sink->setMuted(true);
        QTRY_VERIFY(sink->muted());
        sink->setMuted(false);
        QTRY_VERIFY(!sink->muted());
        QVERIFY(errors.isEmpty());
    }
    // A change of the volume keeps the balance of the channels, also over 0.
    void theVolumeKeepsTheBalance()
    {
        auto* sink = node(QStringLiteral("fixture_b"));
        QVERIFY(sink);
        const auto has = [sink](double left, double right) {
            const auto volumes = sink->volumes();
            return volumes.size() == 2 && qAbs(volumes.at(0) - left) < 0.0001 && qAbs(volumes.at(1) - right) < 0.0001;
        };
        // The level is the one of the louder channel, on each side.
        sink->setVolumes({0.0625, 0.125});
        QTRY_VERIFY(has(0.0625, 0.125));
        QCOMPARE(qRound(sink->volumeLevel() * 100), 50);
        sink->setVolumeLevel(1);
        QTRY_VERIFY(has(0.5, 1));
        QCOMPARE(qRound(sink->volumeLevel() * 100), 100);
        sink->setVolumeLevel(0);
        QTRY_VERIFY(has(0, 0));
        QCOMPARE(sink->volumeLevel(), 0.0);
        // Two steps before the server answers.
        sink->setVolumeLevel(0.2);
        sink->setVolumeLevel(0.5);
        QTRY_VERIFY(has(0.0625, 0.125));
        // A channel that is off stays off, and it does not hide the other one.
        sink->setVolumes({0, 0.125});
        QTRY_VERIFY(has(0, 0.125));
        QCOMPARE(qRound(sink->volumeLevel() * 100), 50);
        sink->setVolumeLevel(1);
        QTRY_VERIFY(has(0, 1));
        // Another program sets the channels to one value.
        sink->setVolume(0.125);
        QTRY_VERIFY(has(0.125, 0.125));
        sink->setVolumeLevel(1);
        QTRY_VERIFY(has(1, 1));
        // A boost keeps the balance too.
        sink->setVolumes({0.5, 1});
        QTRY_VERIFY(has(0.5, 1));
        sink->setVolumeLevel(1.5);
        QTRY_VERIFY(has(1.6875, 3.375));
    }
    void streamRoutingChangesLinksAndCanFollowDefault()
    {
        auto* stream = node(QStringLiteral("fixture_player"));
        QCOMPARE(stream->applicationName(), QStringLiteral("FixturePlayer"));
        QCOMPARE(stream->mediaName(), QStringLiteral("FixtureMusic"));
        QCOMPARE(stream->iconName(), QStringLiteral("audio-headphones"));
        QVERIFY(!stream->serial().isEmpty());
        QVERIFY(stream->canMove());
        connection->setStreamTarget(stream->id(), QStringLiteral("fixture_a"));
        QTRY_COMPARE(stream->targetName(), QStringLiteral("fixture_a"));
        QTRY_VERIFY(linkedTo(stream->id(), node(QStringLiteral("fixture_a"))->id()));
        connection->setStreamTarget(stream->id(), QStringLiteral("fixture_b"));
        QTRY_COMPARE(stream->targetName(), QStringLiteral("fixture_b"));
        QTRY_VERIFY(linkedTo(stream->id(), node(QStringLiteral("fixture_b"))->id()));
        connection->setStreamTarget(stream->id(), {});
        QTRY_COMPARE(stream->targetName(), QStringLiteral("-1"));
        connection->setDefaultSink(QStringLiteral("fixture_a"));
        QTRY_VERIFY(linkedTo(stream->id(), node(QStringLiteral("fixture_a"))->id()));
        QSignalSpy errors(connection.get(), &PipeWireConnection::operationFailed);
        connection->setStreamTarget(stream->id(), QStringLiteral("missing_output"));
        QCOMPARE(errors.size(), 1);
        QCOMPARE(stream->targetName(), QStringLiteral("-1"));
        connection->setStreamTarget(node(QStringLiteral("fixture_mic"))->id(), {});
        QCOMPARE(errors.size(), 2);
    }
    void audioTestsUseRealSamplesAndStopCleanly()
    {
        // Noise is the sound of the microphone.
        QProcess voice;
        const auto end = qScopeGuard([&voice] {
            stop(voice);
        });
        voice.start(QStringLiteral("pw-cat"),
                    {QStringLiteral("--playback"), QStringLiteral("--raw"), QStringLiteral("--format=s16"),
                     QStringLiteral("--channels=1"), QStringLiteral("--channel-map=mono"), QStringLiteral("--target=0"),
                     QStringLiteral("--properties"), QStringLiteral("{ node.name=fixture_voice }"),
                     QStringLiteral("/dev/urandom")});
        QVERIFY(voice.waitForStarted());
        // The ports come after the node. A second link of the same ports fails,
        // so this stops at the first one that works.
        QVERIFY(QTest::qWaitFor(
            [] {
                return QProcess::execute(
                           QStringLiteral("pw-link"),
                           {QStringLiteral("fixture_voice:output_MONO"), QStringLiteral("fixture_mic:input_MONO")})
                    == 0;
            },
            5000));
        PwAudioProbe probe;
        QSignalSpy errors(&probe, &PwAudioProbe::error);
        QVERIFY(!probe.listening());
        QVERIFY(!probe.playing());
        QCOMPARE(probe.level(), 0);
        probe.startInputTest(QStringLiteral("fixture_mic"));
        QVERIFY(probe.listening());
        QTRY_VERIFY_WITH_TIMEOUT(probe.level() > 0.01, 5000);
        probe.playTestSound(QStringLiteral("fixture_a"));
        QVERIFY(!probe.listening());
        QVERIFY(probe.playing());
        QCOMPARE(probe.level(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!probe.playing(), 3000);
        QVERIFY2(errors.isEmpty(), errors.isEmpty() ? "" : qPrintable(errors.first().first().toString()));
        probe.startInputTest(QStringLiteral("fixture_mic"));
        QTRY_VERIFY(probe.level() > 0);
        probe.stop();
        QVERIFY(!probe.listening());
        QCOMPARE(probe.level(), 0);
        auto transient = std::make_unique<PwAudioProbe>();
        transient->startInputTest(QStringLiteral("fixture_mic"));
        transient.reset(); // A queued connection/process callback must not outlive the probe.
        probe.playTestSound(QStringLiteral("missing_output"));
        QTRY_VERIFY_WITH_TIMEOUT(!errors.isEmpty(), 7000);
        QVERIFY(!probe.playing());
    }
    void unplugInvalidatesNodesAndRejectsStaleRoutes()
    {
        PwSinkModel sinks;
        sinks.setConnection(connection.get());
        const auto before = sinks.rowCount();
        QPointer<PwNode> sink = node(QStringLiteral("fixture_b"));
        const auto id = sink->id();
        command(QStringLiteral("pw-cli"), {QStringLiteral("destroy"), QString::number(id)});
        QTRY_VERIFY(sink.isNull());
        QTRY_COMPARE(sinks.rowCount(), before - 1);
        QSignalSpy errors(connection.get(), &PipeWireConnection::operationFailed);
        connection->setStreamTarget(node(QStringLiteral("fixture_player"))->id(), QStringLiteral("fixture_b"));
        QCOMPARE(errors.size(), 1);
    }
    void cleanupTestCase()
    {
        connection.reset();
        stop(player);
        stop(policy);
        stop(server);
    }
};
QTEST_GUILESS_MAIN(TestAudioDetails)
#include "test_audio_details.moc"
