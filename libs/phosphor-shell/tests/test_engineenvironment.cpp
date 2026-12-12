// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// ShellEngine::addEngineEnvironment(): each engine that a load or a reload
// makes sees the variable while it is made and its hooks run. The shell QML
// and the programs that it starts do not see it.
//
// The shell is built against a mock layer-shell transport, so no compositor
// is involved and the panels materialize under the offscreen QPA.

#include <PhosphorLayer/SurfaceFactory.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorShell/ShellEngine.h>

#include "mocks/mockscreenprovider.h"
#include "mocks/mocktransport.h"

#include <QFile>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace PhosphorShell;

namespace {

constexpr char kName[] = "PHOSPHORSHELL_TEST_ENGINE_ENVIRONMENT";

// The shell QML writes what it sees into the recorder that the test gives it.
// %1 is kName.
constexpr auto kShellQml = R"(
import QtQuick
import Phosphor.Shell

Item {
    Component.onCompleted: {
        recorder.objectName = Environment.has("%1") ? "seen" : "clean";
    }

    PanelWindow {
        edge: PanelWindow.Top
        thickness: 30
    }
}
)";

} // namespace

class TestEngineEnvironment : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // ShellEngine keeps its wallpaper store in the app's folder, which a
    // process names before anything reads a path.
    void initTestCase()
    {
        PhosphorPaths::setAppDirectoryName(QStringLiteral("phosphorshell-test"));
    }
    void cleanup()
    {
        qunsetenv(kName);
    }
    void eachEngineSeesTheVariableAndTheShellDoesNot();
};

void TestEngineEnvironment::eachEngineSeesTheVariableAndTheShellDoesNot()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("shell.qml"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QString::fromUtf8(kShellQml).arg(QLatin1String(kName)).toUtf8()) > 0);
    file.close();

    PhosphorLayer::Testing::MockTransport transport;
    PhosphorLayer::Testing::MockScreenProvider screens;
    PhosphorLayer::SurfaceFactory factory(PhosphorLayer::Testing::makeDeps(&transport, &screens));

    // Before the engine, which holds the hook and the context property that
    // point to them until it goes.
    QStringList seenByHooks;
    QObject recorder;

    ShellEngine::Deps deps;
    deps.surfaceFactory = &factory;
    deps.screenProvider = &screens;
    deps.shellName = QStringLiteral("phosphorshell-test");
    ShellEngine engine(deps);

    // The process set the variable for its engines, as a call in main() does.
    qputenv(kName, "0");
    engine.addEngineEnvironment(kName, "0");
    QVERIFY2(!qEnvironmentVariableIsSet(kName), "the variable leaves the environment at once");

    engine.addEngineHook([&seenByHooks, &recorder](QQmlEngine* qml) {
        seenByHooks << (qEnvironmentVariableIsSet(kName) ? qEnvironmentVariable(kName) : QStringLiteral("unset"));
        qml->rootContext()->setContextProperty(QStringLiteral("recorder"), &recorder);
    });

    QVERIFY(engine.load(QUrl::fromLocalFile(path)));
    QCOMPARE(seenByHooks, QStringList{QStringLiteral("0")});
    QVERIFY2(!qEnvironmentVariableIsSet(kName), "the variable is gone after the load");
    QCOMPARE(recorder.objectName(), QStringLiteral("clean"));

    recorder.setObjectName(QString());
    QSignalSpy reloaded(&engine, &ShellEngine::reloaded);
    engine.requestReload();
    QVERIFY2(reloaded.wait(5000), "the shell reloaded");
    QCOMPARE(seenByHooks, (QStringList{QStringLiteral("0"), QStringLiteral("0")}));
    QVERIFY2(!qEnvironmentVariableIsSet(kName), "the variable is gone after the reload");
    QCOMPARE(recorder.objectName(), QStringLiteral("clean"));
}

QTEST_MAIN(TestEngineEnvironment)
#include "test_engineenvironment.moc"
