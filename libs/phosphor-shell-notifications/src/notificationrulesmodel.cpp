// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellNotifications/NotificationRulesModel.h>

#include <PhosphorFsLoader/SettingsFileWatcher.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLoggingCategory>
#include <QPointer>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace PhosphorShellNotifications {

namespace {

Q_LOGGING_CATEGORY(lcNotificationRules, "phosphor.shell.notifications.rules")

constexpr int kSchemaVersion = 1;

// The tones of the apps of no known kind.
constexpr std::array<QLatin1String, 4> kTones = {
    QLatin1String("blue"),
    QLatin1String("purple"),
    QLatin1String("green"),
    QLatin1String("amber"),
};

constexpr std::array<QLatin1String, 24> kSymbolicIcons = {
    QLatin1String("bell"),    QLatin1String("bellOff"),  QLatin1String("chat"),   QLatin1String("terminal"),
    QLatin1String("globe"),   QLatin1String("calendar"), QLatin1String("music"),  QLatin1String("folder"),
    QLatin1String("disk"),    QLatin1String("tray"),     QLatin1String("image"),  QLatin1String("clock"),
    QLatin1String("game"),    QLatin1String("cloud"),    QLatin1String("phone"),  QLatin1String("key"),
    QLatin1String("sync"),    QLatin1String("download"), QLatin1String("shield"), QLatin1String("code"),
    QLatin1String("warning"), QLatin1String("info"),     QLatin1String("file"),   QLatin1String("package"),
};

QString sanitizeName(const QString& raw)
{
    return raw.trimmed().left(NotificationRulesModel::kMaxNameLength).trimmed();
}

QString sanitizeIcon(const QString& raw, const QString& appId, const QString& appName)
{
    const QString trimmed = raw.trimmed();
    for (const QLatin1String& candidate : kSymbolicIcons) {
        if (trimmed == candidate)
            return trimmed;
    }
    return NotificationRulesModel::inferIcon(appId, appName);
}

QString firstNonEmpty(const QVariantMap& map, std::initializer_list<QLatin1String> keys)
{
    for (const QLatin1String& key : keys) {
        const auto it = map.constFind(key);
        if (it != map.cend()) {
            const QString val = it->toString().trimmed();
            if (!val.isEmpty())
                return val;
        }
    }
    return {};
}

QString appIdOf(const QVariantMap& map)
{
    return firstNonEmpty(map,
                         {QLatin1String("desktopEntry"), QLatin1String("desktop-entry"), QLatin1String("appId"),
                          QLatin1String("appKey"), QLatin1String("appName"), QLatin1String("app")});
}

QString appNameOf(const QVariantMap& map)
{
    return firstNonEmpty(
        map, {QLatin1String("appName"), QLatin1String("app"), QLatin1String("appKey"), QLatin1String("appId")});
}

using PhosphorFsLoader::SettingsFileMistake;
using Mistake = std::unexpected<SettingsFileMistake>;

Mistake mistake(const QString& reason)
{
    return Mistake(SettingsFileMistake{0, reason});
}

// The text of a rules file, or why it is no regular file, too large or not
// readable.
std::expected<QByteArray, SettingsFileMistake> readText(const QString& path)
{
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile())
        return mistake(NotificationRulesModel::tr("it is not a regular file"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return mistake(NotificationRulesModel::tr("the file cannot be opened"));
    QByteArray text = file.read(NotificationRulesModel::kMaxStateBytes + 1);
    if (text.size() > NotificationRulesModel::kMaxStateBytes)
        return mistake(NotificationRulesModel::tr("the file has more than 64 KiB"));
    // Without this, a file that cannot be read looks empty, and a save replaces it.
    if (file.error() != QFileDevice::NoError)
        return mistake(NotificationRulesModel::tr("the file cannot be read"));
    return text;
}

// The rules in @p text, or why it is no rules file.
std::expected<QJsonArray, SettingsFileMistake> readRules(const QByteArray& text)
{
    const auto root = PhosphorFsLoader::parseSettings(text);
    if (!root)
        return Mistake(root.error());
    const QJsonValue rules = root->value(QLatin1String("rules"));
    if (!rules.isArray())
        return mistake(NotificationRulesModel::tr("rules must be a list"));
    return rules.toArray();
}

// The full path goes only into the log.
void logMistake(const QString& path, const SettingsFileMistake& mistake)
{
    qCWarning(lcNotificationRules) << "a mistake in the notification rules file" << path << "line" << mistake.line
                                   << mistake.reason;
}

// The members of each object in @p value.
qsizetype memberCount(const QJsonValue& value)
{
    qsizetype count = 0;
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        count = object.size();
        for (const QJsonValue& member : object)
            count += memberCount(member);
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue& item : array)
            count += memberCount(item);
    }
    return count;
}

// The members in a valid JSON text: each has one colon outside the strings.
qsizetype memberCount(const QByteArray& text)
{
    qsizetype count = 0;
    bool isInString = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char c = text.at(i);
        if (isInString && c == '\\')
            ++i;
        else if (c == '"')
            isInString = !isInString;
        else if (c == ':' && !isInString)
            ++count;
    }
    return count;
}

// False when a save would drop a key beside the rules, change the version, or
// drop a key that an object has two times. The reader keeps only the last one,
// for example when "}, {" is missing between two rules.
bool isRootKept(const QByteArray& text)
{
    const QJsonObject root = QJsonDocument::fromJson(text).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (it.key() != QLatin1String("rules")
            && (it.key() != QLatin1String("version") || it.value() != QJsonValue(kSchemaVersion)))
            return false;
    }
    return memberCount(text) == memberCount(QJsonValue(root));
}

} // namespace

NotificationRulesModel::NotificationRulesModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

NotificationRulesModel::~NotificationRulesModel() = default;

int NotificationRulesModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rules.size());
}

QVariant NotificationRulesModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rules.size())
        return {};
    const Rule& rule = m_rules.at(index.row());
    switch (role) {
    case AppIdRole:
        return rule.appId;
    case AppNameRole:
        return rule.appName;
    case IconRole:
        return rule.icon;
    case ToneRole:
        return inferTone(rule.appId, rule.appName);
    case SuppressRole:
        return rule.suppress;
    case TimeoutRole:
        return rule.timeout;
    default:
        return {};
    }
}

QHash<int, QByteArray> NotificationRulesModel::roleNames() const
{
    return {
        {AppIdRole, "appId"}, {AppNameRole, "app"},       {IconRole, "icon"},
        {ToneRole, "tone"},   {SuppressRole, "suppress"}, {TimeoutRole, "timeout"},
    };
}

QString NotificationRulesModel::stateFilePath() const
{
    return m_stateFilePath;
}

void NotificationRulesModel::setStateFilePath(const QString& path)
{
    const QString trimmed = path.trimmed();
    if (m_stateFilePath == trimmed)
        return;
    m_stateFilePath = trimmed;
    QPointer<NotificationRulesModel> guard(this);
    if (m_watcher) {
        // This call can come from a signal of the watcher.
        disconnect(m_watcher.get(), nullptr, this, nullptr);
        m_watcher.release()->deleteLater();
    }
    m_faults.clear();
    m_isUnreadable = false;
    m_fileText.reset();
    if (!m_stateFilePath.isEmpty()) {
        load();
        if (!guard)
            return;
        if (m_isFollowing)
            followFile();
        if (!guard)
            return;
    }
    Q_EMIT stateFilePathChanged();
}

QVariantList NotificationRulesModel::rules() const
{
    QVariantList result;
    result.reserve(m_rules.size());
    for (const Rule& rule : m_rules)
        result.append(toVariantMap(rule));
    return result;
}

QString NotificationRulesModel::normalizeKey(const QString& raw)
{
    QString key = raw.trimmed().toLower();
    constexpr QLatin1String kDesktopSuffix(".desktop");
    if (key.endsWith(kDesktopSuffix) && key.size() > kDesktopSuffix.size())
        key.chop(kDesktopSuffix.size());
    return key;
}

QString NotificationRulesModel::inferIcon(const QString& appId, const QString& appName)
{
    const QString combined = (appId + QLatin1Char(' ') + appName).toLower();
    if (combined.contains(QLatin1String("chat")) || combined.contains(QLatin1String("discord"))
        || combined.contains(QLatin1String("slack")) || combined.contains(QLatin1String("mail"))
        || combined.contains(QLatin1String("msg")) || combined.contains(QLatin1String("messag"))
        || combined.contains(QLatin1String("telegram")) || combined.contains(QLatin1String("signal"))
        || combined.contains(QLatin1String("thunderbird"))) {
        return QStringLiteral("chat");
    }
    if (combined.contains(QLatin1String("term")) || combined.contains(QLatin1String("build"))
        || combined.contains(QLatin1String("console")) || combined.contains(QLatin1String("konsole"))
        || combined.contains(QLatin1String("kitty")) || combined.contains(QLatin1String("alacritty"))) {
        return QStringLiteral("terminal");
    }
    if (combined.contains(QLatin1String("firefox")) || combined.contains(QLatin1String("chrom"))
        || combined.contains(QLatin1String("browser")) || combined.contains(QLatin1String("web"))) {
        return QStringLiteral("globe");
    }
    if (combined.contains(QLatin1String("calendar")) || combined.contains(QLatin1String("event")))
        return QStringLiteral("calendar");
    if (combined.contains(QLatin1String("music")) || combined.contains(QLatin1String("spotify"))
        || combined.contains(QLatin1String("audio")) || combined.contains(QLatin1String("player"))) {
        return QStringLiteral("music");
    }
    if (combined.contains(QLatin1String("screenshot")) || combined.contains(QLatin1String("spectacle"))
        || combined.contains(QLatin1String("image")) || combined.contains(QLatin1String("photo"))) {
        return QStringLiteral("image");
    }
    if (combined.contains(QLatin1String("file")) || combined.contains(QLatin1String("folder"))
        || combined.contains(QLatin1String("dolphin")) || combined.contains(QLatin1String("nautilus"))) {
        return QStringLiteral("folder");
    }
    if (combined.contains(QLatin1String("backup")) || combined.contains(QLatin1String("disk"))
        || combined.contains(QLatin1String("drive"))) {
        return QStringLiteral("disk");
    }
    return QStringLiteral("bell");
}

QString NotificationRulesModel::inferTone(const QString& appId, const QString& appName)
{
    const QString kind = inferIcon(appId, appName);
    if (kind == QLatin1String("chat") || kind == QLatin1String("music"))
        return QStringLiteral("purple");
    if (kind == QLatin1String("calendar"))
        return QStringLiteral("green");
    if (kind == QLatin1String("disk"))
        return QStringLiteral("amber");
    if (kind != QLatin1String("bell"))
        return QStringLiteral("blue");

    // No known kind of app.
    const QString key = normalizeKey(appId);
    uint hash = 0;
    for (const QChar c : key)
        hash = hash * 31u + c.unicode();
    // Pick from the four chromatic tones so badges look distinct.
    return QString(kTones[hash % kTones.size()]);
}

int NotificationRulesModel::sanitizeTimeout(int timeout)
{
    if (timeout < 0)
        return -1;
    return std::min(timeout, kMaxTimeoutMs);
}

QVariantMap NotificationRulesModel::toVariantMap(const Rule& rule)
{
    return {
        {QStringLiteral("appId"), rule.appId},
        {QStringLiteral("app"), rule.appName},
        {QStringLiteral("appName"), rule.appName},
        {QStringLiteral("icon"), rule.icon},
        {QStringLiteral("tone"), inferTone(rule.appId, rule.appName)},
        {QStringLiteral("suppress"), rule.suppress},
        {QStringLiteral("timeout"), rule.timeout},
    };
}

int NotificationRulesModel::indexOfKey(const QString& normalizedKey) const
{
    if (normalizedKey.isEmpty())
        return -1;
    for (int i = 0; i < m_rules.size(); ++i) {
        if (normalizeKey(m_rules.at(i).appId) == normalizedKey)
            return i;
    }
    return -1;
}

int NotificationRulesModel::matchToast(const QVariantMap& toast) const
{
    if (m_rules.isEmpty() || toast.isEmpty())
        return -1;

    // Collect candidate identifiers in priority order: desktopEntry, appId, appKey, appName.
    QStringList candidates;
    for (const QLatin1String key :
         {QLatin1String("desktopEntry"), QLatin1String("desktop-entry"), QLatin1String("appId"),
          QLatin1String("appKey"), QLatin1String("appName"), QLatin1String("app")}) {
        const auto it = toast.constFind(key);
        if (it == toast.cend())
            continue;
        const QString norm = normalizeKey(it->toString());
        if (!norm.isEmpty() && !candidates.contains(norm))
            candidates.append(norm);
    }

    if (candidates.isEmpty())
        return -1;

    // Exact match against rule.appId first.
    for (const QString& candidate : candidates) {
        const int idx = indexOfKey(candidate);
        if (idx >= 0)
            return idx;
    }

    // Fallback: match against rule.appName so a rule added by desktop ID or display name matches either field.
    for (const QString& candidate : candidates) {
        for (int i = 0; i < m_rules.size(); ++i) {
            if (normalizeKey(m_rules.at(i).appName) == candidate)
                return i;
        }
    }

    return -1;
}

QVariantMap NotificationRulesModel::evaluate(const QVariantMap& toast) const
{
    const int idx = matchToast(toast);
    if (idx < 0)
        return {};
    const Rule& rule = m_rules.at(idx);
    return {
        {QStringLiteral("suppress"), rule.suppress},
        {QStringLiteral("timeout"), rule.timeout},
    };
}

QString NotificationRulesModel::toneFor(const QVariantMap& toast) const
{
    const int idx = matchToast(toast);
    if (idx >= 0)
        return inferTone(m_rules.at(idx).appId, m_rules.at(idx).appName);
    const QString appId = appIdOf(toast);
    return appId.isEmpty() ? QString() : inferTone(appId, appNameOf(toast));
}

bool NotificationRulesModel::addRule(const QString& appId, const QString& appName, bool suppress, int timeout,
                                     const QString& icon)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return false;
    const QString key = normalizeKey(sanitizeName(appId));
    if (key.isEmpty() || m_rules.size() >= kMaxRules || indexOfKey(key) >= 0) {
        saveAgain();
        return false;
    }
    insertRule(newRule(appId, appName, suppress, timeout, icon), &NotificationRulesModel::persistIfConfigured);
    return true;
}

NotificationRulesModel::Rule NotificationRulesModel::newRule(const QString& appId, const QString& appName,
                                                             bool suppress, int timeout, const QString& icon)
{
    const QString trimmedId = sanitizeName(appId);
    const QString trimmedName = sanitizeName(appName);
    const QString displayName = trimmedName.isEmpty() ? trimmedId : trimmedName;
    Rule rule;
    rule.appId = trimmedId;
    rule.appName = displayName;
    rule.icon = sanitizeIcon(icon, trimmedId, displayName);
    rule.suppress = suppress;
    rule.timeout = sanitizeTimeout(timeout);
    return rule;
}

void NotificationRulesModel::insertRule(const Rule& rule, Persist persist)
{
    const QString canonicalId = rule.appId;

    QPointer<NotificationRulesModel> guard(this);
    beginInsertRows({}, 0, 0);
    m_rules.prepend(rule);
    endInsertRows();
    if (!guard)
        return;

    if (persist)
        (this->*persist)();

    Q_EMIT countChanged();
    if (!guard)
        return;
    Q_EMIT rulesChanged();
    if (!guard)
        return;
    Q_EMIT ruleAdded(canonicalId);
}

bool NotificationRulesModel::setSuppress(const QString& appId, bool suppress)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return false;
    const int idx = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (idx < 0) {
        saveAgain();
        return false;
    }
    replaceRule(idx, suppress, m_rules.at(idx).timeout, &NotificationRulesModel::persistIfConfigured);
    return true;
}

bool NotificationRulesModel::setTimeout(const QString& appId, int timeout)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return false;
    const int idx = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (idx < 0) {
        saveAgain();
        return false;
    }
    replaceRule(idx, m_rules.at(idx).suppress, sanitizeTimeout(timeout), &NotificationRulesModel::persistIfConfigured);
    return true;
}

bool NotificationRulesModel::updateRule(const QString& appId, bool suppress, int timeout)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return false;
    const int idx = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (idx < 0) {
        saveAgain();
        return false;
    }

    replaceRule(idx, suppress, sanitizeTimeout(timeout), &NotificationRulesModel::persistIfConfigured);
    return true;
}

void NotificationRulesModel::replaceRule(int row, bool suppress, int timeout, Persist persist)
{
    Rule& rule = m_rules[row];
    if (rule.suppress == suppress && rule.timeout == timeout) {
        if (persist)
            saveAgain();
        return;
    }

    rule.suppress = suppress;
    rule.timeout = timeout;
    const QString canonicalId = rule.appId;

    if (persist)
        (this->*persist)();

    QPointer<NotificationRulesModel> guard(this);
    const QModelIndex modelIdx = index(row, 0);
    Q_EMIT dataChanged(modelIdx, modelIdx, {SuppressRole, TimeoutRole});
    if (!guard)
        return;
    Q_EMIT rulesChanged();
    if (!guard)
        return;
    Q_EMIT ruleChanged(canonicalId, suppress, timeout);
}

bool NotificationRulesModel::removeRule(const QString& appId)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return false;
    const int idx = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (idx < 0) {
        saveAgain();
        return false;
    }

    eraseRule(idx, &NotificationRulesModel::persistIfConfigured);
    return true;
}

void NotificationRulesModel::eraseRule(int row, Persist persist)
{
    const QString canonicalId = m_rules.at(row).appId;
    QPointer<NotificationRulesModel> guard(this);
    beginRemoveRows({}, row, row);
    m_rules.removeAt(row);
    endRemoveRows();
    if (!guard)
        return;

    if (persist)
        (this->*persist)();

    Q_EMIT countChanged();
    if (!guard)
        return;
    Q_EMIT rulesChanged();
    if (!guard)
        return;
    Q_EMIT ruleRemoved(canonicalId);
}

std::expected<void, NotificationRulesModel::SaveError> NotificationRulesModel::saveRule(const QString& appId,
                                                                                        bool suppress, int timeout)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return std::unexpected(SaveError::NotSaved);
    const Rule rule = newRule(appId, {}, suppress, timeout, {});
    const QString key = normalizeKey(rule.appId);
    if (key.isEmpty()) {
        saveAgain();
        return std::unexpected(SaveError::NoRule);
    }
    const int row = indexOfKey(key);
    if (row < 0 && m_rules.size() >= kMaxRules) {
        saveAgain();
        return std::unexpected(SaveError::TooManyRules);
    }

    QList<Rule> next = m_rules;
    if (row < 0) {
        next.prepend(rule);
    } else {
        next[row].suppress = rule.suppress;
        next[row].timeout = rule.timeout;
    }
    if (const auto written = write(next); !written)
        return written;
    if (row < 0)
        insertRule(rule, nullptr);
    else
        replaceRule(row, rule.suppress, rule.timeout, nullptr);
    return {};
}

std::expected<void, NotificationRulesModel::SaveError> NotificationRulesModel::saveRemoval(const QString& appId)
{
    QPointer<NotificationRulesModel> self(this);
    loadIfChanged();
    if (!self)
        return std::unexpected(SaveError::NotSaved);
    const int row = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (row < 0) {
        // The rule can still be in the file, because its removal was not saved.
        if (m_isUnsaved) {
            if (const auto written = write(m_rules); !written)
                return written;
        }
        return std::unexpected(SaveError::NoRule);
    }
    QList<Rule> next = m_rules;
    next.removeAt(row);
    if (const auto written = write(next); !written)
        return written;
    eraseRule(row, nullptr);
    return {};
}

bool NotificationRulesModel::hasRule(const QString& appId) const
{
    return indexOfKey(normalizeKey(sanitizeName(appId))) >= 0;
}

QVariantMap NotificationRulesModel::ruleFor(const QString& appId) const
{
    const int idx = indexOfKey(normalizeKey(sanitizeName(appId)));
    if (idx < 0)
        return {};
    return toVariantMap(m_rules.at(idx));
}

void NotificationRulesModel::clear()
{
    QPointer<NotificationRulesModel> guard(this);
    loadIfChanged();
    if (!guard)
        return;
    if (m_rules.isEmpty()) {
        saveAgain();
        return;
    }

    beginResetModel();
    m_rules.clear();
    endResetModel();
    if (!guard)
        return;

    persistIfConfigured();

    Q_EMIT countChanged();
    if (!guard)
        return;
    Q_EMIT rulesChanged();
}

QVariantList NotificationRulesModel::recentAppsFromModel(QObject* model) const
{
    auto* itemModel = qobject_cast<QAbstractItemModel*>(model);
    if (!itemModel)
        return {};

    const QHash<int, QByteArray> roles = itemModel->roleNames();
    const int payloadRole = roles.key(QByteArrayLiteral("payload"), -1);
    const int desktopEntryRole = roles.key(QByteArrayLiteral("desktopEntry"), -1);
    const int appKeyRole = roles.key(QByteArrayLiteral("appKey"), -1);
    const int appNameRole = roles.key(QByteArrayLiteral("appName"), -1);
    const int appIconRole = roles.key(QByteArrayLiteral("appIcon"), -1);

    const int rawRows = itemModel->rowCount();
    if (rawRows <= 0)
        return {};
    const int rows = std::min(rawRows, kMaxScannedRecentRows);
    QVariantList entries;
    entries.reserve(rows);
    for (int i = 0; i < rows; ++i) {
        const QModelIndex idx = itemModel->index(i, 0);
        if (payloadRole >= 0) {
            const QVariantMap map = idx.data(payloadRole).toMap();
            if (!map.isEmpty()) {
                entries.append(map);
                continue;
            }
        }
        QVariantMap entry;
        if (desktopEntryRole >= 0)
            entry.insert(QStringLiteral("desktopEntry"), idx.data(desktopEntryRole).toString());
        if (appKeyRole >= 0)
            entry.insert(QStringLiteral("appKey"), idx.data(appKeyRole).toString());
        if (appNameRole >= 0)
            entry.insert(QStringLiteral("appName"), idx.data(appNameRole).toString());
        if (appIconRole >= 0)
            entry.insert(QStringLiteral("appIcon"), idx.data(appIconRole).toString());
        if (!entry.isEmpty())
            entries.append(entry);
    }
    return recentAppsFromEntries(entries);
}

QVariantList NotificationRulesModel::recentAppsFromEntries(const QVariantList& entries) const
{
    QVariantList result;
    QSet<QString> seen;

    for (const Rule& rule : m_rules) {
        seen.insert(normalizeKey(rule.appId));
        seen.insert(normalizeKey(rule.appName));
    }

    for (const QVariant& item : entries) {
        const QVariantMap map = item.toMap();
        if (map.isEmpty())
            continue;
        const QString appId = appIdOf(map);
        const QString key = normalizeKey(appId);
        if (key.isEmpty() || seen.contains(key))
            continue;
        const QString appName = appNameOf(map);
        const QString displayName = appName.isEmpty() ? appId : appName;
        const QString nameKey = normalizeKey(displayName);
        if (seen.contains(nameKey))
            continue;

        seen.insert(key);
        seen.insert(nameKey);

        const QString rawIcon = firstNonEmpty(map, {QLatin1String("icon"), QLatin1String("appIcon")});
        result.append(QVariantMap{
            {QStringLiteral("appId"), appId},
            {QStringLiteral("app"), displayName},
            {QStringLiteral("appName"), displayName},
            {QStringLiteral("icon"), sanitizeIcon(rawIcon, appId, displayName)},
            {QStringLiteral("tone"), inferTone(appId, displayName)},
        });
    }

    return result;
}

QJsonObject NotificationRulesModel::toJson(const Rule& rule)
{
    return {
        {QLatin1String("appId"), rule.appId},
        {QLatin1String("appName"), rule.appName},
        {QLatin1String("icon"), rule.unknownIcon.isEmpty() ? rule.icon : rule.unknownIcon},
        {QLatin1String("suppress"), rule.suppress},
        {QLatin1String("timeout"), rule.timeout},
    };
}

bool NotificationRulesModel::isKept(const QJsonObject& entry, const Rule& rule)
{
    const QJsonObject saved = toJson(rule);
    for (auto it = entry.begin(); it != entry.end(); ++it) {
        const QJsonValue value = it.value();
        // An older version wrote the tone, which the kind of the app gives now.
        if (it.key() == QLatin1String("tone") || saved.value(it.key()) == value)
            continue;
        const bool isText = value.isString() && saved.value(it.key()).isString();
        const QString text = value.toString().trimmed();
        if (isText && (text.isEmpty() || text == saved.value(it.key()).toString()))
            continue;
        // Each negative time is the time of the app.
        if (it.key() == QLatin1String("timeout") && value.isDouble() && value.toDouble() < 0)
            continue;
        return false;
    }
    return true;
}

NotificationRulesModel::Parsed NotificationRulesModel::parse(const QJsonArray& array, const QList<Rule>& before)
{
    Parsed parsed;
    const auto blame = [&parsed](const QString& reason, Effect effect, const QString& key = {},
                                 QLatin1String value = {}) {
        parsed.faults.append({{0, reason}, effect, key, value});
    };
    bool isListFull = false;
    QSet<QString> seen;
    for (qsizetype i = 0; i < array.size(); ++i) {
        const QJsonObject obj = array.at(i).toObject();
        const QString rawId = obj.value(QLatin1String("appId")).toString().trimmed();
        const QString appId = sanitizeName(rawId);
        const QString key = normalizeKey(appId);
        const bool isRepeated = seen.contains(key);
        if (key.isEmpty() || (!isRepeated && parsed.rules.size() >= kMaxRules)) {
            parsed.isComplete = false;
            if (key.isEmpty())
                blame(tr("rule %1 needs the ID of an app").arg(i + 1), Effect::LeavesRuleOut);
            else if (!std::exchange(isListFull, true))
                blame(tr("there can be %1 rules at most").arg(kMaxRules), Effect::IgnoresRule);
            continue;
        }

        const auto old = std::ranges::find(before, key, [](const Rule& other) {
            return normalizeKey(other.appId);
        });
        const Rule known = old != before.end() ? *old : Rule();
        // A second rule of an app is left out with all its values.
        const Effect valueEffect = isRepeated ? Effect::LeavesRuleOut
            : old != before.end()             ? Effect::KeepsValue
                                              : Effect::UsesDefault;
        const QJsonValue suppress = obj.value(QLatin1String("suppress"));
        const QJsonValue timeout = obj.value(QLatin1String("timeout"));
        const QString rawName = sanitizeName(obj.value(QLatin1String("appName")).toString());
        Rule rule;
        rule.appId = appId;
        rule.appName = rawName.isEmpty() ? appId : rawName;
        const QString icon = obj.value(QLatin1String("icon")).toString().trimmed();
        rule.icon = sanitizeIcon(icon, rule.appId, rule.appName);
        if (rule.icon != icon)
            rule.unknownIcon = icon;
        for (const QLatin1String name : {QLatin1String("appName"), QLatin1String("icon")}) {
            if (obj.contains(name) && !obj.value(name).isString())
                blame(tr("%1 of %2 must be text").arg(name, appId), valueEffect, key, name);
        }
        const auto isWrongText = [&obj](QLatin1String name) {
            return obj.contains(name) && !obj.value(name).isString();
        };
        if (old != before.end() && isWrongText(QLatin1String("appName")))
            rule.appName = known.appName;
        if (old != before.end() && isWrongText(QLatin1String("icon"))) {
            rule.icon = known.icon;
            rule.unknownIcon = known.unknownIcon;
        }
        rule.suppress = suppress.toBool(false);
        if (!suppress.isUndefined() && !suppress.isBool()) {
            rule.suppress = known.suppress;
            blame(tr("suppress of %1 must be true or false").arg(appId), valueEffect, key, QLatin1String("suppress"));
        }
        const double time = timeout.toDouble(-1);
        rule.timeout = time < 0 ? -1 : int(std::min(time, double(kMaxTimeoutMs)));
        if ((!timeout.isUndefined() && !timeout.isDouble()) || time > kMaxTimeoutMs || time != std::trunc(time)) {
            rule.timeout = known.timeout;
            blame(tr("timeout of %1 must be a whole number from -1 to %2").arg(appId).arg(kMaxTimeoutMs), valueEffect,
                  key, QLatin1String("timeout"));
        }
        parsed.isComplete = parsed.isComplete && isKept(obj, rule);
        if (isRepeated) {
            // Only the first rule of an app has an effect, so a save drops this
            // one. An ID that was cut can be the one of another app.
            const auto first = std::ranges::find(parsed.rules, key, [](const Rule& other) {
                return normalizeKey(other.appId);
            });
            QJsonObject names;
            for (const QLatin1String name : {QLatin1String("appName"), QLatin1String("icon")}) {
                if (obj.contains(name))
                    names.insert(name, obj.value(name));
            }
            const bool isSame = rawId == appId && first->suppress == rule.suppress && first->timeout == rule.timeout
                && isKept(names, *first);
            if (!isSame)
                blame(tr("%1 has more than one rule, and only the first one counts").arg(appId), Effect::IgnoresRule);
            parsed.isComplete = parsed.isComplete && isSame;
            continue;
        }
        seen.insert(key);
        parsed.rules.append(std::move(rule));
    }
    // The user corrects a mistake. A save must not take its place.
    parsed.isComplete = parsed.isComplete && parsed.faults.isEmpty();
    return parsed;
}

bool NotificationRulesModel::load()
{
    if (m_stateFilePath.isEmpty())
        return false;

    const QFileInfo info(m_stateFilePath);
    if (!info.isSymLink() && !info.exists()) {
        m_fileText.reset();
        m_faults.clear();
        m_isUnreadable = false;
        m_hasRules = true;
        m_isUnsaved = false;
        if (!m_rules.isEmpty()) {
            QPointer<NotificationRulesModel> guard(this);
            beginResetModel();
            m_rules.clear();
            endResetModel();
            if (!guard)
                return true;
            Q_EMIT countChanged();
            if (guard)
                Q_EMIT rulesChanged();
        }
        return true;
    }

    auto text = readText(m_stateFilePath);
    const auto array = text.and_then(&readRules);
    m_fileText = text ? std::optional(*std::move(text)) : std::nullopt;
    m_isUnreadable = !array;
    if (!array) {
        m_faults = {{array.error()}};
        logMistake(m_stateFilePath, array.error());
        return false;
    }

    Parsed parsed = parse(*array, m_rules);
    m_faults = std::move(parsed.faults);
    for (const Fault& fault : std::as_const(m_faults))
        logMistake(m_stateFilePath, fault.mistake);
    m_hasRules = true;
    QList<Rule> loaded = std::move(parsed.rules);
    m_isUnsaved = false;
    // The icon of another version can change with no effect on what shows.
    if (std::ranges::equal(loaded, m_rules, {}, &NotificationRulesModel::toVariantMap,
                           &NotificationRulesModel::toVariantMap)) {
        m_rules = std::move(loaded);
        return true;
    }

    const int previousCount = static_cast<int>(m_rules.size());
    QPointer<NotificationRulesModel> guard(this);
    beginResetModel();
    m_rules = std::move(loaded);
    endResetModel();
    if (!guard)
        return true;

    if (static_cast<int>(m_rules.size()) != previousCount) {
        Q_EMIT countChanged();
        if (!guard)
            return true;
    }
    Q_EMIT rulesChanged();
    return true;
}

void NotificationRulesModel::loadIfChanged()
{
    const QFileInfo info(m_stateFilePath);
    if (m_stateFilePath.isEmpty() || info.isSymLink() || !info.exists())
        return;
    if (const auto text = readText(m_stateFilePath); text && *text != m_fileText)
        load();
}

bool NotificationRulesModel::save()
{
    return write(m_rules).has_value();
}

std::expected<void, NotificationRulesModel::SaveError> NotificationRulesModel::write(const QList<Rule>& rules)
{
    if (m_stateFilePath.isEmpty())
        return std::unexpected(SaveError::NotSaved);

    const QFileInfo info(m_stateFilePath);
    if (info.isSymLink() || (info.exists() && !info.isFile())) {
        qCWarning(lcNotificationRules) << "refusing non-regular notification rules path:" << m_stateFilePath;
        return std::unexpected(SaveError::NotSaved);
    }
    const auto text = info.exists() ? readText(m_stateFilePath) : QByteArray();
    if (!text) {
        logMistake(m_stateFilePath, text.error());
        qCWarning(lcNotificationRules) << "not replacing a rules file that cannot be read:" << m_stateFilePath;
        return std::unexpected(SaveError::NotSaved);
    }
    const auto onDisk = info.exists() ? readRules(*text) : QJsonArray();
    if (!onDisk || !parse(*onDisk, m_rules).isComplete || (info.exists() && !isRootKept(*text))) {
        qCWarning(lcNotificationRules) << "not replacing a rules file with a mistake:" << m_stateFilePath;
        return std::unexpected(SaveError::FaultyFile);
    }
    if (info.exists() && *text != m_fileText) {
        qCWarning(lcNotificationRules) << "not replacing a rules file that changed:" << m_stateFilePath;
        return std::unexpected(SaveError::NotSaved);
    }

    QJsonArray array;
    for (const Rule& rule : rules) {
        array.append(toJson(rule));
    }

    QJsonObject root;
    root.insert(QLatin1String("version"), kSchemaVersion);
    root.insert(QLatin1String("rules"), array);

    QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    // Many rules with long names fit only without the spaces.
    if (payload.size() > kMaxStateBytes)
        payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (payload.size() > kMaxStateBytes) {
        qCWarning(lcNotificationRules) << "refusing oversized notification rules payload:" << payload.size();
        return std::unexpected(SaveError::NotSaved);
    }

    if (!QDir().mkpath(info.absolutePath())) {
        qCWarning(lcNotificationRules) << "failed to create directory for notification rules:" << info.absolutePath();
        return std::unexpected(SaveError::NotSaved);
    }

    QSaveFile out(m_stateFilePath);
    if (!out.open(QIODevice::WriteOnly)) {
        qCWarning(lcNotificationRules) << "failed to open notification rules for writing:" << m_stateFilePath
                                       << out.errorString();
        return std::unexpected(SaveError::NotSaved);
    }

    const qint64 written = out.write(payload);
    if (written != payload.size()) {
        out.cancelWriting();
        qCWarning(lcNotificationRules) << "short write saving notification rules:" << m_stateFilePath;
        return std::unexpected(SaveError::NotSaved);
    }

    if (!out.commit()) {
        qCWarning(lcNotificationRules) << "failed to commit notification rules:" << m_stateFilePath
                                       << out.errorString();
        return std::unexpected(SaveError::NotSaved);
    }

    m_fileText = payload;
    m_faults.clear();
    m_isUnreadable = false;
    m_hasRules = true;
    m_isUnsaved = false;
    return {};
}

void NotificationRulesModel::persistIfConfigured()
{
    if (!m_stateFilePath.isEmpty())
        m_isUnsaved = !save();
}

void NotificationRulesModel::saveAgain()
{
    if (m_isUnsaved)
        persistIfConfigured();
}

void NotificationRulesModel::followFile()
{
    m_isFollowing = true;
    if (m_stateFilePath.isEmpty() || m_watcher)
        return;
    m_watcher = std::make_unique<PhosphorFsLoader::SettingsFileWatcher>(m_stateFilePath);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::settingsRead, this,
            &NotificationRulesModel::onFileRead);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::fileRemoved, this,
            &NotificationRulesModel::onFileRemoved);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::mistakeFound, this,
            &NotificationRulesModel::onFileMistake);
    m_watcher->setHeld(m_isFileHeld);
    // A mistake from the start has no message yet, and the file can have
    // changed since then.
    m_hasFollowed = m_faults.isEmpty();
    m_watcher->recheck();
}

void NotificationRulesModel::setFileHeld(bool held)
{
    m_isFileHeld = held;
    if (m_watcher)
        m_watcher->setHeld(held);
}

QList<PhosphorFsLoader::SettingsFileMistake> NotificationRulesModel::mistakesOf(const QList<Fault>& faults)
{
    QList<PhosphorFsLoader::SettingsFileMistake> mistakes;
    for (const Fault& fault : faults)
        mistakes.append(fault.mistake);
    return mistakes;
}

QList<PhosphorFsLoader::SettingsFileMistake> NotificationRulesModel::fileMistakes() const
{
    return mistakesOf(m_faults);
}

QList<PhosphorFsLoader::SettingsFileMistake> NotificationRulesModel::checkFile() const
{
    const QFileInfo info(m_stateFilePath);
    if (m_stateFilePath.isEmpty() || (!info.isSymLink() && !info.exists()))
        return {};
    const auto array = readText(m_stateFilePath).and_then(&readRules);
    if (!array)
        return {array.error()};
    return mistakesOf(parse(*array, m_rules).faults);
}

void NotificationRulesModel::onFileRead()
{
    const auto text = readText(m_stateFilePath);
    // The file changed again since the watch read it, and the watch tells that
    // too.
    if (!QFileInfo::exists(m_stateFilePath) || (text && !PhosphorFsLoader::parseSettings(*text)))
        return;
    const QPointer<NotificationRulesModel> guard(this);
    const auto* const watcher = m_watcher.get();
    // The same text again keeps a change that is only in memory, and what the
    // first read did about each mistake. A write of this model comes here too.
    if (!text || *text != m_fileText)
        load();
    // With another path, the mistakes are those of the other file.
    if (guard && watcher == m_watcher.get())
        tellMistakes();
}

void NotificationRulesModel::onFileRemoved()
{
    m_hasFollowed = true;
    // Without a file from before, a change that is only in memory stays.
    if (!QFileInfo::exists(m_stateFilePath) && (m_fileText || m_isUnreadable || !m_isUnsaved))
        load();
}

void NotificationRulesModel::onFileMistake(const PhosphorFsLoader::SettingsFileMistake& mistake)
{
    logMistake(m_stateFilePath, mistake);
    m_faults = {{mistake}};
    m_isUnreadable = true;
    // The next text counts, also when it is the one from before.
    m_fileText.reset();
    tellMistakes();
}

void NotificationRulesModel::tellMistakes()
{
    using PhosphorFsLoader::SettingsFallback;
    const bool isEdit = std::exchange(m_hasFollowed, true);
    if (m_faults.isEmpty())
        return;
    if (m_isUnreadable) {
        Q_EMIT fileMistake(
            PhosphorFsLoader::settingsFileMessage(m_stateFilePath, m_faults.constFirst().mistake,
                                                  m_hasRules ? SettingsFallback::Current : SettingsFallback::Defaults));
        return;
    }
    QList<Fault> faults = m_faults;
    for (Fault& fault : faults)
        fault.effect = effectOf(fault);
    Q_EMIT fileMistake(messageOf(m_stateFilePath, faults, isEdit));
}

NotificationRulesModel::Effect NotificationRulesModel::effectOf(const Fault& fault) const
{
    if (fault.effect != Effect::KeepsValue && fault.effect != Effect::UsesDefault)
        return fault.effect;
    const int row = indexOfKey(fault.key);
    if (row < 0)
        return Effect::LeavesRuleOut;
    const Rule& rule = m_rules.at(row);
    const bool isChanged = (fault.value == QLatin1String("suppress") && rule.suppress)
        || (fault.value == QLatin1String("timeout") && rule.timeout >= 0);
    return isChanged ? Effect::KeepsValue : fault.effect;
}

QString NotificationRulesModel::messageOf(const QString& path, const QList<Fault>& faults, bool isEdit)
{
    using PhosphorFsLoader::SettingsFallback;
    // The end of the text belongs to the mistake that it names.
    auto named = std::ranges::find(faults, Effect::KeepsValue, &Fault::effect);
    if (named == faults.end())
        named = std::ranges::find(faults, Effect::UsesDefault, &Fault::effect);
    const Fault& first = named != faults.end() ? *named : faults.constFirst();
    const bool isLeftOut = first.effect == Effect::LeavesRuleOut;
    if (faults.size() == 1) {
        const bool isKept = first.effect == Effect::KeepsValue || (isEdit && first.effect == Effect::IgnoresRule);
        return PhosphorFsLoader::settingsFileMessage(path, QStringList{first.mistake.reason},
                                                     isLeftOut    ? SettingsFallback::LeftOut
                                                         : isKept ? SettingsFallback::Current
                                                                  : SettingsFallback::Defaults);
    }

    // The text of phosphor-fsloader has one ending for all the mistakes. Here each one can have another effect.
    //: %1 is a file name, %2 the reason
    QStringList parts{tr("%1: %2.").arg(QFileInfo(path).fileName(), first.mistake.reason)};
    if (isLeftOut)
        parts.append(tr("Leaving it out."));
    const int others = int(faults.size() - 1);
    parts.append(others == 1 ? tr("1 more mistake.") : tr("%n more mistakes.", nullptr, others));
    const auto kept = std::ranges::count(faults, Effect::KeepsValue, &Fault::effect);
    const auto defaults = std::ranges::count(faults, Effect::UsesDefault, &Fault::effect);
    if (kept > 0)
        parts.append(kept == 1 ? tr("Keeping the current value.") : tr("Keeping the current values."));
    else if (defaults > 0)
        parts.append(defaults == 1 ? tr("Using the default.") : tr("Using the defaults."));
    return parts.join(u' ');
}

} // namespace PhosphorShellNotifications
