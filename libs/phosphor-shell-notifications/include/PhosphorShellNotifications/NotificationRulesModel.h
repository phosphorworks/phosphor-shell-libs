// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

namespace PhosphorShellNotifications {

// Per-application notification delivery rules (popup suppression and popup
// duration). Persists atomically as JSON and implements the ToastHost
// `rules.evaluate(toast)` contract without coupling to any notification server.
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

    // Collects distinct recent apps from a notification history model or plain
    // entry list, excluding apps that already have a rule. Takes QObject* so
    // QML callers can pass any backend object without a JS TypeError.
    Q_INVOKABLE [[nodiscard]] QVariantList recentAppsFromModel(QObject* model) const;
    Q_INVOKABLE [[nodiscard]] QVariantList recentAppsFromEntries(const QVariantList& entries) const;

    Q_INVOKABLE bool load();
    Q_INVOKABLE bool save() const;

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
    void persistIfConfigured() const;

    QList<Rule> m_rules;
    QString m_stateFilePath;
};

} // namespace PhosphorShellNotifications
