// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorFsLoader/SettingsFile.h>

#include <QAbstractListModel>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <expected>
#include <memory>
#include <optional>

namespace PhosphorFsLoader {
class SettingsFileWatcher;
}

namespace PhosphorShellNotifications {

// Per-application notification delivery rules (popup suppression and popup
// duration). Persists atomically as JSON and gives the rule of a
// notification through evaluate(), without coupling to any notification server.
class NotificationRulesModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString stateFilePath READ stateFilePath WRITE setStateFilePath NOTIFY stateFilePathChanged)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY rulesChanged)

public:
    enum Roles {
        AppIdRole = Qt::UserRole + 1,
        AppNameRole,
        IconRole,
        ToneRole,
        SuppressRole,
        TimeoutRole,
    };
    Q_ENUM(Roles)

    struct Rule
    {
        QString appId;
        QString appName;
        QString icon;
        bool suppress = false;
        int timeout = -1; // -1 = default expiry, 0 = stay until dismissed, >0 = milliseconds
        QString unknownIcon; // the icon of the file, when this version has no such icon

        bool operator==(const Rule&) const = default;
    };

    static constexpr qint64 kMaxStateBytes = 64 * 1024;
    static constexpr int kMaxRules = 256;
    static constexpr int kMaxNameLength = 128;
    static constexpr int kMaxScannedRecentRows = 512;
    static constexpr int kMaxTimeoutMs = 3600 * 1000;

    explicit NotificationRulesModel(QObject* parent = nullptr);
    ~NotificationRulesModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString stateFilePath() const;
    void setStateFilePath(const QString& path);

    [[nodiscard]] QVariantList rules() const;

    // Evaluates a toast/notification payload against the ruleset.
    // Returns `{ "suppress": bool, "timeout": int }` when a rule matches,
    // or an empty map when no rule applies.
    Q_INVOKABLE [[nodiscard]] QVariantMap evaluate(const QVariantMap& toast) const;

    // The tone of the sender of a notification, which is the tone of its rule
    // when it has one. Empty when the payload names no app. The kind of the app
    // gives the tone, and no file keeps it.
    Q_INVOKABLE [[nodiscard]] QString toneFor(const QVariantMap& toast) const;

    // CRUD operations keyed by canonical appId (case-insensitive, optional
    // trailing `.desktop` ignored).
    Q_INVOKABLE bool addRule(const QString& appId, const QString& appName = {}, bool suppress = false, int timeout = -1,
                             const QString& icon = {});
    Q_INVOKABLE bool setSuppress(const QString& appId, bool suppress);
    Q_INVOKABLE bool setTimeout(const QString& appId, int timeout);
    Q_INVOKABLE bool updateRule(const QString& appId, bool suppress, int timeout);
    Q_INVOKABLE bool removeRule(const QString& appId);
    Q_INVOKABLE [[nodiscard]] bool hasRule(const QString& appId) const;
    Q_INVOKABLE [[nodiscard]] QVariantMap ruleFor(const QString& appId) const;
    Q_INVOKABLE void clear();

    // The functions above keep a change in memory when the file cannot be
    // written, so it holds until the program ends or the file changes. The next
    // call tries the save again. The two below write the file first. When that
    // fails, they change nothing.
    enum class SaveError {
        TooManyRules,
        NoRule,
        // The file has a mistake, or something that a save would drop. The log
        // has its path.
        FaultyFile,
        // No file is set, or it was not written. The log has the reason.
        NotSaved,
    };
    // Adds the rule of @p appId, or changes the one that it has. A new rule has
    // the ID as its name.
    [[nodiscard]] std::expected<void, SaveError> saveRule(const QString& appId, bool suppress, int timeout = -1);
    [[nodiscard]] std::expected<void, SaveError> saveRemoval(const QString& appId);

    // Collects distinct recent apps from a notification history model or plain
    // entry list, excluding apps that already have a rule. Takes QObject* so
    // QML callers can pass any backend object without a JS TypeError.
    Q_INVOKABLE [[nodiscard]] QVariantList recentAppsFromModel(QObject* model) const;
    Q_INVOKABLE [[nodiscard]] QVariantList recentAppsFromEntries(const QVariantList& entries) const;

    Q_INVOKABLE bool load();
    // Loads the file when its text is not the one that this model read or wrote
    // last, so a change does not drop what the user edited there. Each function
    // that changes rules calls it first. A file that is missing, empty or
    // faulty changes no rule.
    Q_INVOKABLE void loadIfChanged();
    // Does not replace a file that changed since the last read, or a file with a mistake, also when only one entry has
    // it: the save would drop what the user wrote there. An empty file is a mistake too, and a missing one is a new
    // start.
    Q_INVOKABLE bool save();

    // Follows the edits of the user in the file from now on, with one
    // fileMistake() for each save with a mistake. Set the path first. A mistake
    // that is in the file now is told too, so connect to the signal before.
    //   - A file that cannot be read, or that has no list of rules, changes no
    //     rule.
    //   - A value that is not valid keeps the one that the rule of the app had,
    //     and the other changes count. A new rule gets the default.
    //   - A rule with no ID of an app is left out.
    //   - When the file goes away, the rules go too.
    void followFile();
    // While the file is held, for example because the session is locked, its
    // changes and their messages wait. Only a call of loadIfChanged(), and so
    // of a function that changes rules, takes the changes before that.
    void setFileHeld(bool held);
    // What is wrong in the file since the last read. Each one has the line, or 0.
    [[nodiscard]] QList<PhosphorFsLoader::SettingsFileMistake> fileMistakes() const;
    // What is wrong in the file now. It changes no rule.
    [[nodiscard]] QList<PhosphorFsLoader::SettingsFileMistake> checkFile() const;

    [[nodiscard]] static QString normalizeKey(const QString& raw);
    [[nodiscard]] static QString inferIcon(const QString& appId, const QString& appName);
    [[nodiscard]] static QString inferTone(const QString& appId, const QString& appName = {});

Q_SIGNALS:
    void countChanged();
    void stateFilePathChanged();
    void rulesChanged();
    void ruleAdded(const QString& appId);
    void ruleChanged(const QString& appId, bool suppress, int timeout);
    void ruleRemoved(const QString& appId);
    // A translated text for the user, with the name of the file and the reason.
    void fileMistake(const QString& message);

private:
    [[nodiscard]] int indexOfKey(const QString& normalizedKey) const;
    [[nodiscard]] int matchToast(const QVariantMap& toast) const;
    [[nodiscard]] static QVariantMap toVariantMap(const Rule& rule);
    [[nodiscard]] static int sanitizeTimeout(int timeout);
    [[nodiscard]] static Rule newRule(const QString& appId, const QString& appName, bool suppress, int timeout,
                                      const QString& icon);
    // The change in memory and its signals. Each calls @p persist, when it
    // has one, after the change and before the signals of this class.
    using Persist = void (NotificationRulesModel::*)();
    void insertRule(const Rule& rule, Persist persist);
    void replaceRule(int row, bool suppress, int timeout, Persist persist);
    void eraseRule(int row, Persist persist);
    void persistIfConfigured();
    // For a call that changes nothing: the change before can still wait for its
    // save.
    void saveAgain();
    // What the model does about a mistake.
    enum class Effect : unsigned char {
        // The value from before the change of the file stays.
        KeepsValue,
        // The rule is new, so there is no value from before.
        UsesDefault,
        LeavesRuleOut,
        // The rule does not count, because of the other rules in the list.
        IgnoresRule,
    };
    struct Fault
    {
        PhosphorFsLoader::SettingsFileMistake mistake;
        Effect effect = Effect::KeepsValue;
        // The app and the name of a wrong value.
        QString key = {};
        QLatin1String value = {};
    };
    struct Parsed
    {
        QList<Rule> rules;
        // False: a save of these rules drops something that the user wrote. A
        // second rule of the same app with the same values does not count.
        bool isComplete = true;
        // One for each value that is not valid, and for a rule that does not count.
        QList<Fault> faults;
    };
    // A value that is not valid is the one of the same app in @p before.
    [[nodiscard]] static Parsed parse(const QJsonArray& array, const QList<Rule>& before);
    void onFileRead();
    void onFileRemoved();
    void onFileMistake(const PhosphorFsLoader::SettingsFileMistake& mistake);
    void tellMistakes();
    // What the model does now. A change that was not saved can have another value than the last read.
    [[nodiscard]] Effect effectOf(const Fault& fault) const;
    [[nodiscard]] static QList<PhosphorFsLoader::SettingsFileMistake> mistakesOf(const QList<Fault>& faults);
    // The text about the faults of a list. @p isEdit counts only for a rule that is ignored.
    [[nodiscard]] static QString messageOf(const QString& path, const QList<Fault>& faults, bool isEdit);
    [[nodiscard]] static QJsonObject toJson(const Rule& rule);
    [[nodiscard]] static bool isKept(const QJsonObject& entry, const Rule& rule);
    [[nodiscard]] std::expected<void, SaveError> write(const QList<Rule>& rules);

    QList<Rule> m_rules;
    QString m_stateFilePath;
    // The text of the file at the last read or write. No value: there was none,
    // or it was not readable.
    std::optional<QByteArray> m_fileText;
    // A change is only in memory, because its save failed.
    bool m_isUnsaved = false;
    std::unique_ptr<PhosphorFsLoader::SettingsFileWatcher> m_watcher;
    QList<Fault> m_faults;
    // The file has no list of rules that can be read.
    bool m_isUnreadable = false;
    // The rules come from a file, or from a file that was not there.
    bool m_hasRules = false;
    // followFile() was called, so each path gets a watch.
    bool m_isFollowing = false;
    // The first read of the watch is over, so a mistake is an edit.
    bool m_hasFollowed = false;
    bool m_isFileHeld = false;
};

} // namespace PhosphorShellNotifications
