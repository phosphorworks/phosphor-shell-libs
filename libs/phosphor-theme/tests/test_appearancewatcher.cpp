// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/AppearanceWatcher.h>

#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace PhosphorTheme;

class TestAppearanceWatcher : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void findsNewDirectoriesAndReattachesAfterAtomicReplacement()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("new/nested/appearance.json"));
        AppearanceWatcher watcher(path);
        QSignalSpy changed(&watcher, &AppearanceWatcher::changed);
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("radius"), 23));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 23);
        QVERIFY(store.setValue(QStringLiteral("radius"), 27));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 27);
        QVERIFY(store.setValue(QStringLiteral("radius"), 30));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 30);
        QCOMPARE(changed.count(), 3);
    }

    void previewsRevertAndApply()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore store(path);
        QVERIFY(store.setValue(QStringLiteral("radius"), 22));
        AppearanceWatcher watcher(path);
        QCOMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 22);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(QStringLiteral("radius"), 26));
        QVERIFY(store.setValue(QStringLiteral("glow"), false));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 26);
        QTRY_VERIFY(!watcher.values().value(QStringLiteral("glow")).toBool());
        QCOMPARE(AppearanceStore(path).values().value(QStringLiteral("radius")).toInt(), 22);
        store.revertPreview();
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 22);
        QVERIFY(store.setValue(QStringLiteral("radius"), 29));
        QVERIFY(store.applyPreview());
        QVERIFY(store.setValue(QStringLiteral("radius"), 28));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 28);
        store.endPreview();
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 29);
    }

    void orphanPreviewFallsBackToSavedValues()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("appearance.json"));
        AppearanceStore saved(path);
        QVERIFY(saved.setValue(QStringLiteral("radius"), 21));
        AppearanceWatcher watcher(path);
        // Simulate a producer losing ownership without deleting its draft.
        QLockFile owner(path + QStringLiteral(".preview.lock"));
        owner.setStaleLockTime(0);
        QVERIFY(owner.tryLock());
        AppearanceStore draft(path + QStringLiteral(".preview"));
        QVERIFY(draft.setValue(QStringLiteral("radius"), 25));
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 25);
        owner.unlock();
        QTRY_COMPARE(watcher.values().value(QStringLiteral("radius")).toInt(), 21);
        QVERIFY(QFile::exists(path + QStringLiteral(".preview")));
        // A newly created reader must also reject that abandoned draft.
        AppearanceWatcher restarted(path);
        QCOMPARE(restarted.values().value(QStringLiteral("radius")).toInt(), 21);
    }
};

QTEST_GUILESS_MAIN(TestAppearanceWatcher)
#include "test_appearancewatcher.moc"
