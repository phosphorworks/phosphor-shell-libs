// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorTheme/MatugenRunner.h>

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPointer>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QUrl>
#include <QVariantMap>

#include <utility>

using namespace PhosphorTheme;

// Matugen integration is exercised via parseMatugenJson with prebaked
// JSON fixtures. The tests never need matugen on PATH: the arguments of a
// run are checked with a small script that stands in for it.

class TestMatugenRunner : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cleanup();
    void parse_handlesWrappedDarkLight();
    void parse_handlesSingleModeColorsObject();
    void parse_handlesBareModeAtRoot();
    void parse_rejectsMalformed();
    void parse_ignoresNonStringValues();
    void parse_handlesV4PerTokenNesting();
    void parse_v4FallsBackToDefaultWhenModeMissing();
    void run_emitsFailedOnMissingWallpaper();
    void runUrl_rejectsNonLocalUrl();
    void runUrl_routesLocalUrlThroughStringOverload();
    void run_normalisesRelativePathToAbsolute();
    void run_syncFailDoesNotEmitDoubleRunningChanged();
    void cancel_onIdleRunnerIsNoOp();
    void setters_onlyEmitOnChange();
    void run_passesTheTypeAndGivesBothModes();
    void run_rejectsAnUnknownType();
    void modes_needDataOfEachMode();
    void destroyingARunnerInFlightEmitsNothing();
    void run_givesAnImageThatMatugenCannotReadAsAPng();
    void run_failsAtOnceOnAnImageThatQtCannotCopy();
    void cancel_dropsTheCopyOfTheImage();
    void run_deletesItsProcessWhenItEnds_data();
    void run_deletesItsProcessWhenItEnds();
};

// A runner deletes its process with an event, and a test can end before it.
void TestMatugenRunner::cleanup()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void TestMatugenRunner::parse_handlesWrappedDarkLight()
{
    MatugenRunner r;
    const QByteArray payload = R"({
        "colors": {
            "dark":  { "primary": "#112233", "on_primary": "#FFFFFF" },
            "light": { "primary": "#AABBCC", "on_primary": "#000000" }
        }
    })";
    const auto dark = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(dark.value(QStringLiteral("primary")).value<QColor>(), QColor("#112233"));

    const auto light = r.parseMatugenJson(payload, QStringLiteral("light"));
    QCOMPARE(light.value(QStringLiteral("primary")).value<QColor>(), QColor("#AABBCC"));
}

void TestMatugenRunner::parse_handlesSingleModeColorsObject()
{
    MatugenRunner r;
    // Older matugen schema: colors map directly under "colors", no
    // dark/light wrapper. Treat it as the requested mode.
    const QByteArray payload = R"({"colors": {"primary": "#112233"}})";
    const auto m = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(m.value(QStringLiteral("primary")).value<QColor>(), QColor("#112233"));
}

void TestMatugenRunner::parse_handlesBareModeAtRoot()
{
    MatugenRunner r;
    const QByteArray payload = R"({"dark": {"primary": "#112233"}})";
    const auto m = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(m.value(QStringLiteral("primary")).value<QColor>(), QColor("#112233"));
}

void TestMatugenRunner::parse_rejectsMalformed()
{
    MatugenRunner r;
    QVERIFY(r.parseMatugenJson("not json", QStringLiteral("dark")).isEmpty());
    QVERIFY(r.parseMatugenJson("[]", QStringLiteral("dark")).isEmpty());
}

void TestMatugenRunner::parse_ignoresNonStringValues()
{
    MatugenRunner r;
    const QByteArray payload = R"({
        "colors": { "dark": { "primary": "#112233", "version": 1, "junk": null } }
    })";
    const auto m = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(m.size(), 1);
    QCOMPARE(m.value(QStringLiteral("primary")).value<QColor>(), QColor("#112233"));
}

void TestMatugenRunner::parse_handlesV4PerTokenNesting()
{
    // matugen v4+ shape: each token is its own object containing
    // `dark` / `light` / `default` sub-keys, each holding `{ "color": "..." }`.
    MatugenRunner r;
    const QByteArray payload = R"({
        "colors": {
            "primary": {
                "dark":    { "color": "#112233" },
                "light":   { "color": "#AABBCC" },
                "default": { "color": "#112233" }
            },
            "background": {
                "dark":    { "color": "#000000" },
                "light":   { "color": "#FFFFFF" },
                "default": { "color": "#000000" }
            }
        }
    })";
    const auto dark = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(dark.value(QStringLiteral("primary")).value<QColor>(), QColor("#112233"));
    QCOMPARE(dark.value(QStringLiteral("background")).value<QColor>(), QColor("#000000"));

    const auto light = r.parseMatugenJson(payload, QStringLiteral("light"));
    QCOMPARE(light.value(QStringLiteral("primary")).value<QColor>(), QColor("#AABBCC"));
    QCOMPARE(light.value(QStringLiteral("background")).value<QColor>(), QColor("#FFFFFF"));
}

void TestMatugenRunner::parse_v4FallsBackToDefaultWhenModeMissing()
{
    // If the requested mode isn't present for a token, fall back to
    // `default` rather than dropping the token outright. Hardens us
    // against future matugen schema changes that might omit a mode.
    MatugenRunner r;
    const QByteArray payload = R"({
        "colors": {
            "primary": { "default": { "color": "#445566" } }
        }
    })";
    const auto m = r.parseMatugenJson(payload, QStringLiteral("dark"));
    QCOMPARE(m.value(QStringLiteral("primary")).value<QColor>(), QColor("#445566"));
}

void TestMatugenRunner::run_emitsFailedOnMissingWallpaper()
{
    // Path-validation runs synchronously before spawning matugen, so
    // this test doesn't depend on the binary being installed.
    MatugenRunner r;
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    QSignalSpy runSpy(&r, &MatugenRunner::runningChanged);
    r.run(QStringLiteral("/definitely/does/not/exist.jpg"));
    QCOMPARE(failedSpy.count(), 1);
    QCOMPARE(failedSpy.first().at(0).toString(), QStringLiteral("/definitely/does/not/exist.jpg"));
    QVERIFY(!r.isRunning());
    // The sync-fail path returns before constructing m_process, so
    // runningChanged must not fire.
    QCOMPARE(runSpy.count(), 0);
}

void TestMatugenRunner::runUrl_rejectsNonLocalUrl()
{
    // The QUrl overload is the QML entry point. A non-file URL must be
    // rejected via the failed signal so a passing-but-wrong QML call
    // surfaces visibly instead of spawning matugen with a malformed
    // argument.
    MatugenRunner r;
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    QSignalSpy runSpy(&r, &MatugenRunner::runningChanged);
    r.run(QUrl(QStringLiteral("https://example.com/img.jpg")));
    QCOMPARE(failedSpy.count(), 1);
    QCOMPARE(failedSpy.first().at(0).toString(), QStringLiteral("https://example.com/img.jpg"));
    QVERIFY(failedSpy.first().at(1).toString().contains(QStringLiteral("not a local file")));
    QCOMPARE(runSpy.count(), 0);
    QVERIFY(!r.isRunning());
}

void TestMatugenRunner::runUrl_routesLocalUrlThroughStringOverload()
{
    // A local-file URL pointing at a missing path must route through the
    // string overload and produce the same "wallpaper does not exist"
    // failure as a raw missing path, with the converted local path in
    // the signal payload (not the URL string).
    MatugenRunner r;
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    const QString missing = QStringLiteral("/definitely/does/not/exist-url.jpg");
    r.run(QUrl::fromLocalFile(missing));
    QCOMPARE(failedSpy.count(), 1);
    QCOMPARE(failedSpy.first().at(0).toString(), missing);
}

void TestMatugenRunner::run_normalisesRelativePathToAbsolute()
{
    // Flag-injection hardening: a wallpaper named "-foo.jpg" passed as
    // a relative path would otherwise be parsed by matugen's clap as a
    // flag. run() canonicalizes to an absolute "/..." path before the
    // subprocess sees it. We can observe this only through the failed
    // signal's payload, since the sync-success path requires a real
    // binary, so we point matugenBinary at /nonexistent to force a
    // synchronous FailedToStart and inspect the path that was passed.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString fileName = QStringLiteral("-flag-shaped-name.jpg");
    const QString absolutePath = tmp.filePath(fileName);
    {
        QFile f(absolutePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a real image");
    }

    MatugenRunner r;
    r.setMatugenBinary(QStringLiteral("/nonexistent/binary/matugen"));
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);

    // Pass relative path; chdir to the temp dir so the relative form
    // resolves correctly. Restore cwd at scope end.
    const QString originalCwd = QDir::currentPath();
    QVERIFY(QDir::setCurrent(tmp.path()));
    r.run(QStringLiteral("./") + fileName);
    QVERIFY(QDir::setCurrent(originalCwd));

    QVERIFY(failedSpy.wait(2000) || failedSpy.count() >= 1);
    QVERIFY(failedSpy.count() >= 1);
    const QString reported = failedSpy.first().at(0).toString();
    QVERIFY2(reported.startsWith(QLatin1Char('/')),
             qPrintable(QStringLiteral("expected absolute path, got '%1'").arg(reported)));
    QVERIFY(reported.endsWith(fileName));
}

void TestMatugenRunner::run_syncFailDoesNotEmitDoubleRunningChanged()
{
    // runningChanged contract. A run against a missing binary flips
    // state to Starting synchronously inside QProcess::start() and then
    // back to NotRunning asynchronously when Qt delivers errorOccurred.
    // With the edge-trigger tracking in place we get exactly TWO emits.
    //   1. false to true after start() returns (state == Starting)
    //   2. true to false after errorOccurred runs disposeProcess
    // An even-count assertion would pass a never-emit regression with
    // count == 0; a count == 1 catches the original stray-emit bug; a
    // count > 2 catches the spurious-edge regression. The right shape
    // is exactly 2.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.jpg"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a real image");
    }

    MatugenRunner r;
    r.setMatugenBinary(QStringLiteral("/nonexistent/binary/matugen"));
    QSignalSpy runSpy(&r, &MatugenRunner::runningChanged);
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);

    r.run(wallpaper);
    QVERIFY(failedSpy.wait(2000) || failedSpy.count() >= 1);
    QVERIFY(failedSpy.count() >= 1);
    QCOMPARE(runSpy.count(), 2);
    QVERIFY(!r.isRunning());
}

void TestMatugenRunner::cancel_onIdleRunnerIsNoOp()
{
    // cancel() on an idle runner must not spuriously emit
    // runningChanged. Spurious signals would invalidate UI busy
    // indicators bound to the property.
    MatugenRunner r;
    QSignalSpy runSpy(&r, &MatugenRunner::runningChanged);
    r.cancel();
    QCOMPARE(runSpy.count(), 0);
}

void TestMatugenRunner::setters_onlyEmitOnChange()
{
    MatugenRunner r;
    QSignalSpy binSpy(&r, &MatugenRunner::matugenBinaryChanged);
    QSignalSpy modeSpy(&r, &MatugenRunner::modeChanged);
    QSignalSpy prefSpy(&r, &MatugenRunner::preferChanged);
    QSignalSpy typeSpy(&r, &MatugenRunner::typeChanged);

    // Same value is a no-op (CLAUDE.md "only emit signals when value
    // actually changes").
    r.setMatugenBinary(r.matugenBinary());
    r.setMode(r.mode());
    r.setPrefer(r.prefer());
    r.setType(r.type());
    QCOMPARE(typeSpy.count(), 0);
    QCOMPARE(binSpy.count(), 0);
    QCOMPARE(modeSpy.count(), 0);
    QCOMPARE(prefSpy.count(), 0);

    r.setMatugenBinary(QStringLiteral("/usr/local/bin/matugen"));
    r.setMode(QStringLiteral("light"));
    r.setPrefer(QStringLiteral("darkness"));
    r.setType(QStringLiteral("neutral"));
    QCOMPARE(typeSpy.count(), 1);
    QCOMPARE(binSpy.count(), 1);
    QCOMPARE(modeSpy.count(), 1);
    QCOMPARE(prefSpy.count(), 1);
}

// A stand-in for matugen: a script that writes its arguments to a file and
// prints a v4 palette with two modes.
void TestMatugenRunner::run_passesTheTypeAndGivesBothModes()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.png"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("image");
    }
    const QString argsFile = tmp.filePath(QStringLiteral("args"));
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    {
        QFile f(binary);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nprintf '%s\\n' \"$@\" > '%1'\n"
                               "echo '{\"colors\":{\"primary\":{\"dark\":{\"color\":\"#85d2e7\"},"
                               "\"light\":{\"color\":\"#00687a\"}}}}'\n")
                    .arg(argsFile)
                    .toUtf8());
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    MatugenRunner r;
    r.setMatugenBinary(binary);
    r.setType(QStringLiteral("neutral"));
    QSignalSpy schemeSpy(&r, &MatugenRunner::schemeReady);
    QSignalSpy paletteSpy(&r, &MatugenRunner::paletteReady);
    r.run(wallpaper);
    QVERIFY(paletteSpy.wait(5000));
    QCOMPARE(schemeSpy.count(), 1);
    const auto modes = schemeSpy.first().first().toMap();
    QCOMPARE(modes.value(QStringLiteral("dark")).toMap().value(QStringLiteral("primary")).value<QColor>(),
             QColor(QStringLiteral("#85d2e7")));
    QCOMPARE(modes.value(QStringLiteral("light")).toMap().value(QStringLiteral("primary")).value<QColor>(),
             QColor(QStringLiteral("#00687a")));

    QFile args(argsFile);
    QVERIFY(args.open(QIODevice::ReadOnly));
    const QStringList passed = QString::fromUtf8(args.readAll()).split(u'\n', Qt::SkipEmptyParts);
    const auto type = passed.indexOf(QStringLiteral("--type"));
    QVERIFY(type >= 0);
    QCOMPARE(passed.value(type + 1), QStringLiteral("scheme-neutral"));
    // matugen gives only its JSON: it does not render the templates of the
    // user's matugen config, set the wallpaper or run hooks.
    QVERIFY(passed.contains(QStringLiteral("--dry-run")));
}

// A light mode must come from light data: single-mode output, or tokens
// without a light entry, give no modes rather than dark colors as light.
void TestMatugenRunner::modes_needDataOfEachMode()
{
    MatugenRunner r;
    QVERIFY(r.parseMatugenModes(R"({"colors":{"primary":"#85d2e7","surface":"#101415"}})").isEmpty());
    QVERIFY(r.parseMatugenModes(R"({"colors":{"primary":{"dark":{"color":"#85d2e7"}},
        "surface":{"dark":{"color":"#101415"}}}})")
                .isEmpty());
    QVERIFY(r.parseMatugenModes(R"({"colors":{"primary":{"dark":{"color":"#85d2e7"},"light":{"color":"#00687a"}},
        "surface":{"dark":{"color":"#101415"},"default":{"color":"#101415"}}}})")
                .isEmpty());
    const auto v3 = r.parseMatugenModes(R"({"colors":{"dark":{"primary":"#85d2e7"},"light":{"primary":"#00687a"}}})");
    QCOMPARE(v3.value(QStringLiteral("light")).toMap().value(QStringLiteral("primary")).value<QColor>(),
             QColor(QStringLiteral("#00687a")));
    const auto v4 = r.parseMatugenModes(
        R"({"colors":{"primary":{"dark":{"color":"#85d2e7"},"light":{"color":"#00687a"},"default":{"color":"#85d2e7"}}}})");
    QCOMPARE(v4.value(QStringLiteral("dark")).toMap().value(QStringLiteral("primary")).value<QColor>(),
             QColor(QStringLiteral("#85d2e7")));
    QCOMPARE(v4.value(QStringLiteral("light")).toMap().value(QStringLiteral("primary")).value<QColor>(),
             QColor(QStringLiteral("#00687a")));
}

// The owner of a runner can be half destroyed when the runner ends its run:
// the run ends with no signal.
void TestMatugenRunner::destroyingARunnerInFlightEmitsNothing()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.png"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("image");
    }
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    {
        QFile f(binary);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\nsleep 5\n");
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    int emitted = 0;
    QPointer<QProcess> process;
    {
        MatugenRunner r;
        r.setMatugenBinary(binary);
        r.setType(QStringLiteral("tonal-spot"));
        connect(&r, &MatugenRunner::failed, this, [&emitted] {
            ++emitted;
        });
        connect(&r, &MatugenRunner::schemeReady, this, [&emitted] {
            ++emitted;
        });
        connect(&r, &MatugenRunner::runningChanged, this, [&emitted] {
            ++emitted;
        });
        r.run(wallpaper);
        QTRY_VERIFY(r.isRunning());
        process = r.findChild<QProcess*>();
        QVERIFY(process);
        emitted = 0;
    }
    QCOMPARE(emitted, 0);
    // The process is gone with the runner: no event loop needs to run.
    QVERIFY(process.isNull());
}

void TestMatugenRunner::run_rejectsAnUnknownType()
{
    QTemporaryFile wallpaper;
    QVERIFY(wallpaper.open());
    MatugenRunner r;
    r.setMatugenBinary(QStringLiteral("/nonexistent/binary/matugen"));
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    QSignalSpy runSpy(&r, &MatugenRunner::runningChanged);
    // "auto" is a setting, not a type of matugen.
    for (const auto& type : {QStringLiteral("auto"), QStringLiteral("fidelity --dry-run")}) {
        r.setType(type);
        r.run(wallpaper.fileName());
    }
    QCOMPARE(failedSpy.count(), 2);
    QVERIFY(failedSpy.first().at(1).toString().contains(QStringLiteral("unknown scheme type")));
    QCOMPARE(runSpy.count(), 0);
}

// matugen 4.2 refuses an SVG ("The file extension svg was not recognized
// as an image format"). The runner gives it a small PNG copy, and the
// signals name the SVG.
void TestMatugenRunner::run_givesAnImageThatMatugenCannotReadAsAPng()
{
    if (!QImageReader::supportedImageFormats().contains("svg"))
        QSKIP("Qt has no SVG image plugin here");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.svg"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(
            "<svg xmlns='http://www.w3.org/2000/svg' width='2880' height='1800'>"
            "<rect width='2880' height='1800' fill='#9cafdc'/></svg>");
    }
    const QString imageFile = tmp.filePath(QStringLiteral("image"));
    const QString seen = tmp.filePath(QStringLiteral("seen.png"));
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    {
        // Like matugen, the script fails on a suffix that is not a raster
        // format. It keeps a copy of the image that it got.
        QFile f(binary);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nprintf '%s' \"$2\" > '%1'\n"
                               "case \"$2\" in *.png) cp \"$2\" '%2' ;; *) exit 1 ;; esac\n"
                               "echo '{\"colors\":{\"primary\":{\"dark\":{\"color\":\"#85d2e7\"},"
                               "\"light\":{\"color\":\"#00687a\"}}}}'\n")
                    .arg(imageFile, seen)
                    .toUtf8());
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    MatugenRunner r;
    r.setMatugenBinary(binary);
    QSignalSpy schemeSpy(&r, &MatugenRunner::schemeReady);
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    r.run(wallpaper);
    QVERIFY(schemeSpy.wait(5000));
    QCOMPARE(failedSpy.count(), 0);
    QCOMPARE(schemeSpy.first().at(1).toString(), wallpaper);

    const QImage copy(seen);
    QVERIFY(!copy.isNull());
    QCOMPARE(copy.size(), QSize(512, 320));
    QCOMPARE(copy.pixelColor(256, 160), QColor(QStringLiteral("#9cafdc")));
    // The copy goes with the run that read it.
    QFile image(imageFile);
    QVERIFY(image.open(QIODevice::ReadOnly));
    const QString copyPath = QString::fromUtf8(image.readAll());
    QVERIFY(copyPath.endsWith(QLatin1String(".png")));
    QVERIFY(!QFileInfo::exists(copyPath));
}

// An image that Qt cannot decode at a small size fails at once: no matugen
// starts, and `running` does not change.
void TestMatugenRunner::run_failsAtOnceOnAnImageThatQtCannotCopy()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.svg"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
    }
    const QString started = tmp.filePath(QStringLiteral("started"));
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    {
        QFile f(binary);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\ntouch '%1'\n").arg(started).toUtf8());
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    MatugenRunner r;
    r.setMatugenBinary(binary);
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    QSignalSpy runningSpy(&r, &MatugenRunner::runningChanged);
    r.run(wallpaper);
    QCOMPARE(failedSpy.count(), 1);
    QCOMPARE(failedSpy.first().first().toString(), wallpaper);
    QCOMPARE(runningSpy.count(), 0);
    QVERIFY(!r.isRunning());
    QTest::qWait(100);
    QVERIFY(!QFileInfo::exists(started));
}

// A cancelled run drops the copy of its image.
void TestMatugenRunner::cancel_dropsTheCopyOfTheImage()
{
    if (!QImageReader::supportedImageFormats().contains("svg"))
        QSKIP("Qt has no SVG image plugin here");
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.svg"));
    {
        QFile f(wallpaper);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(
            "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'>"
            "<rect width='64' height='64' fill='#9cafdc'/></svg>");
    }
    const QString imageFile = tmp.filePath(QStringLiteral("image"));
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    {
        QFile f(binary);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nprintf '%s' \"$2\" > '%1'\nexec sleep 5\n").arg(imageFile).toUtf8());
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    MatugenRunner r;
    r.setMatugenBinary(binary);
    r.run(wallpaper);
    QTRY_VERIFY(QFileInfo(imageFile).size() > 0);
    QFile image(imageFile);
    QVERIFY(image.open(QIODevice::ReadOnly));
    const QString copyPath = QString::fromUtf8(image.readAll());
    QVERIFY(QFileInfo::exists(copyPath));
    const QPointer<QProcess> process = r.findChild<QProcess*>();
    QVERIFY(process);
    r.cancel();
    QVERIFY(!r.isRunning());
    QVERIFY(!QFileInfo::exists(copyPath));
    // The canceled process is deleted when it has ended.
    QTRY_VERIFY(!process);
}

void TestMatugenRunner::run_deletesItsProcessWhenItEnds_data()
{
    QTest::addColumn<QByteArray>("script");
    QTest::newRow("no colors") << QByteArray("#!/bin/sh\n");
    QTest::newRow("an error") << QByteArray("#!/bin/sh\nexit 1\n");
    QTest::newRow("a crash") << QByteArray("#!/bin/sh\nkill -9 $$\n");
}

// The process of a run that ended must not stay until the 5 s limit, which is
// for a process that never tells its end.
void TestMatugenRunner::run_deletesItsProcessWhenItEnds()
{
    QFETCH(QByteArray, script);
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wallpaper = tmp.filePath(QStringLiteral("w.png"));
    const QString binary = tmp.filePath(QStringLiteral("matugen"));
    for (const auto& [name, content] : {std::pair(wallpaper, QByteArray("image")), std::pair(binary, script)}) {
        QFile f(name);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
    }
    QVERIFY(QFile::setPermissions(binary, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    MatugenRunner r;
    r.setMatugenBinary(binary);
    QSignalSpy failedSpy(&r, &MatugenRunner::failed);
    r.run(wallpaper);
    const QPointer<QProcess> process = r.findChild<QProcess*>();
    QVERIFY(process);
    QTRY_COMPARE(failedSpy.count(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(!process, 2000);
}

QTEST_MAIN(TestMatugenRunner)
#include "test_matugenrunner.moc"
