// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellNotifications/NotificationRulesModel.h>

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
#include <optional>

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

// The text of a rules file. No value, and a line in the log, when it is no
// regular file, too large or not readable.
std::optional<QByteArray> readText(const QString& path)
{
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) {
        qCWarning(lcNotificationRules) << "refusing non-regular notification rules file:" << path;
        return std::nullopt;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcNotificationRules) << "failed to open notification rules file:" << path << file.errorString();
        return std::nullopt;
    }
    QByteArray text = file.read(NotificationRulesModel::kMaxStateBytes + 1);
    if (text.size() > NotificationRulesModel::kMaxStateBytes) {
        qCWarning(lcNotificationRules) << "refusing oversized notification rules file:" << path << info.size();
        return std::nullopt;
    }
    // Without this, a file that cannot be read looks empty, and a save replaces it.
    if (file.error() != QFileDevice::NoError) {
        qCWarning(lcNotificationRules) << "failed to read notification rules file:" << path << file.errorString();
        return std::nullopt;
    }
    return text;
}

// The rules in @p text. No value, and a line in the log, when it is no rules file.
std::optional<QJsonArray> readRules(const QByteArray& text, const QString& path)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(text, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(lcNotificationRules) << "invalid notification rules JSON:" << path << parseError.errorString();
        return std::nullopt;
    }
    const QJsonValue rules = doc.object().value(QLatin1String("rules"));
    if (!rules.isArray()) {
        qCWarning(lcNotificationRules) << "notification rules JSON missing rules array:" << path;
        return std::nullopt;
    }
    return rules.toArray();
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
    if (!m_stateFilePath.isEmpty()) {
        load();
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

NotificationRulesModel::Parsed NotificationRulesModel::parse(const QJsonArray& array)
{
    Parsed parsed;
    QSet<QString> seen;
    for (const QJsonValue& value : array) {
        const QJsonObject obj = value.toObject();
        const QString rawId = obj.value(QLatin1String("appId")).toString().trimmed();
        const QString appId = sanitizeName(rawId);
        const QString key = normalizeKey(appId);
        const bool isRepeated = seen.contains(key);
        if (key.isEmpty() || (!isRepeated && parsed.rules.size() >= kMaxRules)) {
            parsed.isComplete = false;
            continue;
        }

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
        rule.suppress = suppress.toBool(false);
        rule.timeout = timeout.isDouble() ? sanitizeTimeout(timeout.toInt(-1)) : -1;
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
            parsed.isComplete = parsed.isComplete && rawId == appId && first->suppress == rule.suppress
                && first->timeout == rule.timeout && isKept(names, *first);
            continue;
        }
        seen.insert(key);
        parsed.rules.append(std::move(rule));
    }
    return parsed;
}

bool NotificationRulesModel::load()
{
    if (m_stateFilePath.isEmpty())
        return false;

    const QFileInfo info(m_stateFilePath);
    if (!info.isSymLink() && !info.exists()) {
        m_fileText.reset();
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

    m_fileText = readText(m_stateFilePath);
    const auto array = m_fileText ? readRules(*m_fileText, m_stateFilePath) : std::nullopt;
    if (!array)
        return false;

    QList<Rule> loaded = parse(*array).rules;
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
    if (const auto text = readText(m_stateFilePath); text && text != m_fileText)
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
    const auto onDisk = text && !text->trimmed().isEmpty() ? readRules(*text, m_stateFilePath) : QJsonArray();
    if (!text) {
        qCWarning(lcNotificationRules) << "not replacing a rules file that cannot be read:" << m_stateFilePath;
        return std::unexpected(SaveError::NotSaved);
    }
    if (!onDisk || !parse(*onDisk).isComplete || !isRootKept(*text)) {
        qCWarning(lcNotificationRules) << "not replacing a rules file with a mistake:" << m_stateFilePath;
        return std::unexpected(SaveError::FaultyFile);
    }
    if (!text->trimmed().isEmpty() && text != m_fileText) {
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

} // namespace PhosphorShellNotifications
