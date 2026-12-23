// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// WallpaperService as the shell's own wallpaper store: the per-screen map
// and its all-screens entry, the transient preview layered over it, and
// persistence across instances. The store is a file in a temporary
// directory, so nothing touches the developer's config.

#include <PhosphorShell/WallpaperService.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <memory>

using PhosphorShell::WallpaperService;

class TestWallpaperService : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void appearanceDraftRestoresExistingWallpaper()
    {
        auto service = make(m_alpha);
        const auto saved = storedWallpapers();
        const auto seed = service->appearanceSeed();
        QCOMPARE(seed.value(QString()).toMap().value(QStringLiteral("path")).toString(), m_alpha);
        const QVariantMap look{
            {QStringLiteral("DP-1"),
             QVariantMap{{QStringLiteral("path"), m_beta}, {QStringLiteral("fit"), QStringLiteral("fit")}}}};
        service->setAppearance(look);
        QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_beta);
        QCOMPARE(service->effectiveFit(QStringLiteral("DP-1")), QStringLiteral("fit"));
        QCOMPARE(service->effectivePath(QStringLiteral("DP-2")), m_alpha);
        QCOMPARE(storedWallpapers(), saved);
        service->setAppearance(seed);
        QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_alpha);
        QCOMPARE(service->effectiveFit(QStringLiteral("DP-1")), QStringLiteral("fill"));
    }
    // The old file gives its wallpapers to the appearance one time only.
    void aDroppedSeedDoesNotComeBack()
    {
        auto service = make(m_alpha);
        service->setAppearance(service->appearanceSeed());
        service->dropAppearanceSeed();
        QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_alpha);
        QVERIFY(storedWallpapers().isEmpty());
        service->setAppearance({});
        QVERIFY(service->effectivePath(QStringLiteral("DP-1")).isEmpty());
        QVERIFY(service->path().isEmpty());
        QVERIFY(make()->appearanceSeed().isEmpty());
    }
    // A write that failed is made again, so the next start has no seed.
    void aSeedThatStaysInTheFileGoesLater()
    {
        auto service = make(m_alpha);
        const QString store = service->storePath(), kept = store + QStringLiteral(".kept");
        const auto seed = service->appearanceSeed();
        service->setAppearance(seed);
        QVERIFY(QFile::rename(store, kept));
        QVERIFY(QDir().mkpath(store));
        service->dropAppearanceSeed();
        QVERIFY(QDir().rmdir(store));
        QVERIFY(QFile::rename(kept, store));
        QVERIFY(!storedWallpapers().isEmpty());
        service->setAppearance({});
        QVERIFY(storedWallpapers().isEmpty());
    }
    // `path` follows the screen that the appearance names.
    void thePathIsTheOneOfTheSource()
    {
        auto service = make();
        const auto wall = [](const QString& path) {
            return QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("fit"), QStringLiteral("fill")}};
        };
        const QVariantMap look{{QStringLiteral("DP-1"), wall(m_alpha)}, {QStringLiteral("DP-2"), wall(m_beta)}};
        service->setAppearance(look);
        QCOMPARE(service->path(), m_alpha);
        service->setAppearance(look, QStringLiteral("DP-2"));
        QCOMPARE(service->path(), m_beta);
        service->setAppearance(look, QStringLiteral("DP-3"));
        QVERIFY(service->path().isEmpty());
    }
    void init();
    void startsEmptyAndReloadsPersistedStore();
    void setPathPerScreenAndForAll();
    void previewLayersOverTheStoreUntilCleared();
    void rejectsWhatItCannotDraw();
    void pathIsDeterministicWithOnlyPerScreenEntries();
    void loadsTheImage();
    void clearingAppearanceOnEmptyStoreClearsLoadedImage();
    void withoutAStorePathNothingIsSaved();

private:
    std::unique_ptr<WallpaperService> make(const QString& initialPath = QString());
    QJsonObject storedWallpapers() const;

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_store;
    QString m_alpha;
    QString m_beta;
    QString m_notes;
};

void TestWallpaperService::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_store = QDir(m_dir->path()).filePath(QStringLiteral("config/shell/wallpaper.json"));

    QImage image(4, 4, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    m_alpha = QDir(m_dir->path()).filePath(QStringLiteral("alpha.png"));
    m_beta = QDir(m_dir->path()).filePath(QStringLiteral("beta.png"));
    QVERIFY(image.save(m_alpha));
    image.fill(Qt::blue);
    QVERIFY(image.save(m_beta));
    m_notes = QDir(m_dir->path()).filePath(QStringLiteral("notes.txt"));
    QFile notes(m_notes);
    QVERIFY(notes.open(QIODevice::WriteOnly));
    notes.write("not an image");
    notes.close();
}

std::unique_ptr<WallpaperService> TestWallpaperService::make(const QString& initialPath)
{
    auto service = std::make_unique<WallpaperService>(m_store);
    if (!initialPath.isEmpty()) {
        service->setPath(initialPath);
    }
    return service;
}

QJsonObject TestWallpaperService::storedWallpapers() const
{
    QFile file(m_store);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("wallpapers")).toObject();
}

void TestWallpaperService::startsEmptyAndReloadsPersistedStore()
{
    QVERIFY(!QFile::exists(m_store));
    {
        auto service = make();
        QVERIFY(service->path().isEmpty());
        QVERIFY(service->configuredPath(QStringLiteral("DP-1")).isEmpty());
        QVERIFY(!QFile::exists(m_store));

        QVERIFY(service->setPath(m_alpha));
        QCOMPARE(service->path(), m_alpha);
        QCOMPARE(service->configuredPath(QStringLiteral("DP-1")), m_alpha);
    }
    // The entry is persisted under the all-screens key in the store, its
    // directory created on the way.
    QCOMPARE(storedWallpapers().value(QString()).toString(), m_alpha);

    // A second instance reads the populated store back.
    {
        auto service = make();
        QCOMPARE(service->path(), m_alpha);
        QCOMPARE(service->configuredPath(QStringLiteral("DP-1")), m_alpha);
    }
}

void TestWallpaperService::setPathPerScreenAndForAll()
{
    auto service = make(m_alpha);
    QSignalSpy effective(service.get(), &WallpaperService::effectivePathChanged);
    QSignalSpy path(service.get(), &WallpaperService::pathChanged);

    // One screen: its entry, the others keep the all-screens wallpaper,
    // and the shell-wide `path` (which the lock screen reads) does not
    // move.
    QVERIFY(service->setPath(m_beta, QStringLiteral("DP-1")));
    QCOMPARE(service->configuredPath(QStringLiteral("DP-1")), m_beta);
    QCOMPARE(service->configuredPath(QStringLiteral("DP-2")), m_alpha);
    QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_beta);
    QCOMPARE(service->path(), m_alpha);
    QCOMPARE(effective.count(), 1);
    QCOMPARE(effective.last().first().toString(), QStringLiteral("DP-1"));
    QCOMPARE(path.count(), 0);

    // Same value again: nothing changes, nothing fires.
    QVERIFY(service->setPath(m_beta, QStringLiteral("DP-1")));
    QCOMPARE(effective.count(), 1);

    // Persisted, and readable by a second instance.
    QCOMPARE(storedWallpapers().value(QStringLiteral("DP-1")).toString(), m_beta);
    {
        auto again = make(QString());
        QCOMPARE(again->configuredPath(QStringLiteral("DP-1")), m_beta);
        QCOMPARE(again->configuredPath(QStringLiteral("DP-2")), m_alpha);
    }

    // Every screen: the per-screen entry goes too, or DP-1 would keep
    // showing beta after the user asked every screen for alpha.
    QVERIFY(service->setPath(m_alpha, QString()));
    QCOMPARE(service->configuredPath(QStringLiteral("DP-1")), m_alpha);
    QCOMPARE(effective.count(), 2);
    QCOMPARE(effective.last().first().toString(), QString());
    QCOMPARE(storedWallpapers().size(), 1);

    QVERIFY(service->setPath(m_beta, QString()));
    QCOMPARE(service->path(), m_beta);
    QCOMPARE(path.count(), 1);
}

void TestWallpaperService::previewLayersOverTheStoreUntilCleared()
{
    auto service = make(m_alpha);
    QSignalSpy effective(service.get(), &WallpaperService::effectivePathChanged);
    const QJsonObject before = storedWallpapers();

    QVERIFY(service->setPreview(m_beta, QStringLiteral("DP-1")));
    QCOMPARE(service->previewPath(QStringLiteral("DP-1")), m_beta);
    QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_beta);
    QCOMPARE(service->effectivePath(QStringLiteral("DP-2")), m_alpha);
    QCOMPARE(service->configuredPath(QStringLiteral("DP-1")), m_alpha);
    QCOMPARE(effective.count(), 1);
    // Transient: the store on disk is untouched.
    QCOMPARE(storedWallpapers(), before);

    // Repeating the preview is silent.
    QVERIFY(service->setPreview(m_beta, QStringLiteral("DP-1")));
    QCOMPARE(effective.count(), 1);

    service->clearPreview(QStringLiteral("DP-1"));
    QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_alpha);
    QCOMPARE(effective.count(), 2);
    // Clearing what is not there is silent.
    service->clearPreview(QStringLiteral("DP-1"));
    QCOMPARE(effective.count(), 2);

    // An all-screens preview covers every output, over a per-screen one.
    QVERIFY(service->setPreview(m_beta, QStringLiteral("DP-2")));
    QVERIFY(service->setPreview(m_beta, QString()));
    QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_beta);
    QCOMPARE(service->effectivePath(QStringLiteral("DP-2")), m_beta);
    QCOMPARE(effective.last().first().toString(), QString());
    service->clearPreview(QString());
    QCOMPARE(service->effectivePath(QStringLiteral("DP-2")), m_alpha);
    QVERIFY(service->previewPath(QStringLiteral("DP-2")).isEmpty());
}

void TestWallpaperService::rejectsWhatItCannotDraw()
{
    auto service = make(m_alpha);
    QSignalSpy effective(service.get(), &WallpaperService::effectivePathChanged);

    QVERIFY(!service->setPath(m_notes, QStringLiteral("DP-1")));
    QVERIFY(!service->setPath(QDir(m_dir->path()).filePath(QStringLiteral("missing.png")), QString()));
    QVERIFY(!service->setPreview(m_notes, QStringLiteral("DP-1")));
    QCOMPARE(service->effectivePath(QStringLiteral("DP-1")), m_alpha);
    QCOMPARE(effective.count(), 0);
    QCOMPARE(storedWallpapers().value(QString()).toString(), m_alpha);
}

void TestWallpaperService::pathIsDeterministicWithOnlyPerScreenEntries()
{
    // With only per-screen entries and no all-screens entry, `path` is the
    // first per-screen entry by name, not whichever the hash yields.
    auto service = make(QString());
    QVERIFY(service->path().isEmpty());
    QVERIFY(service->setPath(m_beta, QStringLiteral("DP-2")));
    QCOMPARE(service->path(), m_beta);
    QVERIFY(service->setPath(m_alpha, QStringLiteral("DP-1")));
    QCOMPARE(service->path(), m_alpha);
    QVERIFY(service->configuredPath(QStringLiteral("DP-3")).isEmpty());
}

void TestWallpaperService::loadsTheImage()
{
    auto service = make(m_alpha);
    QTRY_VERIFY(service->isAvailable());
    QCOMPARE(service->image().size(), QSize(4, 4));
    QCOMPARE(service->image().format(), QImage::Format_RGBA8888);

    QSignalSpy image(service.get(), &WallpaperService::imageChanged);
    QVERIFY(service->setPath(m_beta, QString()));
    QTRY_COMPARE(image.count(), 1);
    QCOMPARE(service->image().pixelColor(0, 0), QColor(Qt::blue));
}

void TestWallpaperService::clearingAppearanceOnEmptyStoreClearsLoadedImage()
{
    auto service = make();
    QVERIFY(service->path().isEmpty());
    QVERIFY(!service->isAvailable());

    service->setAppearance(
        {{QString(), QVariantMap{{QStringLiteral("path"), m_alpha}, {QStringLiteral("fit"), QStringLiteral("fill")}}}});
    QCOMPARE(service->path(), m_alpha);
    QTRY_VERIFY(service->isAvailable());
    QVERIFY(!service->image().isNull());

    QSignalSpy pathSpy(service.get(), &WallpaperService::pathChanged);
    QSignalSpy imageSpy(service.get(), &WallpaperService::imageChanged);
    service->setAppearance({});
    QVERIFY(service->path().isEmpty());
    QVERIFY(!service->isAvailable());
    QVERIFY(service->image().isNull());
    QCOMPARE(pathSpy.count(), 1);
    QCOMPARE(imageSpy.count(), 1);
}

void TestWallpaperService::withoutAStorePathNothingIsSaved()
{
    WallpaperService service(QString{});
    QVERIFY(service.storePath().isEmpty());
    QVERIFY(service.setPath(m_alpha));
    QCOMPARE(service.path(), m_alpha);
    QVERIFY(service.setPath(m_beta, QStringLiteral("DP-1")));
    QCOMPARE(service.effectivePath(QStringLiteral("DP-1")), m_beta);
    QVERIFY(QDir(m_dir->path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
}

QTEST_MAIN(TestWallpaperService)
#include "test_wallpaperservice.moc"
