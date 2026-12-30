// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// WallpaperCandidates over the fixture tree:
//
//   fixtures/wallpapers/
//     alpha.png            plain file
//     Beta.JPG             plain file, suffix case ignored
//     notes.txt            not an image
//     Empty/               a subdirectory, ignored by the flat scan

#include <PhosphorShellPicker/WallpaperCandidates.h>

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using PhosphorShellPicker::Candidate;
using PhosphorShellPicker::WallpaperCandidates;

namespace {

QString fixtures()
{
    return QDir(QStringLiteral(PHOSPHOR_PICKER_FIXTURES)).filePath(QStringLiteral("wallpapers"));
}

} // namespace

class TestWallpaperCandidates : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void imageSuffixes()
    {
        QVERIFY(WallpaperCandidates::isImageFile(QStringLiteral("a.png")));
        QVERIFY(WallpaperCandidates::isImageFile(QStringLiteral("a.JPG")));
        QVERIFY(WallpaperCandidates::isImageFile(QStringLiteral("a.webp")));
        QVERIFY(!WallpaperCandidates::isImageFile(QStringLiteral("a.txt")));
        QVERIFY(WallpaperCandidates::isImageFile(QStringLiteral("a.svg")));
        QVERIFY(!WallpaperCandidates::isImageFile(QStringLiteral("noext")));
    }

    void scanFindsPlainImageFilesOnly()
    {
        const QList<Candidate> found = WallpaperCandidates::scanDirectory(fixtures());
        QCOMPARE(found.size(), 2);
        QCOMPARE(found[0].name, QStringLiteral("alpha"));
        QCOMPARE(found[0].source, QStringLiteral("file"));
        QCOMPARE(found[1].name, QStringLiteral("Beta"));
        QCOMPARE(found[1].source, QStringLiteral("file"));
    }

    void scanIgnoresSubdirectories()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("nested/contents/images")));
        QFile nestedImage(root.filePath(QStringLiteral("nested/contents/images/3840x2160.png")));
        QVERIFY(nestedImage.open(QIODevice::WriteOnly));
        nestedImage.close();

        QVERIFY(WallpaperCandidates::scanDirectory(root.path()).isEmpty());
    }

    // ctest runs this with no locale too. The order is the same there.
    void scanHasTheOrderOfTheNames()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        for (const QString& name :
             {QStringLiteral("zebra.png"), QStringLiteral("Écran.png"), QStringLiteral("wall 10.png"),
              QStringLiteral("wall_2.png"), QStringLiteral("wall.png"), QStringLiteral("Beta.png"),
              QStringLiteral("wall 2.png"), QStringLiteral("alpha.png")}) {
            QFile file(root.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QStringList names;
        for (const Candidate& candidate : WallpaperCandidates::scanDirectory(root.path())) {
            names.append(candidate.name);
        }
        QCOMPARE(names,
                 (QStringList{QStringLiteral("alpha"), QStringLiteral("Beta"), QStringLiteral("Écran"),
                              QStringLiteral("wall"), QStringLiteral("wall 2"), QStringLiteral("wall 10"),
                              QStringLiteral("wall_2"), QStringLiteral("zebra")}));
    }

    void scanOfMissingDirectoryIsEmpty()
    {
        QVERIFY(WallpaperCandidates::scanDirectory(QStringLiteral("/nonexistent/phosphor/wallpapers")).isEmpty());
    }

    void rescanLeadsWithTheCurrentWallpaperAndDedupes()
    {
        WallpaperCandidates candidates;
        candidates.setDirectories({fixtures()});
        // The current wallpaper is one of the scanned files, reached
        // through a different (non-canonical) path.
        candidates.setCurrentPath(fixtures() + QStringLiteral("/Empty/../Beta.JPG"));
        QSignalSpy changed(&candidates, &WallpaperCandidates::candidatesChanged);
        candidates.rescan();
        QCOMPARE(changed.count(), 1);
        QCOMPARE(candidates.count(), 2);
        const QVariantList list = candidates.candidates();
        QCOMPARE(list[0].toMap().value(QStringLiteral("source")).toString(), QStringLiteral("current"));
        QCOMPARE(list[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Beta"));
        QCOMPARE(list[1].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("alpha"));

        // An identical rescan is silent.
        candidates.rescan();
        QCOMPARE(changed.count(), 1);
    }

    void unknownCurrentPathIsSkipped()
    {
        WallpaperCandidates candidates;
        candidates.setDirectories({fixtures()});
        candidates.setCurrentPath(QStringLiteral("/nonexistent/wallpaper.png"));
        candidates.rescan();
        QCOMPARE(candidates.count(), 2);
        QCOMPARE(candidates.candidates()[0].toMap().value(QStringLiteral("source")).toString(), QStringLiteral("file"));
    }

    void directoriesAreScannedInOrder()
    {
        QTemporaryDir second;
        QVERIFY(second.isValid());
        QFile extra(second.filePath(QStringLiteral("zeta.png")));
        QVERIFY(extra.open(QIODevice::WriteOnly));
        extra.close();

        WallpaperCandidates candidates;
        candidates.setDirectories({second.path(), fixtures()});
        candidates.rescan();
        QCOMPARE(candidates.count(), 3);
        QCOMPARE(candidates.candidates()[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("zeta"));
    }
};

QTEST_GUILESS_MAIN(TestWallpaperCandidates)
#include "test_wallpapercandidates.moc"
