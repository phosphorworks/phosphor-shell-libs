// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <expected>
#include <optional>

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
    // it: the save would drop what the user wrote there. An empty file has nothing to lose.
    Q_INVOKABLE bool save();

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
    struct Parsed
    {
        QList<Rule> rules;
        // False: a save of these rules drops something that the user wrote. A
        // second rule of the same app with the same values does not count.
        bool isComplete = true;
    };
    [[nodiscard]] static Parsed parse(const QJsonArray& array);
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
};

} // namespace PhosphorShellNotifications
