// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellNotifications/NotificationRulesModel.h>

#include <QAbstractListModel>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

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

QTEST_MAIN(TestNotificationRules)

#include "test_notificationrules.moc"
