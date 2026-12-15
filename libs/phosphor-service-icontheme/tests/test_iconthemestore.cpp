// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceIconTheme/IconThemeResolver.h>
#include <PhosphorServiceIconTheme/IconThemeStore.h>
#include <PhosphorServiceIconTheme/QmlRegistration.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <array>
#include <atomic>
#include <climits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace PhosphorServiceIconTheme;

struct SavedEnvVar
{
    QByteArray name;
    bool existed = false;
    QByteArray value;

    explicit SavedEnvVar(const char* envName)
        : name(envName)
        , existed(qEnvironmentVariableIsSet(envName))
        , value(qgetenv(envName))
    {
    }

    void restore() const
    {
        if (existed) {
            qputenv(name.constData(), value);
        } else {
            qunsetenv(name.constData());
        }
    }
};

class TestIconThemeStore : public QObject
{
    Q_OBJECT

private:
    static void writePng(const QString& path, const QColor& color)
    {
        QFileInfo fi(path);
        QVERIFY(QDir().mkpath(fi.absolutePath()));
        QImage img(4, 4, QImage::Format_ARGB32);
        img.fill(color);
        QVERIFY(img.save(path));
    }

    static void writeTextFile(const QString& path, const QByteArray& content)
    {
        QFileInfo fi(path);
        QVERIFY(QDir().mkpath(fi.absolutePath()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(content), content.size());
        f.close();
    }

private Q_SLOTS:
    void directoryHotMatchesAndDistance()
    {
        IconDirectoryHot fixed;
        fixed.size = 24;
        fixed.scale = 1;
        fixed.type = IconDirectoryType::Fixed;
        QVERIFY(fixed.matchesSize(24, 1));
        QVERIFY(!fixed.matchesSize(22, 1));
        QVERIFY(!fixed.matchesSize(24, 2));
        QCOMPARE(fixed.sizeDistance(24, 1), 0);
        QCOMPARE(fixed.sizeDistance(32, 1), 8);
        QCOMPARE(fixed.sizeDistance(24, 2), 24);

        IconDirectoryHot scalable;
        scalable.size = 48;
        scalable.scale = 1;
        scalable.minSize = 16;
        scalable.maxSize = 256;
        scalable.type = IconDirectoryType::Scalable;
        QVERIFY(scalable.matchesSize(16, 1));
        QVERIFY(scalable.matchesSize(64, 1));
        QVERIFY(scalable.matchesSize(256, 1));
        QVERIFY(!scalable.matchesSize(12, 1));
        QVERIFY(!scalable.matchesSize(512, 1));
        QCOMPARE(scalable.sizeDistance(64, 1), 0);
        QCOMPARE(scalable.sizeDistance(10, 1), 6);
        QCOMPARE(scalable.sizeDistance(300, 1), 44);

        IconDirectoryHot threshold;
        threshold.size = 32;
        threshold.scale = 2;
        threshold.threshold = 4;
        threshold.type = IconDirectoryType::Threshold;
        QVERIFY(threshold.matchesSize(28, 2));
        QVERIFY(threshold.matchesSize(36, 2));
        QVERIFY(!threshold.matchesSize(27, 2));
        QVERIFY(!threshold.matchesSize(32, 1));
        QCOMPARE(threshold.sizeDistance(32, 2), 0);
        QCOMPARE(threshold.sizeDistance(20, 2), (28 * 2) - (20 * 2));
        QCOMPARE(threshold.sizeDistance(40, 2), (40 * 2) - (36 * 2));

        // Extreme and negative values clamp cleanly without signed integer overflow.
        IconDirectoryHot huge;
        huge.size = INT_MAX;
        huge.scale = 2;
        huge.threshold = INT_MAX;
        huge.type = IconDirectoryType::Threshold;
        QVERIFY(huge.matchesSize(INT_MAX, 2));
        QCOMPARE(huge.sizeDistance(1, 1), 0);

        IconDirectoryHot hostile;
        hostile.size = INT_MIN;
        hostile.scale = INT_MIN;
        hostile.threshold = INT_MIN;
        hostile.type = IconDirectoryType::Threshold;
        QVERIFY(!hostile.matchesSize(24, 1));
        QCOMPARE(hostile.sizeDistance(24, 1), INT_MAX);

        IconDirectoryHot negScale;
        negScale.size = 24;
        negScale.scale = -1;
        negScale.type = IconDirectoryType::Fixed;
        QVERIFY(!negScale.matchesSize(24, -1));
        QCOMPARE(negScale.sizeDistance(24, 1), INT_MAX);
    }

    void generationalHandlesInvalidateOnClearAndSetSearchPaths()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString icons = dir.path() + QStringLiteral("/icons");
        writeTextFile(icons + QStringLiteral("/alpha/index.theme"),
                      "[Icon Theme]\nName=Alpha\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\nType=Fixed\n");

        IconThemeStore store;
        store.setSearchPaths({QString(), icons, icons});
        QCOMPARE(store.searchPaths(), QStringList{icons});
        QCOMPARE(store.themeCount(), uint32_t(0));

        const IconThemeHandle alpha = store.ensureThemeLoaded(QStringLiteral("alpha"));
        QVERIFY(alpha.isValid());
        QVERIFY(store.isAlive(alpha));
        QCOMPARE(store.findTheme(QStringLiteral("alpha")), alpha);
        QCOMPARE(store.directoriesHot(alpha).size(), std::size_t(1));
        QCOMPARE(store.directoriesCold(alpha).size(), std::size_t(1));
        QCOMPARE(store.directoriesCold(alpha)[0].relativePathUtf8, std::string("24x24/apps"));

        // alpha implicitly inherits hicolor, and every transitively loaded handle has a valid chain.
        const auto chain = store.inheritanceChain(alpha);
        QCOMPARE(chain.size(), std::size_t(2));
        QCOMPARE(chain[0], alpha);
        QVERIFY(store.isAlive(chain[1]));
        const auto hicolorChain = store.inheritanceChain(chain[1]);
        QCOMPARE(hicolorChain.size(), std::size_t(1));
        QCOMPARE(hicolorChain[0], chain[1]);

        store.clearThemes();
        QCOMPARE(store.themeCount(), uint32_t(0));
        QVERIFY(!store.isAlive(alpha));
        QVERIFY(!store.findTheme(QStringLiteral("alpha")).isValid());
        QVERIFY(store.directoriesHot(alpha).empty());
        QVERIFY(store.directoriesCold(alpha).empty());
        QVERIFY(store.inheritanceChain(alpha).empty());

        const IconThemeHandle reloaded = store.ensureThemeLoaded(QStringLiteral("alpha"));
        QVERIFY(reloaded.isValid());
        QCOMPARE(reloaded.index, alpha.index);
        QVERIFY(reloaded.generation != alpha.generation);
        QVERIFY(!store.isAlive(alpha));
        QVERIFY(store.isAlive(reloaded));

        // Replacing search paths must also invalidate all live handles.
        store.setSearchPaths({icons});
        QCOMPARE(store.themeCount(), uint32_t(0));
        QVERIFY(!store.isAlive(reloaded));
        QVERIFY(!store.findTheme(QStringLiteral("alpha")).isValid());
    }

    void multiParentInheritanceVisitsSiblingsBeforeHicolor()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString icons = dir.path() + QStringLiteral("/icons");
        writeTextFile(
            icons + QStringLiteral("/themeA/index.theme"),
            "[Icon Theme]\nName=A\nInherits=themeB,themeC\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\n");
        writeTextFile(icons + QStringLiteral("/themeB/index.theme"),
                      "[Icon Theme]\nName=B\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\n");
        writeTextFile(icons + QStringLiteral("/themeC/index.theme"),
                      "[Icon Theme]\nName=C\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\n");
        writeTextFile(icons + QStringLiteral("/hicolor/index.theme"),
                      "[Icon Theme]\nName=Hicolor\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\n");

        writePng(icons + QStringLiteral("/themeC/24x24/apps/sibling-wins.png"), Qt::green);
        writePng(icons + QStringLiteral("/hicolor/24x24/apps/sibling-wins.png"), Qt::red);

        IconThemeStore store;
        store.setSearchPaths({icons});

        const IconThemeHandle hA = store.ensureThemeLoaded(QStringLiteral("themeA"));
        const IconThemeHandle hB = store.findTheme(QStringLiteral("themeB"));
        const IconThemeHandle hC = store.findTheme(QStringLiteral("themeC"));
        const IconThemeHandle hHi = store.findTheme(QStringLiteral("hicolor"));
        QVERIFY(hA.isValid() && hB.isValid() && hC.isValid() && hHi.isValid());

        const auto chainA = store.inheritanceChain(hA);
        QCOMPARE(chainA.size(), std::size_t(4));
        QCOMPARE(chainA[0], hA);
        QCOMPARE(chainA[1], hB);
        QCOMPARE(chainA[2], hC);
        QCOMPARE(chainA[3], hHi);

        // Transitively loaded parent handles also expose non-empty chains starting with themselves.
        const auto chainB = store.inheritanceChain(hB);
        QCOMPARE(chainB.size(), std::size_t(2));
        QCOMPARE(chainB[0], hB);
        QCOMPARE(chainB[1], hHi);

        // themeC must win over hicolor when resolving from themeA.
        const QString found = store.resolveIconPath(QStringLiteral("sibling-wins"), 24, 1, QStringLiteral("themeA"));
        QVERIFY(found.endsWith(QStringLiteral("/themeC/24x24/apps/sibling-wins.png")));
    }

    void cyclicInheritanceTerminatesSafely()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString icons = dir.path() + QStringLiteral("/icons");
        writeTextFile(icons + QStringLiteral("/cycleA/index.theme"),
                      "[Icon Theme]\nName=CycleA\nInherits=cycleB\nDirectories=16x16/apps\n\n[16x16/apps]\nSize=16\n");
        writeTextFile(icons + QStringLiteral("/cycleB/index.theme"),
                      "[Icon Theme]\nName=CycleB\nInherits=cycleA\nDirectories=24x24/apps\n\n[24x24/apps]\nSize=24\n");
        writePng(icons + QStringLiteral("/cycleB/24x24/apps/loop-icon.png"), Qt::red);

        IconThemeStore store;
        store.setSearchPaths({icons});

        const IconThemeHandle hA = store.ensureThemeLoaded(QStringLiteral("cycleA"));
        QVERIFY(hA.isValid());
        const auto chain = store.inheritanceChain(hA);
        // cycleA -> cycleB -> hicolor (no duplicates, no infinite loop).
        QCOMPARE(chain.size(), std::size_t(3));

        const QString found = store.resolveIconPath(QStringLiteral("loop-icon"), 24, 1, QStringLiteral("cycleA"));
        QVERIFY(found.endsWith(QStringLiteral("/cycleB/24x24/apps/loop-icon.png")));
    }

    void splitThemeAcrossMultipleRootsAndPriorityRules()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root1 = dir.path() + QStringLiteral("/root1");
        const QString root2 = dir.path() + QStringLiteral("/root2");
        const QString overrideDir = dir.path() + QStringLiteral("/override");

        writeTextFile(root1 + QStringLiteral("/split/index.theme"),
                      "[Icon Theme]\nName=Split\nInherits=parent\nDirectories=16x16/apps,../escape,badsize\n\n"
                      "[16x16/apps]\nSize=16\nScale=bad\nThreshold=-5\nType=Fixed\n\n"
                      "[../escape]\nSize=16\nType=Fixed\n\n"
                      "[badsize]\nSize=-24\nScale=-1\nType=Fixed\n");
        writeTextFile(root2 + QStringLiteral("/split/index.theme"),
                      "[Icon Theme]\nName=Split\nInherits=ignored\nScaledDirectories=32x32@2/apps\n\n"
                      "[32x32@2/apps]\nSize=32\nScale=2\nType=Fixed\n");
        writeTextFile(root1 + QStringLiteral("/parent/index.theme"),
                      "[Icon Theme]\nName=Parent\nDirectories=48x48/apps\n\n[48x48/apps]\nSize=48\nType=Fixed\n");

        writePng(root1 + QStringLiteral("/split/16x16/apps/app-ext.png"), Qt::red);
        writeTextFile(root1 + QStringLiteral("/split/16x16/apps/app-ext.svg"), "<svg/>");
        writePng(root2 + QStringLiteral("/split/32x32@2/apps/hidpi-icon.png"), Qt::blue);
        writePng(root1 + QStringLiteral("/parent/48x48/apps/parent-only.png"), Qt::green);
        writePng(root2 + QStringLiteral("/unthemed-fallback.png"), Qt::yellow);
        writePng(overrideDir + QStringLiteral("/app-ext.png"), Qt::cyan);

        IconThemeStore store;
        store.setSearchPaths({root1, root2});

        const IconThemeHandle split = store.ensureThemeLoaded(QStringLiteral("split"));
        QVERIFY(split.isValid());
        // `../escape` and `badsize` (Size=-24) must be rejected; 16x16/apps (default Scale=1, Threshold=2)
        // and 32x32@2/apps stay.
        const auto hot = store.directoriesHot(split);
        QCOMPARE(hot.size(), std::size_t(2));
        QCOMPARE(hot[0].size, 16);
        QCOMPARE(hot[0].scale, 1);
        QCOMPARE(hot[0].threshold, 2);

        // PNG wins over SVG in same directory.
        QVERIFY(store.resolveIconPath(QStringLiteral("app-ext"), 16, 1, QStringLiteral("split"))
                    .endsWith(QStringLiteral("/16x16/apps/app-ext.png")));

        // extraThemeDir overrides themed lookup.
        QCOMPARE(store.resolveIconPath(QStringLiteral("app-ext"), 16, 1, QStringLiteral("split"), overrideDir),
                 overrideDir + QStringLiteral("/app-ext.png"));

        // ScaledDirectories from second root resolves at scale=2.
        QVERIFY(store.resolveIconPath(QStringLiteral("hidpi-icon"), 32, 2, QStringLiteral("split"))
                    .endsWith(QStringLiteral("/32x32@2/apps/hidpi-icon.png")));

        // Inherited from first root's Inherits=parent (second root's Inherits=ignored is skipped).
        QVERIFY(store.resolveIconPath(QStringLiteral("parent-only"), 48, 1, QStringLiteral("split"))
                    .endsWith(QStringLiteral("/parent/48x48/apps/parent-only.png")));

        // Closest-size Pass 2 picks 16x16/apps when requesting size 20.
        QVERIFY(store.resolveIconPath(QStringLiteral("app-ext"), 20, 1, QStringLiteral("split"))
                    .endsWith(QStringLiteral("/16x16/apps/app-ext.png")));

        // Unthemed fallback directly under root2.
        QCOMPARE(store.resolveIconPath(QStringLiteral("unthemed-fallback"), 24, 1, QStringLiteral("split")),
                 root2 + QStringLiteral("/unthemed-fallback.png"));

        // UTF-8 overload reuses caller output buffer cleanly.
        std::string outPath;
        QVERIFY(store.resolveIconPathUtf8("parent-only", 48, 1, QStringLiteral("split"), "", outPath));
        QVERIFY(outPath.ends_with("/parent/48x48/apps/parent-only.png"));
    }

    void rejectsUnsafeInputsOversizedIndexAndExtremePixmapDims()
    {
        QVERIFY(IconThemeStore::isUnsafeIconName(QStringLiteral("a/b")));
        QVERIFY(IconThemeStore::isUnsafeIconName(QStringLiteral("a\\b")));
        QVERIFY(IconThemeStore::isUnsafeIconName(QStringLiteral("..")));
        QVERIFY(IconThemeStore::isUnsafeThemeName(QStringLiteral("../etc")));
        QVERIFY(IconThemeStore::isUnsafeIconDir(QStringLiteral("..")));
        QVERIFY(IconThemeStore::isUnsafeIconDir(QStringLiteral("../foo")));
        QVERIFY(IconThemeStore::isUnsafeIconDir(QStringLiteral("/a/../b")));
        QVERIFY(IconThemeStore::isUnsafeIconDir(QStringLiteral("/a/..")));
        QVERIFY(!IconThemeStore::isUnsafeIconDir(QStringLiteral("/usr/share/icons")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString icons = dir.path() + QStringLiteral("/icons");
        // Write a >1 MiB index.theme and verify it is skipped safely.
        QByteArray oversized(1024 * 1024 + 64, '#');
        writeTextFile(icons + QStringLiteral("/huge/index.theme"), oversized);

        IconThemeStore store;
        store.setSearchPaths({icons});
        const IconThemeHandle huge = store.ensureThemeLoaded(QStringLiteral("huge"));
        QVERIFY(huge.isValid());
        QVERIFY(store.directoriesHot(huge).empty());

        // Adversarial negative / extreme QSize in decodePixmaps must not overflow signed math.
        QList<QPair<QSize, QByteArray>> hostilePixmaps;
        hostilePixmaps.append({QSize(INT_MIN, INT_MIN), QByteArray(16, '\0')});
        hostilePixmaps.append({QSize(0, 0), QByteArray(16, '\0')});
        QVERIFY(IconThemeResolver::decodePixmaps(hostilePixmaps, INT_MAX).isNull());
    }

    void resolverFifoCacheEvictionAndConcurrency()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString icons = dir.path() + QStringLiteral("/icons");
        writeTextFile(icons + QStringLiteral("/evicttheme/index.theme"),
                      "[Icon Theme]\nName=Evict\nDirectories=16x16/apps\n\n[16x16/apps]\nSize=16\nType=Fixed\n");
        writeTextFile(
            icons + QStringLiteral("/evicttheme2/index.theme"),
            "[Icon "
            "Theme]\nName=Evict2\nInherits=evicttheme\nDirectories=16x16/apps\n\n[16x16/apps]\nSize=16\nType=Fixed\n");

        // Give each of the 8 icons a distinct color so cache corruption or mis-indexing fails loudly.
        std::array<QColor, 8> colors;
        for (int i = 0; i < 8; ++i) {
            colors[static_cast<std::size_t>(i)] = QColor::fromRgb(20 + i * 28, 220 - i * 20, 40 + i * 19, 255);
            writePng(icons + QStringLiteral("/evicttheme/16x16/apps/icon-%1.png").arg(i),
                     colors[static_cast<std::size_t>(i)]);
        }

        const SavedEnvVar savedHome("XDG_DATA_HOME");
        const SavedEnvVar savedDirs("XDG_DATA_DIRS");
        auto* resolver = IconThemeResolver::instance();
        const auto envRestore = qScopeGuard([&]() {
            savedHome.restore();
            savedDirs.restore();
            resolver->setThemeName(QString());
        });

        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        qputenv("XDG_DATA_DIRS", dir.path().toUtf8());

        resolver->setThemeName(QStringLiteral("hicolor"));
        resolver->setThemeName(QStringLiteral("evicttheme"));

        // Insert 320 distinct keys (40 sizes x 8 icons > 256 cache limit) to trigger FIFO eviction
        // and backward-shift deletion in ResolvedImageCache.
        for (int sz = 1; sz <= 40; ++sz) {
            for (int i = 0; i < 8; ++i) {
                const QImage img = resolver->iconForName(QStringLiteral("icon-%1").arg(i), sz, 1);
                QVERIFY(!img.isNull());
                QCOMPARE(img.pixelColor(0, 0), colors[static_cast<std::size_t>(i)]);
            }
        }

        // Delete the fixture files from disk so every re-query MUST come from ResolvedImageCache.
        for (int i = 0; i < 8; ++i) {
            QVERIFY(QFile::remove(icons + QStringLiteral("/evicttheme/16x16/apps/icon-%1.png").arg(i)));
        }

        // Entries in the retained FIFO window (sizes 9..40 = last 256 entries) must all hit with exact colors.
        for (int sz = 9; sz <= 40; ++sz) {
            for (int i = 0; i < 8; ++i) {
                const QImage img = resolver->iconForName(QStringLiteral("icon-%1").arg(i), sz, 1);
                QVERIFY2(!img.isNull(),
                         qPrintable(QStringLiteral("cache lost retained entry sz=%1 i=%2").arg(sz).arg(i)));
                QCOMPARE(img.pixelColor(0, 0), colors[static_cast<std::size_t>(i)]);
            }
        }

        // Entries evicted from the FIFO window (sizes 1..8) must miss now that files are gone from disk.
        for (int i = 0; i < 8; ++i) {
            QVERIFY(resolver->iconForName(QStringLiteral("icon-%1").arg(i), 1, 1).isNull());
        }

        // Restore files on disk and exercise real concurrent iconForName() lookups alongside
        // concurrent setThemeName() theme switches.
        for (int i = 0; i < 8; ++i) {
            writePng(icons + QStringLiteral("/evicttheme/16x16/apps/icon-%1.png").arg(i),
                     colors[static_cast<std::size_t>(i)]);
        }

        std::atomic<bool> ok{true};
        std::atomic<bool> stopSwitch{false};
        std::vector<std::thread> readers;
        for (int t = 0; t < 3; ++t) {
            readers.emplace_back([resolver, &ok, &colors, t]() {
                for (int i = 0; i < 120; ++i) {
                    const int idx = (i + t) & 7;
                    const int sz = 16 + (i % 4);
                    const QImage img = resolver->iconForName(QStringLiteral("icon-%1").arg(idx), sz, 1);
                    if (img.isNull() || img.pixelColor(0, 0) != colors[static_cast<std::size_t>(idx)]) {
                        ok.store(false, std::memory_order_relaxed);
                    }
                }
            });
        }
        std::thread switcher([resolver, &stopSwitch]() {
            int step = 0;
            while (!stopSwitch.load(std::memory_order_relaxed)) {
                resolver->setThemeName((step++ & 1) ? QStringLiteral("evicttheme2") : QStringLiteral("evicttheme"));
            }
        });

        for (auto& th : readers) {
            th.join();
        }
        stopSwitch.store(true, std::memory_order_relaxed);
        switcher.join();
        QVERIFY(ok.load());
    }

    void qmlSingletonExposesThemeNameProperty()
    {
        PhosphorServiceIconTheme::registerQmlTypes();
        auto* resolver = IconThemeResolver::instance();
        const auto restoreTheme = qScopeGuard([&]() {
            resolver->setThemeName(QString());
        });

        resolver->setThemeName(QStringLiteral("qml-prop-alpha"));

        QQmlEngine engine;
        QQmlComponent comp(&engine);
        comp.setData(
            R"(import QtQml
               import Phosphor.Service.IconTheme 1.0
               QtObject {
                   property string currentTheme: IconThemeResolver.themeName
                   function switchTheme(name) { IconThemeResolver.themeName = name }
               })",
            QUrl(QStringLiteral("qrc:/test_icontheme_qml.qml")));
        QVERIFY2(comp.isReady(), qPrintable(comp.errorString()));

        std::unique_ptr<QObject> obj(comp.create());
        QVERIFY(obj);
        QCOMPARE(obj->property("currentTheme").toString(), QStringLiteral("qml-prop-alpha"));

        QSignalSpy changedSpy(resolver, &IconThemeResolver::themeChanged);
        QVERIFY(QMetaObject::invokeMethod(obj.get(), "switchTheme", Q_ARG(QVariant, QStringLiteral("qml-prop-beta"))));
        QCOMPARE(changedSpy.count(), 1);
        QCOMPARE(obj->property("currentTheme").toString(), QStringLiteral("qml-prop-beta"));
    }
};

QTEST_MAIN(TestIconThemeStore)
#include "test_iconthemestore.moc"
