// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorFsLoader/SettingsFileWatcher.h>
#include <PhosphorShellNotifications/NotificationRulesModel.h>

#include <QAbstractListModel>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>

using PhosphorShellNotifications::NotificationRulesModel;

namespace {

class StubHistoryModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        PayloadRole = Qt::UserRole + 1,
    };

    explicit StubHistoryModel(QList<QVariantMap> rows, QObject* parent = nullptr)
        : QAbstractListModel(parent)
        , m_rows(std::move(rows))
    {
    }

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
            return {};
        if (role == PayloadRole)
            return m_rows.at(index.row());
        return {};
    }

    QHash<int, QByteArray> roleNames() const override
    {
        return {{PayloadRole, "payload"}};
    }

private:
    QList<QVariantMap> m_rows;
};

} // namespace

class TestNotificationRules : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void evaluateEmptyAndUnmatched();
    void evaluateMatchingAndFields();
    void crudAndModelRoles();
    void persistenceRoundTrip();
    void loadRejectsCorruptOversizedAndNonRegularFiles();
    void saveRejectsSymlinkAndOversizedPayload();
    void loadEmitsCountChangedOnlyWhenCountChanges();
    void nameLengthsAndRecentScanAreBounded();
    void recentAppsDeduplicatesAndExcludesExistingRules();
    void theToneFollowsTheKindOfTheApp_data();
    void theToneFollowsTheKindOfTheApp();
    void aStoredToneIsIgnored();
    void destroyInsideSignalSlotIsSafe();
    void aSavedRuleIsInTheFile();
    void aRuleThatIsNotSavedChangesNothing_data();
    void aRuleThatIsNotSavedChangesNothing();
    void thePanelDoesNotReplaceAFaultyFile();
    void aChangeKeepsWhatTheUserEdited();
    void aMistakeInOneRuleKeepsTheFile_data();
    void aMistakeInOneRuleKeepsTheFile();
    void anIconOfAnotherVersionStaysInTheFile();
    void aRefusalNamesAFaultyFile();
    void anEmptyFileIsNotReplaced();
    void theNextCallSavesAChangeThatWasNotSaved();
    void theNextCallSavesARemovalThatWasNotSaved_data();
    void theNextCallSavesARemovalThatWasNotSaved();
    void theModelFollowsTheFile();
    void aWrongValueKeepsTheOneFromBefore();
    void theMessageTellsWhatHappens_data();
    void theMessageTellsWhatHappens();
    void theMessageTellsWhichRulesCount_data();
    void theMessageTellsWhichRulesCount();
    void theMessageTellsTheFirstRead();
    void theMessageTellsAChangeThatIsNotSaved();
    void aHeldFileWaits();
    void aMistakeAtTheStartIsTold();
    void aCorrectedFileHasNoMistake();
    void aChangeThatIsNotSavedStays();
    void aRemovedFaultyFileGivesNoRules();
    void anEditAfterASaveIsTold();
    void aNewPathIsFollowed();
};

void TestNotificationRules::evaluateEmptyAndUnmatched()
{
    NotificationRulesModel model;
    QVERIFY(model.evaluate({}).isEmpty());
    QVERIFY(model.evaluate({{QStringLiteral("appName"), QStringLiteral("Mail")}}).isEmpty());

    QVERIFY(model.addRule(QStringLiteral("discord"), QStringLiteral("Discord"), true, -1));
    QVERIFY(model.evaluate({{QStringLiteral("appName"), QStringLiteral("Calendar")}}).isEmpty());
    QVERIFY(model.evaluate({{QStringLiteral("desktopEntry"), QString()}}).isEmpty());
}

void TestNotificationRules::evaluateMatchingAndFields()
{
    NotificationRulesModel model;
    QVERIFY(model.addRule(QStringLiteral("org.example.Chat"), QStringLiteral("Chat App"), true, -1));
    QVERIFY(model.addRule(QStringLiteral("build-runner.desktop"), QStringLiteral("Build runner"), false, 3000));
    QVERIFY(model.addRule(QStringLiteral("org.gnome.Calendar"), QStringLiteral("Calendar"), false, 0));
    QVERIFY(model.addRule(QStringLiteral("notes"), QStringLiteral("Notes"), false, -1));

    // Match desktopEntry case-insensitively and ignoring trailing `.desktop`.
    const QVariantMap chatVerdict =
        model.evaluate({{QStringLiteral("desktopEntry"), QStringLiteral("ORG.EXAMPLE.CHAT.desktop")},
                        {QStringLiteral("appName"), QStringLiteral("Other")}});
    QCOMPARE(chatVerdict.value(QStringLiteral("suppress")).toBool(), true);
    QCOMPARE(chatVerdict.value(QStringLiteral("timeout")).toInt(), -1);

    // Match rule registered with `.desktop` against bare desktopEntry.
    const QVariantMap buildVerdict = model.evaluate({{QStringLiteral("desktopEntry"), QStringLiteral("build-runner")}});
    QCOMPARE(buildVerdict.value(QStringLiteral("suppress")).toBool(), false);
    QCOMPARE(buildVerdict.value(QStringLiteral("timeout")).toInt(), 3000);

    // Persistent rule (timeout 0 = stay on screen).
    const QVariantMap calendarVerdict =
        model.evaluate({{QStringLiteral("appKey"), QStringLiteral("org.gnome.Calendar")}});
    QCOMPARE(calendarVerdict.value(QStringLiteral("suppress")).toBool(), false);
    QCOMPARE(calendarVerdict.value(QStringLiteral("timeout")).toInt(), 0);

    // Match by display appName fallback when desktopEntry is absent.
    const QVariantMap fallbackVerdict = model.evaluate({{QStringLiteral("appName"), QStringLiteral("chat app")}});
    QCOMPARE(fallbackVerdict.value(QStringLiteral("suppress")).toBool(), true);

    // Default rule preserves -1.
    const QVariantMap defaultVerdict = model.evaluate({{QStringLiteral("appName"), QStringLiteral("NOTES")}});
    QCOMPARE(defaultVerdict.value(QStringLiteral("suppress")).toBool(), false);
    QCOMPARE(defaultVerdict.value(QStringLiteral("timeout")).toInt(), -1);
}

void TestNotificationRules::crudAndModelRoles()
{
    NotificationRulesModel model;
    QSignalSpy countSpy(&model, &NotificationRulesModel::countChanged);
    QSignalSpy rulesSpy(&model, &NotificationRulesModel::rulesChanged);
    QSignalSpy addedSpy(&model, &NotificationRulesModel::ruleAdded);
    QSignalSpy changedSpy(&model, &NotificationRulesModel::ruleChanged);
    QSignalSpy removedSpy(&model, &NotificationRulesModel::ruleRemoved);

    QVERIFY(!model.addRule(QStringLiteral("   ")));
    QVERIFY(model.addRule(QStringLiteral("slack"), QStringLiteral("Slack")));
    // Duplicate (case and .desktop insensitive) is rejected.
    QVERIFY(!model.addRule(QStringLiteral("SLACK.desktop"), QStringLiteral("Slack")));
    QVERIFY(model.addRule(QStringLiteral("firefox"), QStringLiteral("Firefox"), false, 5000));

    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(countSpy.count(), 2);
    QCOMPARE(addedSpy.count(), 2);
    QVERIFY(model.hasRule(QStringLiteral("SLACK")));
    QVERIFY(model.hasRule(QStringLiteral("firefox.desktop")));

    // Newly added rule is prepended at row 0.
    const QModelIndex first = model.index(0, 0);
    QCOMPARE(first.data(NotificationRulesModel::AppIdRole).toString(), QStringLiteral("firefox"));
    QCOMPARE(first.data(NotificationRulesModel::AppNameRole).toString(), QStringLiteral("Firefox"));
    QCOMPARE(first.data(NotificationRulesModel::IconRole).toString(), QStringLiteral("globe"));
    QCOMPARE(first.data(NotificationRulesModel::SuppressRole).toBool(), false);
    QCOMPARE(first.data(NotificationRulesModel::TimeoutRole).toInt(), 5000);
    QVERIFY(!model.data(model.index(99, 0)).isValid());

    QVERIFY(model.setSuppress(QStringLiteral("firefox"), true));
    QVERIFY(model.setTimeout(QStringLiteral("firefox"), 10000));
    QCOMPARE(changedSpy.count(), 2);
    QCOMPARE(model.ruleFor(QStringLiteral("firefox")).value(QStringLiteral("suppress")).toBool(), true);
    QCOMPARE(model.ruleFor(QStringLiteral("firefox")).value(QStringLiteral("timeout")).toInt(), 10000);

    // Negative timeouts normalize to -1. Excessive values clamp to kMaxTimeoutMs.
    QVERIFY(model.setTimeout(QStringLiteral("firefox"), -42));
    QCOMPARE(model.ruleFor(QStringLiteral("firefox")).value(QStringLiteral("timeout")).toInt(), -1);
    QVERIFY(model.setTimeout(QStringLiteral("firefox"), NotificationRulesModel::kMaxTimeoutMs + 5000));
    QCOMPARE(model.ruleFor(QStringLiteral("firefox")).value(QStringLiteral("timeout")).toInt(),
             NotificationRulesModel::kMaxTimeoutMs);

    QVERIFY(!model.removeRule(QStringLiteral("missing")));
    QVERIFY(model.removeRule(QStringLiteral("slack")));
    QCOMPARE(removedSpy.count(), 1);
    QCOMPARE(model.rowCount(), 1);
    QVERIFY(!model.hasRule(QStringLiteral("slack")));

    model.clear();
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(rulesSpy.count() >= 5);
}

void TestNotificationRules::persistenceRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sub/notification-rules.json"));

    {
        NotificationRulesModel writer;
        writer.setStateFilePath(path);
        QCOMPARE(writer.rowCount(), 0);
        QVERIFY(writer.addRule(QStringLiteral("discord"), QStringLiteral("Discord"), true, -1, QStringLiteral("chat")));
        QVERIFY(writer.addRule(QStringLiteral("org.gnome.Calendar"), QStringLiteral("Calendar"), false, 0,
                               QStringLiteral("calendar")));
        QVERIFY(writer.addRule(QStringLiteral("build"), QStringLiteral("Build runner"), false, 3000,
                               QStringLiteral("terminal")));
    }

    QVERIFY(QFile::exists(path));

    NotificationRulesModel reader;
    reader.setStateFilePath(path);
    QCOMPARE(reader.rowCount(), 3);
    QCOMPARE(reader.index(0, 0).data(NotificationRulesModel::AppIdRole).toString(), QStringLiteral("build"));
    QCOMPARE(reader.index(0, 0).data(NotificationRulesModel::TimeoutRole).toInt(), 3000);
    QCOMPARE(reader.index(1, 0).data(NotificationRulesModel::AppIdRole).toString(),
             QStringLiteral("org.gnome.Calendar"));
    QCOMPARE(reader.index(1, 0).data(NotificationRulesModel::TimeoutRole).toInt(), 0);
    QCOMPARE(reader.index(2, 0).data(NotificationRulesModel::AppIdRole).toString(), QStringLiteral("discord"));
    QCOMPARE(reader.index(2, 0).data(NotificationRulesModel::SuppressRole).toBool(), true);
    QCOMPARE(reader.index(2, 0).data(NotificationRulesModel::ToneRole).toString(), QStringLiteral("purple"));
}

void TestNotificationRules::loadRejectsCorruptOversizedAndNonRegularFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // 1. Corrupt JSON.
    const QString corruptPath = dir.filePath(QStringLiteral("corrupt.json"));
    {
        QFile f(corruptPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ not valid json");
    }
    NotificationRulesModel corruptModel;
    corruptModel.setStateFilePath(corruptPath);
    QVERIFY(!corruptModel.load());
    QCOMPARE(corruptModel.rowCount(), 0);

    // 2. Wrong root shape (missing rules array).
    const QString badShapePath = dir.filePath(QStringLiteral("badshape.json"));
    {
        QFile f(badShapePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version": 1, "rules": "nope"})");
    }
    NotificationRulesModel badShapeModel;
    badShapeModel.setStateFilePath(badShapePath);
    QVERIFY(!badShapeModel.load());
    QCOMPARE(badShapeModel.rowCount(), 0);

    // 3. Oversized file (> 64 KiB).
    const QString hugePath = dir.filePath(QStringLiteral("huge.json"));
    {
        QFile f(hugePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(NotificationRulesModel::kMaxStateBytes + 128, ' '));
    }
    NotificationRulesModel hugeModel;
    hugeModel.setStateFilePath(hugePath);
    QVERIFY(!hugeModel.load());
    QCOMPARE(hugeModel.rowCount(), 0);

    // 4. Directory path (non-regular file).
    NotificationRulesModel dirModel;
    dirModel.setStateFilePath(dir.path());
    QVERIFY(!dirModel.load());
    QCOMPARE(dirModel.rowCount(), 0);

    // 5. Symlink path.
    const QString realPath = dir.filePath(QStringLiteral("real.json"));
    {
        QFile f(realPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version": 1, "rules": [{"appId": "a"}]})");
    }
    const QString linkPath = dir.filePath(QStringLiteral("link.json"));
    QVERIFY(QFile::link(realPath, linkPath));
    NotificationRulesModel linkModel;
    linkModel.setStateFilePath(linkPath);
    QVERIFY(!linkModel.load());
    QCOMPARE(linkModel.rowCount(), 0);

    // 6. Dangling symlink path is rejected rather than treated as missing.
    const QString danglingPath = dir.filePath(QStringLiteral("dangling.json"));
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("nonexistent-target.json")), danglingPath));
    NotificationRulesModel danglingModel;
    danglingModel.setStateFilePath(danglingPath);
    QVERIFY(!danglingModel.load());
    QCOMPARE(danglingModel.rowCount(), 0);
}

void TestNotificationRules::saveRejectsSymlinkAndOversizedPayload()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString targetPath = dir.filePath(QStringLiteral("target.json"));
    const QByteArray sentinel = QByteArrayLiteral("sentinel-content");
    {
        QFile f(targetPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(sentinel);
    }
    const QString linkPath = dir.filePath(QStringLiteral("rules-link.json"));
    QVERIFY(QFile::link(targetPath, linkPath));

    NotificationRulesModel model;
    model.setStateFilePath(linkPath);
    QVERIFY(model.addRule(QStringLiteral("chat"), QStringLiteral("Chat"), true, -1));
    QVERIFY(!model.save());

    // Symlink target must remain untouched.
    QFile check(targetPath);
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), sentinel);

    // Serialized payload exceeding kMaxStateBytes is rejected before writing.
    const QString hugeOutPath = dir.filePath(QStringLiteral("huge-out.json"));
    NotificationRulesModel hugeModel;
    hugeModel.setStateFilePath(hugeOutPath);
    const QString longPrefix(110, QLatin1Char('a'));
    for (int i = 0; i < NotificationRulesModel::kMaxRules; ++i) {
        const QString id = longPrefix + QString::number(i);
        QVERIFY(hugeModel.addRule(id, id, true, 5000));
    }
    QVERIFY(!hugeModel.save());
}

void TestNotificationRules::loadEmitsCountChangedOnlyWhenCountChanges()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));

    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(model.addRule(QStringLiteral("alpha"), QStringLiteral("Alpha"), false, -1));

    QSignalSpy countSpy(&model, &NotificationRulesModel::countChanged);
    QSignalSpy rulesSpy(&model, &NotificationRulesModel::rulesChanged);
    QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);

    // Reloading identical contents skips reset and both signals.
    QVERIFY(model.load());
    QCOMPARE(resetSpy.count(), 0);
    QCOMPARE(countSpy.count(), 0);
    QCOMPARE(rulesSpy.count(), 0);

    // Overwriting with one modified rule (same count) emits rulesChanged, not countChanged.
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(
            R"({"version": 1, "rules": [{"appId": "alpha", "appName": "Alpha", "suppress": true, "timeout": 3000}]})");
    }
    QVERIFY(model.load());
    QCOMPARE(resetSpy.count(), 1);
    QCOMPARE(countSpy.count(), 0);
    QCOMPARE(rulesSpy.count(), 1);
    QCOMPARE(model.ruleFor(QStringLiteral("alpha")).value(QStringLiteral("suppress")).toBool(), true);
}

void TestNotificationRules::nameLengthsAndRecentScanAreBounded()
{
    NotificationRulesModel model;
    const QString longId(NotificationRulesModel::kMaxNameLength + 40, QLatin1Char('x'));
    const QString longName(NotificationRulesModel::kMaxNameLength + 40, QLatin1Char('y'));
    QVERIFY(model.addRule(longId, longName));
    const QString storedId = model.index(0, 0).data(NotificationRulesModel::AppIdRole).toString();
    const QString storedName = model.index(0, 0).data(NotificationRulesModel::AppNameRole).toString();
    QCOMPARE(storedId.size(), NotificationRulesModel::kMaxNameLength);
    QCOMPARE(storedName.size(), NotificationRulesModel::kMaxNameLength);

    // recentAppsFromModel caps scanned rows at kMaxScannedRecentRows.
    QList<QVariantMap> manyRows;
    const int totalRows = NotificationRulesModel::kMaxScannedRecentRows + 25;
    manyRows.reserve(totalRows);
    for (int i = 0; i < totalRows; ++i) {
        manyRows.append({{QStringLiteral("desktopEntry"), QStringLiteral("app-%1").arg(i)},
                         {QStringLiteral("appName"), QStringLiteral("App %1").arg(i)}});
    }
    StubHistoryModel bigHistory(std::move(manyRows));
    const QVariantList recent = model.recentAppsFromModel(&bigHistory);
    QCOMPARE(recent.size(), NotificationRulesModel::kMaxScannedRecentRows);
}

void TestNotificationRules::recentAppsDeduplicatesAndExcludesExistingRules()
{
    NotificationRulesModel model;
    QVERIFY(model.addRule(QStringLiteral("discord"), QStringLiteral("Discord"), true, -1));

    StubHistoryModel history({
        {{QStringLiteral("desktopEntry"), QStringLiteral("discord.desktop")},
         {QStringLiteral("appName"), QStringLiteral("Discord")}},
        {{QStringLiteral("desktopEntry"), QStringLiteral("firefox")},
         {QStringLiteral("appName"), QStringLiteral("Firefox")},
         {QStringLiteral("appIcon"), QStringLiteral("org.mozilla.firefox")}},
        {{QStringLiteral("desktopEntry"), QStringLiteral("FIREFOX.desktop")},
         {QStringLiteral("appName"), QStringLiteral("Firefox")}},
        {{QStringLiteral("appKey"), QStringLiteral("org.gnome.Music")},
         {QStringLiteral("appName"), QStringLiteral("Music")}},
    });

    const QVariantList recent = model.recentAppsFromModel(&history);
    QCOMPARE(recent.size(), 2);
    QCOMPARE(recent.at(0).toMap().value(QStringLiteral("appId")).toString(), QStringLiteral("firefox"));
    QCOMPARE(recent.at(0).toMap().value(QStringLiteral("app")).toString(), QStringLiteral("Firefox"));
    // Non-symbolic freedesktop icon names fall back to the inferred symbolic glyph.
    QCOMPARE(recent.at(0).toMap().value(QStringLiteral("icon")).toString(), QStringLiteral("globe"));
    QCOMPARE(recent.at(1).toMap().value(QStringLiteral("appId")).toString(), QStringLiteral("org.gnome.Music"));
    QCOMPARE(recent.at(1).toMap().value(QStringLiteral("app")).toString(), QStringLiteral("Music"));

    // Non-model QObject and nullptr return empty cleanly.
    QObject plainObject;
    QVERIFY(model.recentAppsFromModel(&plainObject).isEmpty());
    QVERIFY(model.recentAppsFromModel(nullptr).isEmpty());
}

void TestNotificationRules::theToneFollowsTheKindOfTheApp_data()
{
    QTest::addColumn<QVariantMap>("toast");
    QTest::addColumn<QString>("tone");
    const auto row = [](const char* tag, const QString& appKey, const QString& appName, const QString& tone) {
        QTest::newRow(tag) << QVariantMap{{QStringLiteral("appKey"), appKey}, {QStringLiteral("appName"), appName}}
                           << tone;
    };
    row("chat by id", QStringLiteral("discord"), QStringLiteral("Discord"), QStringLiteral("purple"));
    row("chat by name", QStringLiteral("org.example.App"), QStringLiteral("Messages"), QStringLiteral("purple"));
    row("music", QStringLiteral("org.gnome.Music"), QStringLiteral("Music"), QStringLiteral("purple"));
    row("screenshot", QStringLiteral("Screenshot"), QStringLiteral("Screenshot"), QStringLiteral("blue"));
    row("terminal", QStringLiteral("kitty"), QStringLiteral("kitty"), QStringLiteral("blue"));
    row("calendar", QStringLiteral("org.gnome.Calendar"), QStringLiteral("Calendar"), QStringLiteral("green"));
    row("disk", QStringLiteral("org.example.Backup"), QStringLiteral("Backup"), QStringLiteral("amber"));
    QTest::newRow("no app") << QVariantMap{{QStringLiteral("summary"), QStringLiteral("Hello")}} << QString();
}

// The list of notifications and the page of the rules show one app in one tone.
void TestNotificationRules::theToneFollowsTheKindOfTheApp()
{
    QFETCH(QVariantMap, toast);
    QFETCH(QString, tone);

    NotificationRulesModel model;
    QCOMPARE(model.toneFor(toast), tone);

    const QVariantList recent = model.recentAppsFromEntries({toast});
    QCOMPARE(recent.size(), tone.isEmpty() ? 0 : 1);
    if (recent.isEmpty())
        return;
    const QVariantMap app = recent.first().toMap();
    QCOMPARE(app.value(QStringLiteral("tone")).toString(), tone);
    QVERIFY(model.addRule(app.value(QStringLiteral("appId")).toString(), app.value(QStringLiteral("app")).toString()));
    QCOMPARE(model.index(0, 0).data(NotificationRulesModel::ToneRole).toString(), tone);
}

// An older file keeps a tone, which the kind of the app replaces.
void TestNotificationRules::aStoredToneIsIgnored()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"version":1,"rules":[{"appId":"org.example.App","appName":"Messages","tone":"green"}]})");
    file.close();

    NotificationRulesModel model;
    model.setStateFilePath(path);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.index(0, 0).data(NotificationRulesModel::ToneRole).toString(), QStringLiteral("purple"));
    QCOMPARE(model.rules().first().toMap().value(QStringLiteral("tone")).toString(), QStringLiteral("purple"));
    QCOMPARE(model.toneFor({{QStringLiteral("desktopEntry"), QStringLiteral("org.example.App")}}),
             QStringLiteral("purple"));
}

void TestNotificationRules::destroyInsideSignalSlotIsSafe()
{
    {
        auto model = std::make_unique<NotificationRulesModel>();
        QObject::connect(model.get(), &NotificationRulesModel::countChanged, model.get(), [&model]() {
            model.reset();
        });
        QVERIFY(model->addRule(QStringLiteral("transient-app"), QStringLiteral("Transient")));
        QVERIFY(model == nullptr);
    }

    {
        auto model = std::make_unique<NotificationRulesModel>();
        QObject::connect(model.get(), &QAbstractItemModel::rowsInserted, model.get(), [&model]() {
            model.reset();
        });
        QVERIFY(model->addRule(QStringLiteral("rows-inserted-app"), QStringLiteral("Rows Inserted")));
        QVERIFY(model == nullptr);
    }

    {
        auto model = std::make_unique<NotificationRulesModel>();
        QVERIFY(model->addRule(QStringLiteral("reset-app"), QStringLiteral("Reset App")));
        QObject::connect(model.get(), &QAbstractItemModel::modelReset, model.get(), [&model]() {
            model.reset();
        });
        model->clear();
        QVERIFY(model == nullptr);
    }
}

void TestNotificationRules::aSavedRuleIsInTheFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy added(&model, &NotificationRulesModel::ruleAdded);
    QSignalSpy changed(&model, &NotificationRulesModel::ruleChanged);
    QSignalSpy removed(&model, &NotificationRulesModel::ruleRemoved);
    const auto isInTheFile = [&] {
        NotificationRulesModel reader;
        reader.setStateFilePath(path);
        return reader.rules() == model.rules();
    };
    QVERIFY(model.saveRule(QStringLiteral("org.example.App"), true));
    QCOMPARE(added.count(), 1);
    QVERIFY(isInTheFile());
    QVERIFY(model.saveRule(QStringLiteral("ORG.example.app.desktop"), false, 4000));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.ruleFor(QStringLiteral("org.example.App")).value(QStringLiteral("timeout")).toInt(), 4000);
    QVERIFY(isInTheFile());
    // The same rule again gives no signal.
    QVERIFY(model.saveRule(QStringLiteral("org.example.App"), false, 4000));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(model.saveRemoval(QStringLiteral("other")).error(), NotificationRulesModel::SaveError::NoRule);
    QCOMPARE(model.saveRule(QStringLiteral(" "), true).error(), NotificationRulesModel::SaveError::NoRule);
    QVERIFY(model.saveRemoval(QStringLiteral("org.example.App")));
    QCOMPARE(removed.count(), 1);
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(isInTheFile());

    for (int i = 0; i < NotificationRulesModel::kMaxRules; ++i)
        QVERIFY(model.addRule(QStringLiteral("app%1").arg(i)));
    QCOMPARE(model.saveRule(QStringLiteral("one more"), true).error(), NotificationRulesModel::SaveError::TooManyRules);
    QVERIFY(model.saveRule(QStringLiteral("app7"), true));
}

void TestNotificationRules::aRuleThatIsNotSavedChangesNothing_data()
{
    QTest::addColumn<QString>("fault");
    for (const char* fault : {"no path", "link", "faulty", "folder in place of the file", "no place for the folder"})
        QTest::newRow(fault) << QString::fromLatin1(fault);
}

void TestNotificationRules::aRuleThatIsNotSavedChangesNothing()
{
    QFETCH(QString, fault);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("sub/rules.json"));
    NotificationRulesModel model;
    if (fault != QLatin1String("no path"))
        model.setStateFilePath(path);
    QVERIFY(model.addRule(QStringLiteral("a"), QStringLiteral("A"), false, 3000));
    if (fault == QLatin1String("link")) {
        QVERIFY(QFile::rename(path, dir.filePath(QStringLiteral("real.json"))));
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("real.json")), path));
    } else if (fault == QLatin1String("faulty")) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"rules\": [");
    } else if (fault == QLatin1String("folder in place of the file")) {
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkpath(path));
    } else if (fault == QLatin1String("no place for the folder")) {
        // A file has the name of the folder. The rules file is thus missing.
        QVERIFY(QDir(dir.filePath(QStringLiteral("sub"))).removeRecursively());
        QFile file(dir.filePath(QStringLiteral("sub")));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    const QVariantList before = model.rules();
    QCOMPARE(before.size(), 1);
    QSignalSpy changed(&model, &NotificationRulesModel::rulesChanged);
    const auto error = fault == QLatin1String("faulty") ? NotificationRulesModel::SaveError::FaultyFile
                                                        : NotificationRulesModel::SaveError::NotSaved;
    const auto errorOf = [](const auto& result) {
        return result ? std::optional<NotificationRulesModel::SaveError>() : result.error();
    };
    QVERIFY(errorOf(model.saveRule(QStringLiteral("a"), true)) == error);
    QVERIFY(errorOf(model.saveRule(QStringLiteral("b"), true)) == error);
    QVERIFY(errorOf(model.saveRemoval(QStringLiteral("a"))) == error);
    QCOMPARE(model.rules(), before);
    QCOMPARE(changed.count(), 0);
}

// The rules in a file with a mistake are not in memory, so a change in the
// panel must not write its rules over them.
void TestNotificationRules::thePanelDoesNotReplaceAFaultyFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QByteArray faulty = QByteArrayLiteral(R"({"version": 1, "rules": [{"appId": "a"} {"appId": "b"}]})");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(faulty);
    file.close();
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(model.addRule(QStringLiteral("c")));
    QVERIFY(model.hasRule(QStringLiteral("c")));
    QVERIFY(!model.save());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), faulty);
}

// The user repairs or edits the file while the program runs. The next change
// starts from the file.
void TestNotificationRules::aChangeKeepsWhatTheUserEdited()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const auto edit = [&path](const QByteArray& rules) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write("{\"version\": 1, \"rules\": " + rules + "}") > 0;
    };
    const auto ids = [](const NotificationRulesModel& model) {
        QStringList ids;
        for (const QVariant& rule : model.rules())
            ids.append(rule.toMap().value(QStringLiteral("appId")).toString());
        return ids.join(u' ');
    };
    QVERIFY(edit(R"([{"appId": "a"} {"appId": "b"}])"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(!model.saveRule(QStringLiteral("c"), true));
    QVERIFY(edit(R"([{"appId": "a"}, {"appId": "b"}])"));
    QVERIFY(model.saveRule(QStringLiteral("c"), true));
    QCOMPARE(ids(model), QStringLiteral("c a b"));
    // The functions of the panel too.
    QVERIFY(edit(R"([{"appId": "d"}, {"appId": "a", "suppress": true}])"));
    QVERIFY(model.setTimeout(QStringLiteral("a"), 5000));
    QCOMPARE(ids(model), QStringLiteral("d a"));
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool(), true);
    NotificationRulesModel reader;
    reader.setStateFilePath(path);
    QCOMPARE(reader.rules(), model.rules());
    // save() does not write old rules over an edit.
    QVERIFY(edit(R"([{"appId": "d"}, {"appId": "a"}, {"appId": "e"}])"));
    QVERIFY(!model.save());
    reader.loadIfChanged();
    QCOMPARE(ids(reader), QStringLiteral("d a e"));
    QVERIFY(model.saveRemoval(QStringLiteral("e")));
    // A file with a new mistake stays, and so do the rules in memory.
    QVERIFY(edit("["));
    QVERIFY(!model.saveRemoval(QStringLiteral("d")));
    QCOMPARE(ids(model), QStringLiteral("d a"));
    // An empty file is a mistake too. It stays, and so do the rules in memory.
    QFile emptied(path);
    QVERIFY(emptied.open(QIODevice::WriteOnly));
    emptied.close();
    const QVariantList inUse = model.rules();
    QVERIFY(!model.saveRule(QStringLiteral("a"), true, 6000));
    QCOMPARE(model.rules(), inUse);
    QCOMPARE(QFileInfo(path).size(), 0);
    // A file that is gone comes back with the rules in memory.
    QVERIFY(QFile::remove(path));
    QVERIFY(model.saveRemoval(QStringLiteral("d")));
    QCOMPARE(ids(model), QStringLiteral("a"));
    QVERIFY(QFile::exists(path));
    // An ID that is too long is cut in the same way each time.
    const QString longId(NotificationRulesModel::kMaxNameLength + 20, u'x');
    QVERIFY(model.saveRule(longId, true));
    QVERIFY(model.saveRemoval(longId));
    QCOMPARE(ids(model), QStringLiteral("a"));
}

void TestNotificationRules::aMistakeInOneRuleKeepsTheFile_data()
{
    QTest::addColumn<QByteArray>("rules");
    QTest::addColumn<bool>("isSaved");
    QTest::newRow("name of the key") << QByteArrayLiteral(R"([{"appID": "slack", "suppress": true}, {"appId": "a"}])")
                                     << false;
    QTest::newRow("no object") << QByteArrayLiteral(R"(["slack", {"appId": "a"}])") << false;
    QTest::newRow("suppress") << QByteArrayLiteral(R"([{"appId": "a", "suppress": "true"}])") << false;
    QTest::newRow("timeout") << QByteArrayLiteral(R"([{"appId": "a", "timeout": "5000"}])") << false;
    QByteArray many = QByteArrayLiteral(R"([{"appId": "a"})");
    for (int i = 0; i < NotificationRulesModel::kMaxRules; ++i)
        many += QByteArrayLiteral(R"(, {"appId": "app)") + QByteArray::number(i) + QByteArrayLiteral(R"("})");
    QTest::newRow("too many") << many + "]" << false;
    QTest::newRow("misspelled key") << QByteArrayLiteral(R"([{"appId": "a", "supress": true}])") << false;
    QTest::newRow("misspelled time") << QByteArrayLiteral(R"([{"appId": "a", "timeOut": 5000}])") << false;
    QTest::newRow("timeout with a fraction") << QByteArrayLiteral(R"([{"appId": "a", "timeout": 2500.5}])") << false;
    QTest::newRow("timeout too large") << QByteArrayLiteral(R"([{"appId": "a", "timeout": 7200000}])") << false;
    QTest::newRow("timeout larger than an int")
        << QByteArrayLiteral(R"([{"appId": "a", "timeout": 3000000000}])") << false;
    QTest::newRow("name that is no text") << QByteArrayLiteral(R"([{"appId": "a", "appName": 5}])") << false;
    QTest::newRow("icon that is no text") << QByteArrayLiteral(R"([{"appId": "a", "icon": 5}])") << false;
    QTest::newRow("icon of another version") << QByteArrayLiteral(R"([{"appId": "a", "icon": "comet"}])") << true;
    QTest::newRow("negative timeout") << QByteArrayLiteral(R"([{"appId": "a", "timeout": -5}])") << true;
    QTest::newRow("empty name and spaces")
        << QByteArrayLiteral(R"([{"appId": "a", "appName": " ", "icon": ""}])") << true;
    QTest::newRow("name that is too long")
        << "[{\"appId\": \"a\", \"appName\": \"" + QByteArray(NotificationRulesModel::kMaxNameLength + 1, 'x') + "\"}]"
        << false;
    const QByteArray full(NotificationRulesModel::kMaxNameLength, 'x');
    QTest::newRow("IDs that are the same after the cut")
        << "[{\"appId\": \"a\"}, {\"appId\": \"" + full + "\"}, {\"appId\": \"" + full + "y\"}]" << false;
    QByteArray repeated = QByteArrayLiteral(R"([{"appId": "a"})");
    for (int i = 1; i < NotificationRulesModel::kMaxRules; ++i)
        repeated += QByteArrayLiteral(R"(, {"appId": "app)") + QByteArray::number(i) + QByteArrayLiteral(R"("})");
    QTest::newRow("a second rule after the last one") << repeated + R"(, {"appId": "a"}])" << true;
    QTest::newRow("two rules in one object")
        << QByteArrayLiteral(R"([{"appId": "slack", "suppress": true, "appId": "a", "timeout": 5000}])") << false;
    QTest::newRow("two lists of rules") << QByteArrayLiteral(R"([{"appId": "b"}], "rules": [{"appId": "a"}])") << false;
    QTest::newRow("a name with a colon and a quotation mark")
        << QByteArrayLiteral(R"([{"appId": "a", "appName": "x: \"y\": z\\"}])") << true;
    QByteArray large = QByteArrayLiteral(R"([{"appId": "a"})");
    for (int i = 100; i < 310; ++i)
        large += "," + QByteArrayLiteral(R"({"appId": ")") + QByteArray(80, 'x') + QByteArray::number(i) + "\"}";
    QTest::newRow("many long names") << large + "]" << true;
    QTest::newRow("another key beside the rules") << QByteArrayLiteral(R"([{"appId": "a"}], "mine": 1)") << false;
    QTest::newRow("a newer version") << QByteArrayLiteral(R"([{"appId": "a"}], "version": 2)") << false;
    QTest::newRow("an older file with a tone") << QByteArrayLiteral(R"([{"appId": "a", "tone": "green"}])") << true;
    QTest::newRow("two rules of one app") << QByteArrayLiteral(R"([{"appId": "a"}, {"appId": "A"}])") << true;
    QTest::newRow("two rules of one app with other values")
        << QByteArrayLiteral(R"([{"appId": "a"}, {"appId": "A", "suppress": true, "timeout": 5000}])") << false;
    QTest::newRow("two rules of one app with other names")
        << QByteArrayLiteral(R"([{"appId": "a"}, {"appId": "A", "appName": "Work chat"}])") << false;
    QTest::newRow("two rules of one app with other icons")
        << QByteArrayLiteral(R"([{"appId": "a"}, {"appId": "A", "icon": "comet"}])") << false;
    QTest::newRow("two rules of one app with the same name and icon") << QByteArrayLiteral(
        R"([{"appId": "a", "appName": "Chat", "icon": "comet"}, {"appId": "A", "appName": "Chat", "icon": "comet"}])")
                                                                      << true;
    QTest::newRow("a second rule with a key that is not known")
        << QByteArrayLiteral(R"([{"appId": "a"}, {"appId": "a", "supress": true}])") << false;
}

// The rules that can be read count, but no save drops the others.
void TestNotificationRules::aMistakeInOneRuleKeepsTheFile()
{
    QFETCH(QByteArray, rules);
    QFETCH(bool, isSaved);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QByteArray text = "{\"rules\": " + rules + "}";
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
    file.close();
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(model.hasRule(QStringLiteral("a")));
    const QVariantMap before = model.ruleFor(QStringLiteral("a"));
    QCOMPARE(model.saveRule(QStringLiteral("a"), true, 4000).has_value(), isSaved);
    const QVariantMap after = model.ruleFor(QStringLiteral("a"));
    if (isSaved)
        QCOMPARE(after.value(QStringLiteral("timeout")).toInt(), 4000);
    else
        QCOMPARE(after, before);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll() == text, !isSaved);
}

void TestNotificationRules::anIconOfAnotherVersionStaysInTheFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"rules": [{"appId": "a", "icon": "comet"}, {"appId": "b", "icon": "clock"}]})");
    file.close();
    NotificationRulesModel model;
    model.setStateFilePath(path);
    const QString shown = model.ruleFor(QStringLiteral("a")).value(QStringLiteral("icon")).toString();
    QCOMPARE(shown, NotificationRulesModel::inferIcon(QStringLiteral("a"), QStringLiteral("a")));
    QVERIFY(model.saveRule(QStringLiteral("a"), true, 4000).has_value());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonArray saved = QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("rules")).toArray();
    QCOMPARE(saved.at(0).toObject().value(QLatin1String("icon")).toString(), QStringLiteral("comet"));
    QCOMPARE(saved.at(1).toObject().value(QLatin1String("icon")).toString(), QStringLiteral("clock"));
    file.close();

    // Another icon that this version does not know shows no change. The next
    // save keeps the new one.
    QSignalSpy changes(&model, &NotificationRulesModel::rulesChanged);
    QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"rules": [{"appId": "a", "icon": "nova", "suppress": true, "timeout": 4000},
                             {"appId": "b", "icon": "clock"}]})");
    file.close();
    model.loadIfChanged();
    QCOMPARE(changes.count(), 0);
    QCOMPARE(resets.count(), 0);
    QVERIFY(model.saveRule(QStringLiteral("a"), true, 5000).has_value());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains("nova"));
}

// An empty file is a mistake like any other: a save neither replaces it nor
// changes the rules in use. A removed file is a new start.
void TestNotificationRules::anEmptyFileIsNotReplaced()
{
    for (const QByteArray& blank : {QByteArray(), QByteArrayLiteral(" \n")}) {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("rules.json"));
        const auto write = [&path](const QByteArray& text) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
        };
        const auto read = [&path] {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("cannot open");
        };
        NotificationRulesModel running;
        running.setStateFilePath(path);
        QVERIFY(running.saveRule(QStringLiteral("a"), true));
        QVERIFY(write(blank));
        const auto refused = running.saveRule(QStringLiteral("b"), true);
        QVERIFY(!refused);
        QCOMPARE(refused.error(), NotificationRulesModel::SaveError::FaultyFile);
        QCOMPARE(running.rules().size(), 1);

        NotificationRulesModel started;
        started.setStateFilePath(path);
        QCOMPARE(started.fileMistakes().size(), 1);
        QCOMPARE(started.fileMistakes().constFirst().reason, QStringLiteral("the file is empty"));
        QVERIFY(!started.saveRule(QStringLiteral("b"), true));
        QCOMPARE(read(), blank);
        // The user corrects the file, and the next save keeps the rules in it.
        QVERIFY(write(R"({"rules": [{"appId": "c"}]})"));
        QVERIFY(started.saveRule(QStringLiteral("b"), true));
        QCOMPARE(started.rules().size(), 2);
        QVERIFY(read().contains("\"c\""));

        QVERIFY(write(blank));
        QVERIFY(!started.saveRule(QStringLiteral("d"), true));
        QVERIFY(QFile::remove(path));
        QVERIFY(started.saveRule(QStringLiteral("b"), true));
        QVERIFY(read().contains("\"b\""));
    }
}

void TestNotificationRules::aRefusalNamesAFaultyFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"rules": [{"appId": "a", "supress": true}]})");
    file.close();
    NotificationRulesModel model;
    model.setStateFilePath(path);
    const auto refused = model.saveRule(QStringLiteral("a"), true);
    QVERIFY(!refused);
    QCOMPARE(refused.error(), NotificationRulesModel::SaveError::FaultyFile);
    const auto kept = model.saveRemoval(QStringLiteral("a"));
    QVERIFY(!kept);
    QCOMPARE(kept.error(), NotificationRulesModel::SaveError::FaultyFile);
}

void TestNotificationRules::theNextCallSavesAChangeThatWasNotSaved()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // A file in the place of the folder makes each save fail.
    const QString folder = dir.filePath(QStringLiteral("folder"));
    QFile block(folder);
    QVERIFY(block.open(QIODevice::WriteOnly));
    block.close();
    const QString path = folder + QStringLiteral("/rules.json");
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(model.addRule(QStringLiteral("a"), {}, true));
    const auto refused = model.saveRule(QStringLiteral("a"), false);
    QVERIFY(!refused);
    QCOMPARE(refused.error(), NotificationRulesModel::SaveError::NotSaved);
    QVERIFY(block.remove());
    QVERIFY(model.setSuppress(QStringLiteral("a"), true));
    QVERIFY(QFileInfo::exists(path));
}

void TestNotificationRules::theNextCallSavesARemovalThatWasNotSaved_data()
{
    QTest::addColumn<QString>("call");
    for (const char* call : {"clear", "removeRule", "saveRemoval", "addRule", "setSuppress", "setTimeout", "updateRule",
                             "saveRule with no ID", "saveRule with too many rules"})
        QTest::newRow(call) << QString::fromLatin1(call);
}

void TestNotificationRules::theNextCallSavesARemovalThatWasNotSaved()
{
    QFETCH(QString, call);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath(QStringLiteral("folder"));
    const QString path = folder + QStringLiteral("/rules.json");
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QVERIFY(model.addRule(QStringLiteral("a")));
    QVERIFY(model.addRule(QStringLiteral("b")));
    if (call == QLatin1String("saveRule with too many rules")) {
        for (int i = model.rowCount(); i < NotificationRulesModel::kMaxRules; ++i)
            QVERIFY(model.addRule(QStringLiteral("app%1").arg(i)));
    }
    // A file in the place of the folder makes the save fail. Then the folder
    // comes back with its old rules.
    const QString aside = dir.filePath(QStringLiteral("aside"));
    QVERIFY(QDir().rename(folder, aside));
    QFile block(folder);
    QVERIFY(block.open(QIODevice::WriteOnly));
    block.close();
    const QString a = QStringLiteral("a");
    if (call == QLatin1String("clear"))
        model.clear();
    else
        QVERIFY(model.removeRule(a));
    if (call == QLatin1String("saveRule with too many rules"))
        QVERIFY(model.addRule(QStringLiteral("one more")));
    using SaveError = NotificationRulesModel::SaveError;
    if (call == QLatin1String("saveRemoval"))
        QCOMPARE(model.saveRemoval(a).error(), SaveError::NotSaved);
    QVERIFY(block.remove());
    QVERIFY(QDir().rename(aside, folder));

    if (call == QLatin1String("clear"))
        model.clear();
    else if (call == QLatin1String("removeRule"))
        QVERIFY(!model.removeRule(a));
    else if (call == QLatin1String("saveRemoval"))
        QCOMPARE(model.saveRemoval(a).error(), SaveError::NoRule);
    else if (call == QLatin1String("setSuppress"))
        QVERIFY(!model.setSuppress(a, true));
    else if (call == QLatin1String("setTimeout"))
        QVERIFY(!model.setTimeout(a, 4000));
    else if (call == QLatin1String("updateRule"))
        QVERIFY(!model.updateRule(a, true, 4000));
    else if (call == QLatin1String("saveRule with no ID"))
        QCOMPARE(model.saveRule(QStringLiteral(" "), true).error(), SaveError::NoRule);
    else if (call == QLatin1String("saveRule with too many rules"))
        QCOMPARE(model.saveRule(QStringLiteral("another"), true).error(), SaveError::TooManyRules);
    else
        QVERIFY(!model.addRule(QStringLiteral("b")));
    NotificationRulesModel next;
    next.setStateFilePath(path);
    QVERIFY(!next.hasRule(a));
}

namespace {

// Replaces the file as an editor does.
bool replaceFile(const QString& path, const QByteArray& text)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit();
}

QStringList messagesOf(const QSignalSpy& spy)
{
    QStringList messages;
    for (const auto& arguments : spy)
        messages.append(arguments.constFirst().toString());
    return messages;
}

// Longer than the wait before a message about a file that cannot be read.
constexpr int kAfterTheWait = PhosphorFsLoader::SettingsFileWatcher::DefaultMistakeDelayMs + 700;

} // namespace

void TestNotificationRules::theModelFollowsTheFile()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "timeout": 4000}]})"));
    QTRY_COMPARE(model.rowCount(), 1);
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("timeout")).toInt(), 4000);

    // A write of the model gives no second change.
    QSignalSpy changes(&model, &NotificationRulesModel::rulesChanged);
    QVERIFY(model.saveRule(QStringLiteral("b"), true).has_value());
    const auto ownChanges = changes.count();
    QTest::qWait(kAfterTheWait);
    QCOMPARE(changes.count(), ownChanges);
    QCOMPARE(mistakes.count(), 0);

    // Each faulty save gives one message, also with the same mistake, and the rules stay.
    for (int i = 1; i <= 2; ++i) {
        QVERIFY(replaceFile(path, "{\n\"rules\": [\n"));
        QTRY_COMPARE(mistakes.count(), i);
        QVERIFY(messagesOf(mistakes).constLast().startsWith(QLatin1String("rules.json, line ")));
        QVERIFY(messagesOf(mistakes).constLast().endsWith(QLatin1String(". Keeping the current settings.")));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.fileMistakes().size(), 1);
        QVERIFY(model.fileMistakes().constFirst().line > 0);
    }
    QVERIFY(replaceFile(path, R"({"rules": "none"})"));
    QTRY_COMPARE(mistakes.count(), 3);
    QCOMPARE(messagesOf(mistakes).constLast(),
             QStringLiteral("rules.json: rules must be a list. Keeping the current settings."));
    QCOMPARE(model.rowCount(), 2);

    // An empty file that gets its text soon after is not a mistake.
    QVERIFY(replaceFile(path, {}));
    QTest::qWait(200);
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "c"}]})"));
    QTRY_COMPARE(model.rowCount(), 1);
    QVERIFY(model.fileMistakes().isEmpty());

    QVERIFY(QFile::remove(path));
    QTRY_COMPARE(model.rowCount(), 0);
    QTest::qWait(kAfterTheWait);
    QCOMPARE(mistakes.count(), 3);
}

void TestNotificationRules::aWrongValueKeepsTheOneFromBefore()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": true, "timeout": 4000}]})"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    const QByteArray wrong = R"({"rules": [{"appId": "a", "suppress": "yes", "timeout": 5000}]})";
    QVERIFY(replaceFile(path, wrong));
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(messagesOf(mistakes).constLast(),
             QStringLiteral("rules.json: suppress of a must be true or false. Keeping the current value."));
    // The other change counts.
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool(), true);
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("timeout")).toInt(), 5000);
    // The same text again is another save.
    QVERIFY(replaceFile(path, wrong));
    QTRY_COMPARE(mistakes.count(), 2);

    const QByteArray several =
        R"({"rules": [{"appId": "a", "timeout": 3600001}, {"suppress": true}, {"appId": "b", "timeout": "1"}]})";
    QVERIFY(replaceFile(path, several));
    QTRY_COMPARE(mistakes.count(), 3);
    // Only the value of a is kept. The rule of b is new, and the other rule has no app.
    const QString all = messagesOf(mistakes).constLast();
    QVERIFY2(all.startsWith(QLatin1String("rules.json: timeout of a must be a whole number from -1 to 3600000")),
             qPrintable(all));
    QVERIFY2(all.contains(QLatin1String("2 more")) && all.endsWith(QLatin1String(" Keeping the current value.")),
             qPrintable(all));
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("timeout")).toInt(), 5000);
    QCOMPARE(model.ruleFor(QStringLiteral("b")).value(QStringLiteral("timeout")).toInt(), -1);
    QCOMPARE(model.fileMistakes().size(), 3);
    QCOMPARE(model.checkFile(), model.fileMistakes());

    // The name and the icon stay too, so the rule still has its app.
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "org.x.Mail", "appName": "Mail", "icon": "bell"}]})"));
    QTRY_COMPARE(model.rowCount(), 1);
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "org.x.Mail", "appName": 5, "icon": [], "timeout": 700}]})"));
    QTRY_COMPARE(mistakes.count(), 4);
    const QModelIndex mail = model.index(0);
    QCOMPARE(mail.data(NotificationRulesModel::AppNameRole).toString(), QStringLiteral("Mail"));
    QCOMPARE(mail.data(NotificationRulesModel::IconRole).toString(), QStringLiteral("bell"));
    QCOMPARE(mail.data(NotificationRulesModel::TimeoutRole).toInt(), 700);

    // The model does not write over a mistake of the user, also not over a
    // negative time with a fraction.
    const QByteArray fraction = R"({"rules": [{"appId": "a", "timeout": -1.5}]})";
    for (const QByteArray& text : {fraction, several}) {
        QVERIFY(replaceFile(path, text));
        QVERIFY(!model.saveRule(QStringLiteral("d"), true).has_value());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), text);
    }
}

void TestNotificationRules::theMessageTellsWhatHappens_data()
{
    QTest::addColumn<QByteArray>("rules");
    QTest::addColumn<QString>("message");
    // The file had a rule for a, and none for b.
    const auto add = [](const char* name, const char* rules, const char* message) {
        QTest::newRow(name) << QByteArray(rules) << QLatin1String("rules.json: ") + QLatin1String(message);
    };
    add("no app", R"({"appId": "a"}, {"suppress": true})", "rule 2 needs the ID of an app. Leaving it out.");
    add("an empty app", R"({"appId": " "})", "rule 1 needs the ID of an app. Leaving it out.");
    add("an app that is a number", R"({"appId": 5})", "rule 1 needs the ID of an app. Leaving it out.");
    add("no object", R"("a")", "rule 1 needs the ID of an app. Leaving it out.");
    add("two with no app", R"({}, {})", "rule 1 needs the ID of an app. Leaving it out. 1 more mistake.");
    add("no app and a value", R"({}, {"appId": "a", "suppress": "yes"})",
        "suppress of a must be true or false. 1 more mistake. Keeping the current value.");
    add("no app and two values", R"({}, {"appId": "a", "suppress": "yes", "timeout": "1"})",
        "suppress of a must be true or false. 2 more mistakes. Keeping the current values.");
    add("a value of a new rule and one of an older rule",
        R"({"appId": "b", "suppress": "yes"}, {"appId": "a", "timeout": "1"})",
        "timeout of a must be a whole number from -1 to 3600000. 1 more mistake. Keeping the current value.");
    add("no app and a value of a new rule", R"({}, {"appId": "b", "suppress": "yes"})",
        "suppress of b must be true or false. 1 more mistake. Using the default.");
    add("a value and no app", R"({"appId": "a", "suppress": "yes"}, {})",
        "suppress of a must be true or false. 1 more mistake. Keeping the current value.");
    add("a value", R"({"appId": "a", "suppress": "yes"})",
        "suppress of a must be true or false. Keeping the current value.");
    add("a value of a new rule", R"({"appId": "b", "suppress": "yes"})",
        "suppress of b must be true or false. Using the default.");
    add("two values of a new rule", R"({"appId": "b", "suppress": "yes", "timeout": "1"})",
        "suppress of b must be true or false. 1 more mistake. Using the defaults.");
    add("a value of a second rule", R"({"appId": "a", "suppress": true}, {"appId": "a", "suppress": "yes"})",
        "suppress of a must be true or false. Leaving it out.");
}

void TestNotificationRules::theMessageTellsWhatHappens()
{
    QFETCH(QByteArray, rules);
    QFETCH(QString, message);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": true}]})"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    const QByteArray text = R"({"rules": [)" + rules + "]}";
    QVERIFY(replaceFile(path, text));
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(messagesOf(mistakes).constLast(), message);
    // A save does not take the place of the mistake.
    QVERIFY(!model.saveRule(QStringLiteral("d"), true).has_value());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), text);
}

void TestNotificationRules::theMessageTellsWhichRulesCount_data()
{
    QTest::addColumn<QByteArray>("rules");
    QTest::addColumn<bool>("isEdit");
    QTest::addColumn<QString>("message");
    const auto add = [](const char* name, const QByteArray& rules, const QString& atTheStart,
                        const QString& afterAnEdit) {
        QTest::addRow("%s, at the start", name) << rules << false << atTheStart;
        QTest::addRow("%s, after an edit", name) << rules << true << afterAnEdit;
    };
    QByteArray many = R"({"appId": "a0"})";
    for (int i = 1; i <= NotificationRulesModel::kMaxRules; ++i)
        many += R"(, {"appId": "a)" + QByteArray::number(i) + R"("})";
    const QByteArray two = R"({"appId": "firefox", "suppress": true}, {"appId": "firefox"})";
    const QString tooMany = QStringLiteral("rules.json: there can be 256 rules at most. Leaving out the rest.");
    const QString repeated =
        QStringLiteral("rules.json: firefox has more than one rule, and only the first one counts.");
    const QString more = QStringLiteral(" 1 more mistake.");
    add("too many", many, tooMany, tooMany);
    add("too many and no app", many + ", {}", tooMany + more, tooMany + more);
    add("two for one app", two, repeated, repeated);
    add("two for one app and no app", two + ", {}", repeated + more, repeated + more);
    // The model had a rule for a0 before the edit.
    const QString value = QStringLiteral("rules.json: suppress of a0 must be true or false. 1 more mistake. ");
    const QString usesDefault = value + QLatin1String("Using the default.");
    const QString keeps = value + QLatin1String("Keeping the current value.");
    const QByteArray wrong = R"({"appId": "a0", "suppress": "yes"})";
    add("two for one app and a value", two + ", " + wrong, usesDefault, keeps);
    QByteArray manyWithValue = many;
    manyWithValue.replace(R"({"appId": "a0"})", wrong);
    add("a value and too many", manyWithValue, usesDefault, keeps);
}

void TestNotificationRules::theMessageTellsWhichRulesCount()
{
    QFETCH(QByteArray, rules);
    QFETCH(bool, isEdit);
    QFETCH(QString, message);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QByteArray text = R"({"rules": [)" + rules + "]}";
    QVERIFY(replaceFile(path, isEdit ? QByteArray(R"({"rules": [{"appId": "a0", "suppress": true}]})") : text));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    if (isEdit)
        QVERIFY(replaceFile(path, text));
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(messagesOf(mistakes).constFirst(), message);
}

// The model can read the file before the watch tells the change. The message is about that read.
void TestNotificationRules::theMessageTellsTheFirstRead()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QByteArray start = R"({"rules": [{"appId": "a", "suppress": true}, {}]})";
    const QByteArray wrong = R"({"rules": [{"appId": "a", "suppress": "yes"}]})";
    const QString kept = QStringLiteral("rules.json: suppress of a must be true or false. Keeping the current value.");
    {
        // A rule that is new in this text.
        QVERIFY(replaceFile(path, R"({"rules": []})"));
        NotificationRulesModel model;
        model.setStateFilePath(path);
        QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
        model.followFile();
        QVERIFY(replaceFile(path, wrong));
        model.loadIfChanged();
        QCOMPARE(model.rowCount(), 1);
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(messagesOf(mistakes).constLast(),
                 QStringLiteral("rules.json: suppress of a must be true or false. Using the default."));
    }
    {
        // The file has a mistake at the start and another one after the hold.
        QVERIFY(replaceFile(path, start));
        NotificationRulesModel model;
        model.setStateFilePath(path);
        QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
        model.setFileHeld(true);
        model.followFile();
        QVERIFY(replaceFile(path, wrong));
        model.setFileHeld(false);
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(messagesOf(mistakes).constLast(), kept);
        QVERIFY(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool());
    }
    {
        // Another file. The rules from before are those of the first one.
        const QString other = dir.filePath(QStringLiteral("other.json"));
        QVERIFY(replaceFile(other, R"({"rules": [{"appId": "a", "suppress": true}]})"));
        QVERIFY(replaceFile(path, wrong));
        NotificationRulesModel model;
        model.setStateFilePath(other);
        QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
        model.followFile();
        model.setStateFilePath(path);
        QTRY_COMPARE(mistakes.count(), 1);
        QCOMPARE(messagesOf(mistakes).constLast(), kept);
        QVERIFY(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool());
    }
}

// The rules panel works before the watch starts. The mistake in the file stops the save, and the change stays.
void TestNotificationRules::theMessageTellsAChangeThatIsNotSaved()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QByteArray wrong = R"({"rules": [{"appId": "a", "suppress": "yes"}]})";
    const QString reason = QStringLiteral("rules.json: suppress of a must be true or false. ");
    const auto messagesAfter = [&](const auto& change) {
        if (!replaceFile(path, wrong))
            return QStringList();
        NotificationRulesModel model;
        model.setStateFilePath(path);
        change(model);
        QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
        model.followFile();
        if (!QTest::qWaitFor([&mistakes] {
                return mistakes.count() == 1;
            }))
            return QStringList();
        // The user saves the same text again.
        if (!replaceFile(path, wrong) || !QTest::qWaitFor([&mistakes] {
                return mistakes.count() == 2;
            }))
            return QStringList();
        return messagesOf(mistakes);
    };
    const QString kept = reason + QLatin1String("Keeping the current value.");
    QCOMPARE(messagesAfter([](NotificationRulesModel& model) {
                 model.setSuppress(QStringLiteral("a"), true);
             }),
             QStringList({kept, kept}));
    // The other value is still the default.
    const QString usesDefault = reason + QLatin1String("Using the default.");
    QCOMPARE(messagesAfter([](NotificationRulesModel& model) {
                 model.setTimeout(QStringLiteral("a"), 900);
             }),
             QStringList({usesDefault, usesDefault}));
    const QString leftOut = reason + QLatin1String("Leaving it out.");
    QCOMPARE(messagesAfter([](NotificationRulesModel& model) {
                 model.removeRule(QStringLiteral("a"));
             }),
             QStringList({leftOut, leftOut}));
}

void TestNotificationRules::aHeldFileWaits()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.setFileHeld(true);
    model.followFile();
    QVERIFY(replaceFile(path, "{"));
    QTest::qWait(kAfterTheWait);
    QCOMPARE(mistakes.count(), 0);
    // A mistake that is gone at the end of the hold gives no message.
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a"}]})"));
    QTest::qWait(300);
    QCOMPARE(model.rowCount(), 0);
    model.setFileHeld(false);
    QTRY_COMPARE(model.rowCount(), 1);
    model.setFileHeld(true);
    QVERIFY(replaceFile(path, "{"));
    QTest::qWait(kAfterTheWait);
    QCOMPARE(mistakes.count(), 0);
    model.setFileHeld(false);
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(model.rowCount(), 1);
}

void TestNotificationRules::aMistakeAtTheStartIsTold()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const auto messageOf = [&path](const QByteArray& text) {
        if (!replaceFile(path, text))
            return QString();
        NotificationRulesModel model;
        model.setStateFilePath(path);
        QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
        model.followFile();
        QTest::qWait(kAfterTheWait);
        return messagesOf(mistakes).join(u'|');
    };
    QCOMPARE(messageOf(R"({"rules": [{"appId": "a", "suppress": 1}]})"),
             QStringLiteral("rules.json: suppress of a must be true or false. Using the default."));
    QCOMPARE(messageOf(R"({"rules": 1})"), QStringLiteral("rules.json: rules must be a list. Using the defaults."));
    QVERIFY(messageOf("{").endsWith(QLatin1String(". Using the defaults.")));
    QCOMPARE(messageOf(R"({"rules": [{"suppress": true}]})"),
             QStringLiteral("rules.json: rule 1 needs the ID of an app. Leaving it out."));
    QCOMPARE(messageOf(R"({"rules": [{"suppress": true}, {"appId": "a", "suppress": 1}]})"),
             QStringLiteral("rules.json: suppress of a must be true or false. 1 more mistake. Using the default."));

    // The rules from the start count, also when the first edit comes in a hold.
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": true}]})"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.setFileHeld(true);
    model.followFile();
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": "yes"}]})"));
    model.setFileHeld(false);
    QTRY_COMPARE(mistakes.count(), 1);
    QVERIFY(messagesOf(mistakes).constLast().endsWith(QLatin1String(" Keeping the current value.")));
    QVERIFY(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool());
}

void TestNotificationRules::aCorrectedFileHasNoMistake()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    QVERIFY(model.saveRule(QStringLiteral("a"), true).has_value());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray good = file.readAll();
    // The watch did not tell the write of the model yet.
    QVERIFY(replaceFile(path, "{"));
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(model.fileMistakes().size(), 1);
    QVERIFY(replaceFile(path, good));
    QTRY_VERIFY(model.fileMistakes().isEmpty());
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(mistakes.count(), 1);
}

void TestNotificationRules::aChangeThatIsNotSavedStays()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": "yes", "timeout": 500}]})"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    // The mistake in the file stops the save.
    QVERIFY(model.setTimeout(QStringLiteral("a"), 900));
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    QTRY_COMPARE(mistakes.count(), 1);
    QCOMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("timeout")).toInt(), 900);
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "timeout": 600}]})"));
    QTRY_COMPARE(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("timeout")).toInt(), 600);
}

void TestNotificationRules::aRemovedFaultyFileGivesNoRules()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": "yes", "timeout": 500}]})"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    QTRY_COMPARE(mistakes.count(), 1);
    QVERIFY(model.setTimeout(QStringLiteral("a"), 900));
    QVERIFY(replaceFile(path, "{"));
    QTRY_COMPARE(mistakes.count(), 2);
    QVERIFY(QFile::remove(path));
    QTRY_COMPARE(model.rowCount(), 0);
    QVERIFY(model.fileMistakes().isEmpty());
}

void TestNotificationRules::anEditAfterASaveIsTold()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    model.followFile();
    QVERIFY(model.saveRule(QStringLiteral("a"), true).has_value());
    // The model reads this text before the watch tells it.
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a", "suppress": "yes"}]})"));
    model.loadIfChanged();
    QTRY_COMPARE(mistakes.count(), 1);
    QVERIFY(model.ruleFor(QStringLiteral("a")).value(QStringLiteral("suppress")).toBool());
}

void TestNotificationRules::aNewPathIsFollowed()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("rules.json"));
    const QString other = dir.filePath(QStringLiteral("other.json"));
    NotificationRulesModel model;
    model.setStateFilePath(path);
    model.followFile();
    model.setStateFilePath(other);
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "a"}, {"appId": "b"}]})"));
    QVERIFY(replaceFile(other, R"({"rules": [{"appId": "c"}]})"));
    QTRY_COMPARE(model.rowCount(), 1);
    QTest::qWait(300);
    QVERIFY(model.hasRule(QStringLiteral("c")));

    // Without a path there is no file with a mistake, and the next path is followed again.
    QSignalSpy mistakes(&model, &NotificationRulesModel::fileMistake);
    QVERIFY(replaceFile(other, "{"));
    QTRY_COMPARE(mistakes.count(), 1);
    model.setStateFilePath(QString());
    QVERIFY(model.fileMistakes().isEmpty());
    model.setStateFilePath(path);
    QCOMPARE(model.rowCount(), 2);

    // A slot of a change that the watch tells can set another path.
    QVERIFY(replaceFile(other, R"({"rules": [{"appId": "d", "suppress": 1}]})"));
    connect(&model, &NotificationRulesModel::rulesChanged, &model, [&model, &other] {
        model.setStateFilePath(other);
    });
    QVERIFY(replaceFile(path, R"({"rules": [{"appId": "e"}]})"));
    QTRY_VERIFY(model.hasRule(QStringLiteral("d")));
    QTest::qWait(kAfterTheWait);
    QCOMPARE(mistakes.count(), 2);
}

QTEST_MAIN(TestNotificationRules)

#include "test_notificationrules.moc"
