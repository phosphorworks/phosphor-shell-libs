// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// AppearanceStore::followFile(): the edits of the user in the settings file while the store runs.

#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/WallpaperScheme.h>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using PhosphorTheme::AppearanceStore;

namespace {
// Longer than the debounce of the watch and the delay of a mistake together.
constexpr int kQuietMs = 1800;

const QString kGap = QStringLiteral("gap");
const QString kRadius = QStringLiteral("radius");
const QString kEdge = QStringLiteral("edge");

QByteArray document(const QVariantMap& settings)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                     {QStringLiteral("settings"), QJsonObject::fromVariantMap(settings)}})
        .toJson();
}

// A folder with a settings file, and the changes that a user makes in it.
struct Folder
{
    QTemporaryDir dir;
    QString path = dir.filePath(QStringLiteral("config/appearance.json"));

    Folder()
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
    }
    explicit Folder(const QVariantMap& settings)
        : Folder()
    {
        writeInPlace(document(settings));
    }
    bool writeInPlace(const QByteArray& bytes) const
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
    }
    // As most editors save: a new file takes the place of the old one.
    bool replace(const QByteArray& bytes) const
    {
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    }
    QByteArray bytes() const
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    QVariantMap saved() const
    {
        return AppearanceStore(path).values();
    }
    QStringList copies() const
    {
        return QFileInfo(path).absoluteDir().entryList({QStringLiteral("appearance.json.*.bak")});
    }
};

int number(const AppearanceStore& store, const QString& key)
{
    return store.values().value(key).toInt();
}
} // namespace

class TestAppearanceStoreFollow : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void anEditChangesTheSettings_data()
    {
        QTest::addColumn<bool>("replaced");
        QTest::newRow("in place") << false;
        QTest::newRow("replaced") << true;
    }
    void anEditChangesTheSettings()
    {
        QFETCH(bool, replaced);
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        // The radius goes, so it takes its default.
        const auto edited = document({{kGap, 30}});
        QVERIFY(replaced ? folder.replace(edited) : folder.writeInPlace(edited));
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 18);
        QVERIFY(store.error().isEmpty());
        // A second edit still counts.
        QVERIFY(folder.replace(document({{kGap, 40}})));
        QTRY_COMPARE(number(store, kGap), 40);
        QCOMPARE(mistakes.count(), 0);
    }
    void aStoreThatDoesNotFollowKeepsItsValues()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QTest::qWait(300);
        QCOMPARE(number(store, kGap), 10);
    }
    // The file and its folder come after the start, go and come again.
    void aFileThatComesLaterCounts()
    {
        const Folder folder;
        const QString directory = QFileInfo(folder.path).absolutePath();
        QVERIFY(QDir(directory).removeRecursively());
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QVERIFY(QDir().mkpath(directory));
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QTRY_COMPARE(number(store, kGap), 30);
        QVERIFY(QDir(directory).removeRecursively());
        QTRY_COMPARE(number(store, kGap), 8);
        QVERIFY(QDir().mkpath(directory));
        QVERIFY(folder.replace(document({{kGap, 40}})));
        QTRY_COMPARE(number(store, kGap), 40);
        QCOMPARE(mistakes.count(), 0);
    }
    void aWriteOfTheStoreIsNoEdit()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.setValue(kGap, 12));
        QSignalSpy changes(&store, &AppearanceStore::changed);
        QTest::qWait(600);
        QCOMPARE(changes.count(), 0);
        // The same settings in another order.
        QByteArray other = "{\"settings\":{\"radius\":20,\"gap\":12},\"version\":1}";
        QVERIFY(folder.replace(other));
        QTest::qWait(600);
        QCOMPARE(changes.count(), 0);
        QCOMPARE(folder.bytes(), other);
    }
    // An edit that the watch did not tell yet is not lost.
    void aChangeOfTheStoreKeepsAnEditJustBeforeIt()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 20}})));
        QVERIFY(store.setValue(kRadius, 14));
        QCOMPARE(number(store, kGap), 30);
        QCOMPARE(folder.saved().value(kGap).toInt(), 30);
        QCOMPARE(folder.saved().value(kRadius).toInt(), 14);
    }
    // The map of a caller has the values from before the edit.
    void aMapFromBeforeAnEditGivesOnlyItsChanges()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        auto next = store.values();
        next[kRadius] = 14;
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 20}})));
        QVERIFY(store.setValues(next));
        QCOMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
        QCOMPARE(folder.saved(), store.values());
    }

    void aFileWithAMistakeKeepsTheSettings()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QSignalSpy changes(&store, &AppearanceStore::changed);
        const QByteArray faulty = "{\n  \"version\": 1\n  \"settings\": {\"gap\": 30}\n}\n";
        const QString message =
            QStringLiteral("appearance.json, line 2: a comma is missing. Keeping the current settings.");
        for (int save = 1; save <= 2; ++save) {
            QVERIFY(folder.replace(faulty));
            QTRY_COMPARE(mistakes.count(), save);
            QCOMPARE(mistakes.last().first().toString(), message);
        }
        QCOMPARE(changes.count(), 0);
        QCOMPARE(number(store, kGap), 10);
        QVERIFY(store.unreadable());
        QVERIFY(!store.neverRead());
        QVERIFY2(store.error().contains(QStringLiteral("(line 2: a comma is missing)")), qPrintable(store.error()));
        // The store does not write over it.
        QVERIFY(!store.setValue(kRadius, 14));
        QVERIFY(!store.beginPreview());
        QCOMPARE(folder.bytes(), faulty);
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QTRY_COMPARE(number(store, kGap), 30);
        QVERIFY(!store.unreadable());
        QVERIFY(store.error().isEmpty());
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 2);
    }
    // The user takes the mistake back: the bytes are the ones from before it.
    void theOldFileAgainEndsTheError()
    {
        const auto good = document({{kGap, 10}});
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(folder.replace("{"));
        QTRY_VERIFY(store.unreadable());
        QVERIFY(folder.replace(good));
        QTRY_VERIFY(!store.unreadable());
        QVERIFY(store.error().isEmpty());
        QVERIFY(store.setValue(kRadius, 14));
    }
    void aFileThatHoldsNoSettingsIsAMistake_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("reason");
        QTest::newRow("version") << QByteArray(R"({"version":2,"settings":{"gap":30}})")
                                 << QStringLiteral("version must be 1");
        QTest::newRow("settings") << QByteArray(R"({"version":1,"settings":[]})")
                                  << QStringLiteral("settings must be an object");
        QTest::newRow("size") << QByteArray(R"({"version":1,"settings":{"gap":30}})").leftJustified(70000, ' ')
                              << QStringLiteral("the file has more than 64 KiB");
    }
    void aFileThatHoldsNoSettingsIsAMistake()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, reason);
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QVERIFY(folder.replace(bytes));
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(mistakes.first().first().toString(),
                 QStringLiteral("appearance.json: %1. Keeping the current settings.").arg(reason));
        QCOMPARE(number(store, kGap), 10);
        QVERIFY(!store.setValue(kGap, 12));
        QCOMPARE(folder.bytes(), bytes);
    }
    // An editor that saves in place empties the file first.
    void anEmptyFileWaitsForItsText()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QElapsedTimer sinceEmpty;
        sinceEmpty.start();
        QVERIFY(folder.writeInPlace({}));
        QTest::qWait(400);
        QCOMPARE(number(store, kGap), 10);
        QVERIFY(folder.writeInPlace(document({{kGap, 30}})));
        QTRY_COMPARE(number(store, kGap), 30);
        // On a slow machine, the wait for the text can be over.
        if (sinceEmpty.elapsed() < 900)
            QCOMPARE(mistakes.count(), 0);
        mistakes.clear();
        QVERIFY(folder.writeInPlace({}));
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(number(store, kGap), 30);
    }

    void aWrongValueKeepsTheOneFromBefore_data()
    {
        QTest::addColumn<QVariantMap>("edit");
        QTest::addColumn<QString>("text");
        QTest::newRow("one") << QVariantMap{{kGap, 999}, {kRadius, 14}}
                             << QStringLiteral("gap must be a whole number from 0 to 200. Keeping the current value.");
        QTest::newRow("three") << QVariantMap{{kGap, 999},
                                              {kEdge, QStringLiteral("middle")},
                                              {QStringLiteral("palette"), QStringLiteral("library")},
                                              {kRadius, 14}}
                               << QStringLiteral(
                                      "edge must be one of: top, bottom. 2 more mistakes. Keeping the current values.");
        // The gap has the wrong name: it is missing, and it keeps its value too.
        QTest::newRow("name") << QVariantMap{{QStringLiteral("gapp"), 30}, {kRadius, 14}}
                              << QStringLiteral("there is no setting \"gapp\". Keeping the current value.");
    }
    void aWrongValueKeepsTheOneFromBefore()
    {
        QFETCH(QVariantMap, edit);
        QFETCH(QString, text);
        const Folder folder({{kGap, 10}, {kRadius, 20}, {kEdge, QStringLiteral("bottom")}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        if (!edit.contains(kEdge))
            edit[kEdge] = QStringLiteral("bottom");
        const auto edited = document(edit);
        for (int save = 1; save <= 2; ++save) {
            QVERIFY(folder.replace(edited));
            QTRY_COMPARE(mistakes.count(), save);
            QCOMPARE(mistakes.last().first().toString(), QStringLiteral("appearance.json: ") + text);
        }
        QCOMPARE(number(store, kRadius), 14);
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(store.values().value(kEdge).toString(), QStringLiteral("bottom"));
        QCOMPARE(store.values().value(QStringLiteral("palette")).toString(), QStringLiteral("spectrum"));
        QCOMPARE(folder.bytes(), edited);
        // The next save writes the value in use, and keeps a copy of the file.
        QVERIFY(store.setValue(QStringLiteral("glow"), false));
        QCOMPARE(folder.saved(), store.values());
        QCOMPARE(folder.copies().size(), 1);
        QTest::qWait(600);
        QCOMPARE(mistakes.count(), 2);
    }
    // A change of the store reads the save before the watch tells it.
    void aWrongValueBeforeAChangeOfTheStoreHasOneMessage()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QVERIFY(folder.replace(document({{kGap, 999}})));
        // Refused, so the file stays as it is.
        QVERIFY(!store.setValue(kRadius, 999));
        QCOMPARE(mistakes.count(), 1);
        QTest::qWait(600);
        QCOMPARE(mistakes.count(), 1);
    }
    void aMistakeAtTheStartUsesTheDefaults_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("message");
        QTest::newRow("file") << QByteArray("{\"version\":1,") << QStringLiteral("Using the defaults.");
        QTest::newRow("value") << document({{kGap, 999}, {kRadius, 20}})
                               << QStringLiteral(
                                      "appearance.json: gap must be a whole number from 0 to 200. Using the default.");
    }
    void aMistakeAtTheStartUsesTheDefaults()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, message);
        const Folder folder;
        QVERIFY(folder.writeInPlace(bytes));
        AppearanceStore store(folder.path);
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        store.followFile();
        QTRY_COMPARE(mistakes.count(), 1);
        QVERIFY2(mistakes.first().first().toString().endsWith(message),
                 qPrintable(mistakes.first().first().toString()));
        QCOMPARE(number(store, kGap), 8);
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 1);
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QTRY_COMPARE(number(store, kGap), 30);
        QVERIFY(!store.neverRead());
    }

    // The preview stays, its apply keeps the edits, and the preview wins for the same setting.
    void anApplyKeepsTheEditsInTheFile()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(kRadius, 14));
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 25}, {kEdge, QStringLiteral("bottom")}})));
        QTest::qWait(400);
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(number(store, kRadius), 14);
        QVERIFY(store.applyPreview());
        QVERIFY(!store.dirty());
        QCOMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
        QCOMPARE(store.values().value(kEdge).toString(), QStringLiteral("bottom"));
        QCOMPARE(folder.saved(), store.values());
        store.endPreview();
        QCOMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
    }
    void theEndOfAPreviewTakesTheFile()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(kRadius, 14));
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 20}})));
        store.endPreview();
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 20);
    }
    void anApplyDoesNotReplaceAFaultyFile()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(kRadius, 14));
        QVERIFY(folder.replace("{"));
        QVERIFY(!store.applyPreview());
        QVERIFY(store.error().contains(folder.path));
        QCOMPARE(folder.bytes(), QByteArray("{"));
        // The draft stays, and the user can go on with it.
        QCOMPARE(number(store, kRadius), 14);
        QVERIFY(store.setValue(kRadius, 15));
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 0);
        store.endPreview();
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(number(store, kGap), 10);
    }

    // The write of the store replaces the wrong value before the watch tells it.
    void aWrongValueThatAWriteReplacesHasItsMessage_data()
    {
        QTest::addColumn<QString>("during");
        QTest::newRow("apply") << QStringLiteral("apply");
        QTest::newRow("hold") << QStringLiteral("hold");
        QTest::newRow("start") << QStringLiteral("start");
    }
    void aWrongValueThatAWriteReplacesHasItsMessage()
    {
        QFETCH(QString, during);
        const bool isStart = during == QLatin1String("start");
        const Folder folder({{kGap, isStart ? 999 : 10}});
        AppearanceStore store(folder.path);
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        const bool isApply = during == QLatin1String("apply");
        store.setFileHeld(isStart);
        store.followFile();
        store.setFileHeld(!isApply);
        if (isApply)
            QVERIFY(store.beginPreview());
        if (!isStart)
            QVERIFY(folder.replace(document({{kGap, 999}})));
        QVERIFY(store.setValue(kRadius, 14));
        if (isApply)
            QVERIFY(store.applyPreview());
        QCOMPARE(folder.saved().value(kGap).toInt(), isStart ? 8 : 10);
        QCOMPARE(folder.saved().value(kRadius).toInt(), 14);
        QCOMPARE(folder.copies().size(), 1);
        QTest::qWait(400);
        QCOMPARE(mistakes.count(), 0);
        if (isApply)
            store.endPreview();
        else
            store.setFileHeld(false);
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 1);
        QCOMPARE(mistakes.first().first().toString(),
                 QStringLiteral("appearance.json: gap must be a whole number from 0 to 200. ")
                     + (isStart ? QStringLiteral("Using the default.") : QStringLiteral("Keeping the current value.")));
    }
    // A refused apply or change left an error about the file.
    void aCorrectedFileEndsTheErrorOfARefusedChange_data()
    {
        QTest::addColumn<bool>("held");
        QTest::addColumn<int>("gap");
        QTest::newRow("preview, the old file") << false << 10;
        QTest::newRow("preview, another file") << false << 30;
        QTest::newRow("hold, the old file") << true << 10;
        QTest::newRow("hold, another file") << true << 30;
    }
    void aCorrectedFileEndsTheErrorOfARefusedChange()
    {
        QFETCH(bool, held);
        QFETCH(int, gap);
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        store.setFileHeld(held);
        if (!held)
            QVERIFY(store.beginPreview());
        QVERIFY(folder.replace("{"));
        QCOMPARE(store.setValue(kRadius, 14), !held);
        if (!held)
            QVERIFY(!store.applyPreview());
        QVERIFY(!store.error().isEmpty());
        QVERIFY(folder.replace(document({{kGap, gap}})));
        if (held)
            store.setFileHeld(false);
        else
            store.endPreview();
        QTRY_VERIFY2(store.error().isEmpty(), qPrintable(store.error()));
        QTRY_COMPARE(number(store, kGap), gap);
    }
    // The store was told that the file is faulty, and the user corrects it during the hold.
    void aHeldFileThatIsCorrectedTakesAChange()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(folder.replace("{"));
        QTRY_VERIFY(store.unreadable());
        store.setFileHeld(true);
        QVERIFY(!store.setValue(kRadius, 14));
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QVERIFY2(store.setValue(kRadius, 14), qPrintable(store.error()));
        QVERIFY(!store.unreadable());
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(folder.saved().value(kGap).toInt(), 30);
        store.setFileHeld(false);
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
    }
    // An editor can remove the file for a moment. A change in that time does not bring the defaults.
    void aChangeWhileTheFileIsGoneKeepsTheSettings()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(QFile::remove(folder.path));
        QVERIFY(store.setValue(kRadius, 14));
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(folder.saved(), store.values());
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(kRadius, 15));
        QVERIFY(QFile::remove(folder.path));
        QVERIFY(store.applyPreview());
        store.endPreview();
        QTest::qWait(kQuietMs);
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(number(store, kRadius), 15);
        QCOMPARE(folder.saved(), store.values());
    }
    void aFileThatComesBackAtOnceBringsNoDefaults()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        bool hadDefault = false;
        connect(&store, &AppearanceStore::changed, &store, [&] {
            hadDefault |= number(store, kGap) == 8;
        });
        QElapsedTimer sinceGone;
        sinceGone.start();
        QVERIFY(QFile::remove(folder.path));
        QTest::qWait(300);
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QTRY_COMPARE(number(store, kGap), 30);
        if (sinceGone.elapsed() < 900)
            QVERIFY(!hadDefault);
    }
    // The watch told the fault before the preview, and the user corrects the file during it.
    void aPreviewAppliesToACorrectedFile()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(folder.replace("{"));
        QTRY_VERIFY(store.unreadable());
        store.setFileHeld(true);
        // The file is still faulty.
        QVERIFY(!store.beginPreview());
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QVERIFY2(store.beginPreview(), qPrintable(store.error()));
        store.setFileHeld(false);
        QVERIFY(store.setValue(kRadius, 14));
        QVERIFY2(store.applyPreview(), qPrintable(store.error()));
        QVERIFY(!store.unreadable());
        store.endPreview();
        QCOMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
        QCOMPARE(folder.saved(), store.values());
    }
    // The store has only the defaults, which are no settings of the user.
    void aStoreThatReadNothingShowsNoDefaultsDuringAHold()
    {
        const Folder folder;
        QVERIFY(folder.writeInPlace("{"));
        AppearanceStore store(folder.path);
        store.setFileHeld(true);
        store.followFile();
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QVERIFY(!store.beginPreview());
        // The change is saved, and the store still does not show the rest of the file.
        QVERIFY2(store.setValue(kRadius, 14), qPrintable(store.error()));
        QVERIFY(store.neverRead());
        QVERIFY(!store.beginPreview());
        const QString preset = folder.dir.filePath(QStringLiteral("preset.json"));
        QVERIFY(!store.exportPreset(QUrl::fromLocalFile(preset)));
        QVERIFY(!QFile::exists(preset));
        store.setFileHeld(false);
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 14);
        QVERIFY(store.error().isEmpty());
        QVERIFY(store.beginPreview());
        store.endPreview();
    }
    // The end of the preview writes the traits that came during it.
    void theErrorEndsWhenTheEndOfAPreviewWrites()
    {
        const QString wallpaper = QStringLiteral("/tmp/a.png");
        const Folder folder({{kGap, 10},
                             {QStringLiteral("wallpapers"),
                              QVariantMap{{QString(),
                                           QVariantMap{{QStringLiteral("path"), wallpaper},
                                                       {QStringLiteral("fit"), QStringLiteral("fill")}}}}}});
        AppearanceStore store(folder.path);
        QCOMPARE(PhosphorTheme::WallpaperScheme::primaryWallpaper(store.values()), wallpaper);
        store.followFile();
        QVERIFY(store.beginPreview());
        const QVariantMap traits{{QStringLiteral("path"), wallpaper}, {QStringLiteral("luminance"), 0.5}};
        QVERIFY2(store.setValue(QStringLiteral("wallpaperTraits"), traits), qPrintable(store.error()));
        const QByteArray good = folder.bytes();
        QVERIFY(folder.replace("{"));
        QVERIFY(!store.applyPreview());
        QVERIFY(!store.error().isEmpty());
        QVERIFY(folder.replace(good));
        // The watch does not read it, so only the write can end the error.
        store.setFileHeld(true);
        store.endPreview();
        QVERIFY(folder.bytes() != good);
        QVERIFY2(store.error().isEmpty(), qPrintable(store.error()));
    }
    // A handler that changes a setting makes no second message.
    void aHandlerThatWritesMakesNoSecondMessage()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.setFileHeld(true);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        bool isDone = false;
        connect(&store, &AppearanceStore::changed, &store, [&] {
            if (!std::exchange(isDone, true))
                QVERIFY(store.setValue(kEdge, QStringLiteral("bottom")));
        });
        QVERIFY(folder.replace(document({{kGap, 999}, {kRadius, 14}})));
        store.setFileHeld(false);
        QTRY_VERIFY(isDone);
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 1);
        QVERIFY(mistakes.first().first().toString().endsWith(QStringLiteral("Keeping the current value.")));
        QCOMPARE(number(store, kGap), 10);
        QCOMPARE(number(store, kRadius), 14);
        QCOMPARE(store.values().value(kEdge).toString(), QStringLiteral("bottom"));
        QCOMPARE(folder.saved(), store.values());
    }
    void eachSaveDuringAHoldHasItsMessage()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        store.setFileHeld(true);
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QVERIFY(folder.replace(document({{kGap, 999}, {kRadius, 20}})));
        QVERIFY(store.setValue(kEdge, QStringLiteral("bottom")));
        QVERIFY(folder.replace(document({{kGap, 10}, {kRadius, 999}, {kEdge, QStringLiteral("bottom")}})));
        QVERIFY(store.setValue(kEdge, QStringLiteral("top")));
        // No write replaces the last one.
        QVERIFY(folder.replace(document({{kGap, 10}, {kRadius, 20}, {kEdge, QStringLiteral("none")}})));
        store.setFileHeld(false);
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 3);
        QVERIFY(mistakes.at(2).first().toString().contains(kEdge));
        QVERIFY(mistakes.at(0).first().toString().contains(kGap));
        QVERIFY(mistakes.at(1).first().toString().contains(kRadius));
    }
    // The store started without a file.
    void aFaultyFileThatGoesAgainEndsTheError()
    {
        const Folder folder;
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.beginPreview());
        QVERIFY(folder.writeInPlace("{"));
        QVERIFY(!store.applyPreview());
        QVERIFY(!store.error().isEmpty());
        QVERIFY(QFile::remove(folder.path));
        store.endPreview();
        QTRY_VERIFY2(store.error().isEmpty(), qPrintable(store.error()));
    }
    void aFailedWriteChangesNothing()
    {
        if (::geteuid() == 0)
            QSKIP("root writes to a read-only folder");
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        const QString directory = QFileInfo(folder.path).absolutePath();
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.beginPreview());
        QVERIFY(store.setValue(kRadius, 14));
        const auto edited = document({{kGap, 30}, {kRadius, 20}});
        QVERIFY(folder.replace(edited));
        const auto draft = store.values();
        QVERIFY(QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        const bool applied = store.applyPreview();
        QVERIFY(
            QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QVERIFY(!applied);
        QVERIFY(!store.error().isEmpty());
        QCOMPARE(store.values(), draft);
        QCOMPARE(folder.bytes(), edited);
        store.endPreview();
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(number(store, kRadius), 20);
    }
    // A mistake in one color does not cost the choice of the palette.
    void aPaletteWithAWrongColorKeepsTheChoice()
    {
        const QString palette = QStringLiteral("palette");
        const QString tokens = QStringLiteral("libraryPalette");
        const QVariantMap colors{{QStringLiteral("surface"), QStringLiteral("#101010")},
                                 {QStringLiteral("primary"), QStringLiteral("#ff6633")}};
        const Folder folder({{QStringLiteral("libraryPaletteName"), QStringLiteral("Mine")}, {tokens, colors}});
        AppearanceStore store(folder.path);
        store.followFile();
        const auto good = store.values().value(tokens);
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        auto wrong = colors;
        wrong[QStringLiteral("primary")] = QStringLiteral("#ff66zz");
        QVERIFY(folder.replace(document({{QStringLiteral("libraryPaletteName"), QStringLiteral("Mine")},
                                         {tokens, wrong},
                                         {palette, QStringLiteral("library")}})));
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(store.values().value(palette).toString(), QStringLiteral("library"));
        QCOMPARE(store.values().value(tokens), good);
        QVERIFY(!mistakes.first().first().toString().contains(QStringLiteral("more")));
        // The file loses the palette that the preview uses.
        QVERIFY(folder.replace(
            document({{QStringLiteral("libraryPaletteName"), QStringLiteral("Mine")}, {tokens, colors}})));
        QTRY_COMPARE(store.values().value(palette).toString(), QStringLiteral("spectrum"));
        QVERIFY(store.beginPreview());
        QVERIFY(store.choosePaletteSource(QStringLiteral("custom")));
        QVERIFY(folder.replace(document({{kGap, 30}})));
        QVERIFY2(store.applyPreview(), qPrintable(store.error()));
        QCOMPARE(store.values().value(palette).toString(), QStringLiteral("library"));
        QCOMPARE(number(store, kGap), 30);
        store.endPreview();
    }
    // The mode that the user applies stays when the file asks for the one of the system.
    void anAppliedModeWinsOverTheOneOfTheSystem()
    {
        const Folder folder({{kGap, 10}});
        AppearanceStore store(folder.path);
        store.followFile();
        QVERIFY(store.beginPreview());
        QVERIFY(store.setColorMode(QStringLiteral("light"), true));
        QVERIFY(folder.replace(document({{QStringLiteral("followSystemColorScheme"), true}, {kGap, 30}})));
        QVERIFY(store.applyPreview());
        store.endPreview();
        QVERIFY(store.updateSystemColorScheme(true));
        QCOMPARE(store.values().value(QStringLiteral("colorMode")).toString(), QStringLiteral("light"));
        QCOMPARE(number(store, kGap), 30);
    }

    void aHoldKeepsTheSettings()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        QSignalSpy mistakes(&store, &AppearanceStore::fileMistake);
        QSignalSpy changes(&store, &AppearanceStore::changed);
        store.setFileHeld(true);
        // A mistake that is corrected during the hold has no message.
        QVERIFY(folder.replace("{"));
        QTest::qWait(kQuietMs);
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 20}})));
        QTest::qWait(400);
        QCOMPARE(changes.count(), 0);
        store.setFileHeld(false);
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(changes.count(), 1);
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 0);
        // One that is still there has one.
        store.setFileHeld(true);
        QVERIFY(folder.replace("{"));
        QTest::qWait(kQuietMs);
        QCOMPARE(mistakes.count(), 0);
        store.setFileHeld(false);
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(number(store, kGap), 30);
    }
    // The change of the store is saved, the edit is not lost, and it counts only after the hold.
    void aChangeDuringAHoldKeepsTheEdit()
    {
        const Folder folder({{kGap, 10}, {kRadius, 20}});
        AppearanceStore store(folder.path);
        store.followFile();
        store.setFileHeld(true);
        QVERIFY(folder.replace(document({{kGap, 30}, {kRadius, 20}})));
        QVERIFY(store.setValue(kRadius, 14));
        QVERIFY(store.setValue(kEdge, QStringLiteral("bottom")));
        QCOMPARE(number(store, kGap), 10);
        const auto saved = folder.saved();
        QCOMPARE(saved.value(kGap).toInt(), 30);
        QCOMPARE(saved.value(kRadius).toInt(), 14);
        QCOMPARE(saved.value(kEdge).toString(), QStringLiteral("bottom"));
        store.setFileHeld(false);
        QTRY_COMPARE(number(store, kGap), 30);
        QCOMPARE(store.values(), saved);
    }
};

QTEST_GUILESS_MAIN(TestAppearanceStoreFollow)
#include "test_appearancestore_follow.moc"
