// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// RetintController against a fake runner (MatugenRunner's run / cancel /
// paletteReady / failed surface, with the calls recorded) and the REAL
// PaletteStore. The spectrum is a part of the palette: a preview moves
// brand_stop_0..3 to the stops of the palette, and a clear puts them back.

#include <PhosphorShellPicker/RetintController.h>

#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/PaletteStore.h>

#include <QColor>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>
#include <QVariantMap>

using PhosphorShellPicker::RetintController;
using PhosphorTheme::PaletteStore;
using PhosphorTheme::TokenNames;

// The runner's contract, by name: what the controller invokes and what it
// connects to. No subprocess.
class FakeRunner : public QObject
{
    Q_OBJECT

public:
    QStringList runs;
    int cancels = 0;

    Q_INVOKABLE void run(const QString& path)
    {
        runs.append(path);
    }
    Q_INVOKABLE void cancel()
    {
        ++cancels;
    }

    void finish(const QString& path, const QVariantMap& tokens)
    {
        Q_EMIT paletteReady(tokens, path);
    }

Q_SIGNALS:
    void paletteReady(const QVariantMap& tokens, const QString& wallpaperPath);
    void failed(const QString& wallpaperPath, const QString& reason);
};

namespace {

constexpr int kDebounce = 20;

QVariantMap brandStops(const PaletteStore& store)
{
    QVariantMap stops;
    for (const char* key :
         {TokenNames::BrandStop0, TokenNames::BrandStop1, TokenNames::BrandStop2, TokenNames::BrandStop3}) {
        stops.insert(QString::fromLatin1(key), store.token(QString::fromLatin1(key)));
    }
    return stops;
}

} // namespace

class TestRetintController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void previewDebouncesToTheLastCandidate()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);

        retint.preview(QStringLiteral("/a.png"));
        retint.preview(QStringLiteral("/b.png"));
        retint.preview(QStringLiteral("/c.png"));
        QVERIFY(runner.runs.isEmpty());
        QVERIFY(retint.isPreviewing());
        QTRY_COMPARE(runner.runs.size(), 1);
        QCOMPARE(runner.runs.first(), QStringLiteral("/c.png"));
        // The previous run is canceled before each new run.
        QCOMPARE(runner.cancels, 1);
        QVERIFY(retint.isBusy());
    }

    void newPreviewCancelsTheInFlightRun()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);

        retint.preview(QStringLiteral("/a.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        retint.preview(QStringLiteral("/b.png"));
        QTRY_COMPARE(runner.runs.size(), 2);
        QCOMPARE(runner.cancels, 2);

        // A late result for the abandoned candidate never lands.
        QSignalSpy applied(&retint, &RetintController::previewApplied);
        runner.finish(QStringLiteral("/a.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#123456"))}});
        QCOMPARE(applied.count(), 0);
        QVERIFY(store.token(QString::fromLatin1(TokenNames::Primary)) != QColor(QStringLiteral("#123456")));

        runner.finish(QStringLiteral("/b.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#654321"))}});
        QCOMPARE(applied.count(), 1);
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::Primary)), QColor(QStringLiteral("#654321")));
        QCOMPARE(retint.previewPath(), QStringLiteral("/b.png"));
        QVERIFY(!retint.isBusy());
    }

    void brandStopsFollowThePaletteThroughTheRealStore()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        const QVariantMap before = brandStops(store);
        QCOMPARE(before.size(), 4);

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        // What matugen gives: roles, and no brand stops.
        const QVariantMap roles{
            {QStringLiteral("background"), QColor(QStringLiteral("#0f1416"))},
            {QStringLiteral("surface"), QColor(QStringLiteral("#0f1416"))},
            {QStringLiteral("surface_container"), QColor(QStringLiteral("#1b2022"))},
            {QStringLiteral("surface_container_high"), QColor(QStringLiteral("#252b2d"))},
            {QStringLiteral("primary"), QColor(QStringLiteral("#85d2e7"))},
            {QStringLiteral("secondary"), QColor(QStringLiteral("#b2cbd3"))},
            {QStringLiteral("tertiary"), QColor(QStringLiteral("#bfc4eb"))},
            {QStringLiteral("source_color"), QColor(QStringLiteral("#28cff1"))},
        };
        runner.finish(QStringLiteral("/w.png"), roles);
        QCOMPARE(store.token(QStringLiteral("surface")), QColor(QStringLiteral("#0f1416")));
        // The stops are the palette's primary, secondary, tertiary and key
        // color. These pass the contrast check as they are.
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop0)), QColor(QStringLiteral("#85d2e7")));
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop1)), QColor(QStringLiteral("#b2cbd3")));
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop2)), QColor(QStringLiteral("#bfc4eb")));
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop3)), QColor(QStringLiteral("#28cff1")));
        QVERIFY(brandStops(store) != before);

        // A theme tile with stops of its own keeps them.
        QVariantMap tile = roles;
        tile.insert(QString::fromLatin1(TokenNames::BrandStop0), QColor(QStringLiteral("#e8c988")));
        retint.previewTokens(tile, QStringLiteral("Tile"));
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop0)), QColor(QStringLiteral("#e8c988")));
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::BrandStop1)), QColor(QStringLiteral("#b2cbd3")));

        // The pointer leaves: the brand stops come back with the rest.
        retint.clearPreview();
        QCOMPARE(brandStops(store), before);
    }

    void clearPreviewRestoresTheSnapshot()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        const QVariantMap original = store.palette();

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        runner.finish(QStringLiteral("/w.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#abcdef"))},
                       {QString::fromLatin1(TokenNames::OnSurface), QColor(QStringLiteral("#fedcba"))},
                       // A Material 3 role outside the first two is applied too:
                       // the palette publishes all 50.
                       {QString::fromLatin1(TokenNames::SurfaceTint), QColor(QStringLiteral("#222222"))},
                       // A key the palette does not publish is never added.
                       {QStringLiteral("not_a_token"), QColor(QStringLiteral("#111111"))}});
        QVERIFY(store.palette() != original);
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::SurfaceTint)), QColor(QStringLiteral("#222222")));
        QVERIFY(!store.palette().contains(QStringLiteral("not_a_token")));

        QSignalSpy changed(&store, &PaletteStore::paletteChanged);
        retint.clearPreview();
        QCOMPARE(store.palette(), original);
        QCOMPARE(changed.count(), 1);
        QVERIFY(!retint.isPreviewing());
        QVERIFY(retint.previewPath().isEmpty());

        // Clearing again is a no-op.
        retint.clearPreview();
        QCOMPARE(changed.count(), 1);
    }

    void clearPreviewWhilePendingCancelsTheRunner()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        const QVariantMap original = store.palette();

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        retint.clearPreview();
        QCOMPARE(runner.cancels, 2);
        QVERIFY(!retint.isBusy());
        // The run it canceled cannot land afterwards.
        runner.finish(QStringLiteral("/w.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#abcdef"))}});
        QCOMPARE(store.palette(), original);
    }

    void commitKeepsTheLivePaletteAndPersists()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("palettes/current.json"));

        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        retint.setPersistPath(path);

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        runner.finish(QStringLiteral("/w.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#abcdef"))}});
        retint.commit();
        QVERIFY(!retint.isPreviewing());
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::Primary)), QColor(QStringLiteral("#abcdef")));
        // A clear after a commit has nothing to restore.
        retint.clearPreview();
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::Primary)), QColor(QStringLiteral("#abcdef")));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        const QJsonObject tokens = root.value(QLatin1String("tokens")).toObject();
        QCOMPARE(tokens.value(QLatin1String(TokenNames::Primary)).toString(), QStringLiteral("#abcdef"));
        // The roles of matugen have the light grounds of the current format.
        QCOMPARE(root.value(QLatin1String("format")).toInt(), 2);
        // The written file round-trips through the store's own loader.
        PaletteStore reader;
        QVERIFY(reader.loadFromFile(path));
        QCOMPARE(reader.token(QString::fromLatin1(TokenNames::Primary)), QColor(QStringLiteral("#abcdef")));
    }

    void commitWhileInFlightLetsTheRunLand()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        retint.commit();
        QVERIFY(!retint.isPreviewing());
        runner.finish(QStringLiteral("/w.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#abcdef"))}});
        QCOMPARE(store.token(QString::fromLatin1(TokenNames::Primary)), QColor(QStringLiteral("#abcdef")));
        QCOMPARE(retint.previewPath(), QStringLiteral("/w.png"));
    }

    void runnerFailureIsReportedAndDoesNotTouchTheStore()
    {
        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        const QVariantMap original = store.palette();

        QSignalSpy failed(&retint, &RetintController::previewFailed);
        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        Q_EMIT runner.failed(QStringLiteral("/w.png"), QStringLiteral("matugen not found"));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(retint.lastError(), QStringLiteral("matugen not found"));
        QVERIFY(!retint.isBusy());
        QCOMPARE(store.palette(), original);
    }

    void previewWithoutARunnerFails()
    {
        PaletteStore store;
        RetintController retint;
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        QSignalSpy failed(&retint, &RetintController::previewFailed);
        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(failed.count(), 1);
        // The refusal must not leave the strip reading "retinting".
        QVERIFY(!retint.isBusy());
    }

    // A runner that goes away with a run in flight. `busy` drives a
    // user-visible label and both preview() guards, so latching it true
    // strands the strip: it reads "retinting" for the life of the controller
    // and every later hover is refused.
    void aRunnerLostMidRunDoesNotLatchBusy()
    {
        PaletteStore store;
        RetintController retint;
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);

        {
            FakeRunner runner;
            retint.setRunner(&runner);
            retint.preview(QStringLiteral("/a.png"));
            QTRY_COMPARE(runner.runs.size(), 1);
            QVERIFY(retint.isBusy());
        }
        // The runner is gone; m_runner is a QPointer and is now null.
        retint.clearPreview();
        QVERIFY(!retint.isBusy());

        // And the controller is still usable: a new runner takes a run.
        FakeRunner replacement;
        retint.setRunner(&replacement);
        QVERIFY(!retint.isBusy());
        retint.preview(QStringLiteral("/b.png"));
        QTRY_COMPARE(replacement.runs.size(), 1);
    }

    // Swapping the store must drop the snapshot taken from the previous one,
    // or clearPreview() writes the old store's tokens into the new store.
    void swappingTheStoreDropsTheOldSnapshot()
    {
        PaletteStore first;
        PaletteStore second;
        FakeRunner runner;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&first);
        retint.setDebounceMs(kDebounce);

        retint.previewTokens({{QStringLiteral("primary"), QColor(Qt::red)}}, QStringLiteral("Ember"));
        QVERIFY(retint.isPreviewing());

        retint.setStore(&second);
        QVERIFY(!retint.isPreviewing());
    }

    void commitTriggersTemplateFanoutWithRealPaletteGenerator()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString wallpaper = dir.filePath(QStringLiteral("teal.png"));
        QImage img(64, 64, QImage::Format_RGBA8888);
        img.fill(QColor(0x0D, 0x94, 0x88));
        QVERIFY(img.save(wallpaper));

        const QString tplPath = dir.filePath(QStringLiteral("app.css.template"));
        {
            QFile f(tplPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("accent={{primary}};bg={{background}};\n");
        }
        const QString renderedOut = dir.filePath(QStringLiteral("rendered/app.css"));
        const QString manifestPath = dir.filePath(QStringLiteral("templates.json"));
        {
            QFile f(manifestPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            const QJsonObject manifest{
                {QStringLiteral("templates"),
                 QJsonArray{QJsonObject{{QStringLiteral("input"), QStringLiteral("app.css.template")},
                                        {QStringLiteral("output"), renderedOut},
                                        {QStringLiteral("enabled"), true}}}}};
            f.write(QJsonDocument(manifest).toJson());
        }

        PhosphorTheme::PaletteGenerator generator;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&generator);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        retint.setPersistPath(dir.filePath(QStringLiteral("palettes/current.json")));
        retint.setTemplateManifestPath(manifestPath);

        QSignalSpy applied(&retint, &RetintController::previewApplied);
        retint.preview(wallpaper);
        QTRY_COMPARE(applied.count(), 1);
        QVERIFY(!QFile::exists(renderedOut));

        retint.commit();
        QTRY_VERIFY(QFile::exists(renderedOut));
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));

        QFile renderedFile(renderedOut);
        QVERIFY(renderedFile.open(QIODevice::ReadOnly));
        const QString renderedText = QString::fromUtf8(renderedFile.readAll());
        QVERIFY(renderedText.contains(
            store.token(QString::fromLatin1(TokenNames::Primary)).name(QColor::HexRgb).toUpper()));
        QVERIFY(renderedText.contains(
            store.token(QString::fromLatin1(TokenNames::Background)).name(QColor::HexRgb).toUpper()));
    }

    void commitWhileInFlightTriggersTemplateFanoutWhenRunLands()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString tplPath = dir.filePath(QStringLiteral("shell.conf.template"));
        {
            QFile f(tplPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("primary={{primary}}\n");
        }
        const QString persistPath = dir.filePath(QStringLiteral("palettes/current.json"));
        const QString renderedOut = dir.filePath(QStringLiteral("out/shell.conf"));
        const QString manifestPath = dir.filePath(QStringLiteral("templates.json"));
        {
            QFile f(manifestPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            const QJsonObject manifest{
                {QStringLiteral("templates"),
                 QJsonArray{QJsonObject{{QStringLiteral("input"), tplPath}, {QStringLiteral("output"), renderedOut}}}}};
            f.write(QJsonDocument(manifest).toJson());
        }

        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        retint.setPersistPath(persistPath);
        retint.setTemplateManifestPath(manifestPath);

        retint.preview(QStringLiteral("/w.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        retint.commit();
        // Mid-flight commit must defer both persistPath and template fan-out
        // until the in-flight run lands, avoiding a stale rewrite.
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));
        QVERIFY(!QFile::exists(persistPath));
        QVERIFY(!QFile::exists(renderedOut));

        runner.finish(QStringLiteral("/w.png"),
                      {{QString::fromLatin1(TokenNames::Primary), QColor(QStringLiteral("#abcdef"))}});

        QVERIFY(QFile::exists(persistPath));
        QTRY_VERIFY(QFile::exists(renderedOut));
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));

        QFile renderedFile(renderedOut);
        QVERIFY(renderedFile.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(renderedFile.readAll()), QStringLiteral("primary=#ABCDEF\n"));
    }

    void commitWhileInFlightPersistsLivePaletteOnRunnerFailure()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString tplPath = dir.filePath(QStringLiteral("fallback.conf.template"));
        {
            QFile f(tplPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("primary={{primary}}\n");
        }
        const QString persistPath = dir.filePath(QStringLiteral("palettes/current.json"));
        const QString renderedOut = dir.filePath(QStringLiteral("out/fallback.conf"));
        const QString manifestPath = dir.filePath(QStringLiteral("templates.json"));
        {
            QFile f(manifestPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            const QJsonObject manifest{
                {QStringLiteral("templates"),
                 QJsonArray{QJsonObject{{QStringLiteral("input"), tplPath}, {QStringLiteral("output"), renderedOut}}}}};
            f.write(QJsonDocument(manifest).toJson());
        }

        FakeRunner runner;
        PaletteStore store;
        RetintController retint;
        retint.setRunner(&runner);
        retint.setStore(&store);
        retint.setDebounceMs(kDebounce);
        retint.setPersistPath(persistPath);
        retint.setTemplateManifestPath(manifestPath);

        const QString expectedPrimary =
            store.token(QString::fromLatin1(TokenNames::Primary)).name(QColor::HexRgb).toUpper();
        retint.preview(QStringLiteral("/broken.png"));
        QTRY_COMPARE(runner.runs.size(), 1);
        retint.commit();
        QVERIFY(!QFile::exists(persistPath));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no palette for")));
        Q_EMIT runner.failed(QStringLiteral("/broken.png"), QStringLiteral("decode error"));

        QVERIFY(QFile::exists(persistPath));
        QTRY_VERIFY(QFile::exists(renderedOut));
        QVERIFY(QThreadPool::globalInstance()->waitForDone(5000));

        QFile renderedFile(renderedOut);
        QVERIFY(renderedFile.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(renderedFile.readAll()), QStringLiteral("primary=%1\n").arg(expectedPrimary));
    }
};

QTEST_GUILESS_MAIN(TestRetintController)
#include "test_retintcontroller.moc"
