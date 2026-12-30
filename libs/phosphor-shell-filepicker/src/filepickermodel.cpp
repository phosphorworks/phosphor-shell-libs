// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellFilePicker/FilePickerModel.h>

#include <PhosphorNameOrder/NameCollator.h>

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QVariantMap>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>

namespace PhosphorShellFilePicker {

namespace {

constexpr qint64 kMaxThumbnailBytes = 50LL * 1024LL * 1024LL;
constexpr qint64 kMaxBookmarksBytes = 64LL * 1024LL;
constexpr int kMaxBookmarks = 64;

QString bookmarksFilePath()
{
    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME").trimmed();
    if (configHome.isEmpty() || !QDir::isAbsolutePath(configHome)) {
        configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    }
    if (configHome.isEmpty()) {
        return {};
    }
    return QDir(configHome).filePath(QStringLiteral("gtk-3.0/bookmarks"));
}

QString udisksBlockObjectPath(const QByteArray& deviceNode)
{
    if (!deviceNode.startsWith("/dev/")) {
        return {};
    }
    const QFileInfo devInfo(QFile::decodeName(deviceNode));
    const QString canonical = devInfo.canonicalFilePath();
    const QString resolved = canonical.isEmpty() ? devInfo.absoluteFilePath() : canonical;
    if (!resolved.startsWith(QLatin1String("/dev/"))) {
        return {};
    }
    const QString leaf = resolved.mid(5);
    if (leaf.isEmpty() || leaf.contains(QLatin1Char('/'))) {
        return {};
    }
    for (const QChar ch : leaf) {
        const ushort uc = ch.unicode();
        const bool ok = (uc >= 'A' && uc <= 'Z') || (uc >= 'a' && uc <= 'z') || (uc >= '0' && uc <= '9') || uc == '_';
        if (!ok) {
            return {};
        }
    }
    return QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + leaf;
}

bool sysfsBlockIsRemovable(const QByteArray& deviceNode)
{
    if (!deviceNode.startsWith("/dev/")) {
        return false;
    }
    const QFileInfo devInfo(QFile::decodeName(deviceNode));
    const QString canonical = devInfo.canonicalFilePath();
    const QString resolved = canonical.isEmpty() ? devInfo.absoluteFilePath() : canonical;
    if (!resolved.startsWith(QLatin1String("/dev/"))) {
        return false;
    }
    const QString leaf = resolved.mid(5);
    if (leaf.isEmpty() || leaf.contains(QLatin1Char('/'))) {
        return false;
    }
    const QFileInfo sysEntry(QStringLiteral("/sys/class/block/") + leaf);
    const QString sysDir = sysEntry.canonicalFilePath();
    if (sysDir.isEmpty()) {
        return false;
    }
    QByteArray content;
    if (FilePickerModel::readBoundedRegularFile(sysDir + QStringLiteral("/removable"), 64, &content,
                                                /*checkStatSize=*/false)) {
        return content.trimmed() == "1";
    }
    if (FilePickerModel::readBoundedRegularFile(QDir::cleanPath(sysDir + QStringLiteral("/../removable")), 64, &content,
                                                /*checkStatSize=*/false)) {
        return content.trimmed() == "1";
    }
    return false;
}

bool isPseudoFilesystem(const QByteArray& fsType)
{
    static const QSet<QByteArray> kPseudo{
        QByteArrayLiteral("autofs"),
        QByteArrayLiteral("binfmt_misc"),
        QByteArrayLiteral("bpf"),
        QByteArrayLiteral("cgroup"),
        QByteArrayLiteral("cgroup2"),
        QByteArrayLiteral("configfs"),
        QByteArrayLiteral("debugfs"),
        QByteArrayLiteral("devpts"),
        QByteArrayLiteral("devtmpfs"),
        QByteArrayLiteral("efivarfs"),
        QByteArrayLiteral("fuse.gvfsd-fuse"),
        QByteArrayLiteral("fuse.portal"),
        QByteArrayLiteral("fuse.snapfuse"),
        QByteArrayLiteral("fusectl"),
        QByteArrayLiteral("hugetlbfs"),
        QByteArrayLiteral("mqueue"),
        QByteArrayLiteral("nsfs"),
        QByteArrayLiteral("overlay"),
        QByteArrayLiteral("proc"),
        QByteArrayLiteral("pstore"),
        QByteArrayLiteral("ramfs"),
        QByteArrayLiteral("rpc_pipefs"),
        QByteArrayLiteral("securityfs"),
        QByteArrayLiteral("squashfs"),
        QByteArrayLiteral("sysfs"),
        QByteArrayLiteral("tmpfs"),
        QByteArrayLiteral("tracefs"),
    };
    return kPseudo.contains(fsType);
}

bool isSystemMountPath(const QString& rootPath)
{
    if (rootPath == QLatin1String("/run")
        || (rootPath.startsWith(QLatin1String("/run/")) && !rootPath.startsWith(QLatin1String("/run/media/")))) {
        return true;
    }
    static const QStringList kPrefixes{
        QStringLiteral("/boot"), QStringLiteral("/dev"),  QStringLiteral("/etc"),  QStringLiteral("/home"),
        QStringLiteral("/opt"),  QStringLiteral("/proc"), QStringLiteral("/root"), QStringLiteral("/snap"),
        QStringLiteral("/srv"),  QStringLiteral("/sys"),  QStringLiteral("/tmp"),  QStringLiteral("/usr"),
        QStringLiteral("/var"),
    };
    for (const QString& prefix : kPrefixes) {
        if (rootPath == prefix || rootPath.startsWith(prefix + QLatin1Char('/'))) {
            return true;
        }
    }
    return false;
}

bool isRasterImageMime(const QString& mimeName)
{
    static const QSet<QString> kRasterMimes{
        QStringLiteral("image/avif"),
        QStringLiteral("image/bmp"),
        QStringLiteral("image/gif"),
        QStringLiteral("image/heic"),
        QStringLiteral("image/heif"),
        QStringLiteral("image/jpeg"),
        QStringLiteral("image/jxl"),
        QStringLiteral("image/png"),
        QStringLiteral("image/tiff"),
        QStringLiteral("image/vnd.microsoft.icon"),
        QStringLiteral("image/webp"),
        QStringLiteral("image/x-icon"),
        QStringLiteral("image/x-portable-bitmap"),
        QStringLiteral("image/x-portable-graymap"),
        QStringLiteral("image/x-portable-pixmap"),
        QStringLiteral("image/x-xbitmap"),
        QStringLiteral("image/x-xpixmap"),
    };
    return kRasterMimes.contains(mimeName);
}

QString iconForEntry(bool isDir, bool isImage, const QString& mimeName)
{
    if (isDir) {
        return QStringLiteral("folder");
    }
    if (isImage) {
        return QStringLiteral("image");
    }
    if (mimeName.startsWith(QLatin1String("audio/"))) {
        return QStringLiteral("music");
    }
    if (mimeName.startsWith(QLatin1String("text/")) || mimeName.contains(QLatin1String("json"))
        || mimeName.contains(QLatin1String("xml")) || mimeName.contains(QLatin1String("script"))) {
        return QStringLiteral("code");
    }
    return QStringLiteral("file");
}

QString formatTimestamp(const QDateTime& modified)
{
    if (!modified.isValid()) {
        return {};
    }
    const QDate today = QDate::currentDate();
    const QDate date = modified.date();
    const QLocale locale = QLocale::c();
    if (date == today) {
        return QStringLiteral("Today ") + locale.toString(modified.time(), QStringLiteral("HH:mm"));
    }
    if (date == today.addDays(-1)) {
        return QStringLiteral("Yesterday");
    }
    if (date.year() == today.year()) {
        return locale.toString(date, QStringLiteral("MMM d"));
    }
    return locale.toString(date, QStringLiteral("yyyy-MM-dd"));
}

bool containsControlChars(const QString& text)
{
    for (const QChar ch : text) {
        const ushort code = ch.unicode();
        if (code < 0x20u || code == 0x7Fu) {
            return true;
        }
    }
    return false;
}

QString trimAsciiSpaces(const QString& text)
{
    qsizetype start = 0;
    qsizetype end = text.size();
    while (start < end && text.at(start) == QLatin1Char(' ')) {
        ++start;
    }
    while (end > start && text.at(end - 1) == QLatin1Char(' ')) {
        --end;
    }
    return text.mid(start, end - start);
}

struct CompiledFilter
{
    bool matchAll = true;
    QList<QRegularExpression> globs;
    QStringList mimePrefixes;
    QStringList mimeExact;

    [[nodiscard]] bool matches(const QString& fileName, const QString& mimeName, const QMimeDatabase& mimeDb) const
    {
        if (matchAll) {
            return true;
        }
        for (const QRegularExpression& rx : globs) {
            if (rx.match(fileName).hasMatch()) {
                return true;
            }
        }
        for (const QString& prefix : mimePrefixes) {
            if (mimeName.startsWith(prefix, Qt::CaseInsensitive)) {
                return true;
            }
        }
        if (!mimeExact.isEmpty() && !mimeName.isEmpty()) {
            const QMimeType resolved = mimeDb.mimeTypeForName(mimeName);
            for (const QString& target : mimeExact) {
                if (QString::compare(mimeName, target, Qt::CaseInsensitive) == 0) {
                    return true;
                }
                if (resolved.isValid() && resolved.inherits(target)) {
                    return true;
                }
            }
        }
        return false;
    }
};

CompiledFilter compileActiveFilter(const QList<FileFilter>& filters, int activeIndex)
{
    CompiledFilter compiled;
    if (filters.isEmpty()) {
        return compiled;
    }
    const int idx = std::clamp(activeIndex, 0, static_cast<int>(filters.size()) - 1);
    const FileFilter& active = filters.at(idx);
    if (active.rules.isEmpty()) {
        return compiled;
    }
    compiled.matchAll = false;
    for (const FilterRule& rule : active.rules) {
        if (rule.kind == FilterRule::Kind::Glob) {
            if (rule.pattern == QLatin1String("*")) {
                compiled.matchAll = true;
                return compiled;
            }
            compiled.globs.append(QRegularExpression::fromWildcard(rule.pattern, Qt::CaseInsensitive));
        } else {
            if (rule.pattern == QLatin1String("*/*")) {
                compiled.matchAll = true;
                return compiled;
            }
            if (rule.pattern.endsWith(QLatin1String("/*"))) {
                compiled.mimePrefixes.append(rule.pattern.left(rule.pattern.size() - 1));
            } else {
                compiled.mimeExact.append(rule.pattern);
            }
        }
    }
    return compiled;
}

QVariantList filtersToVariantList(const QList<FileFilter>& filters)
{
    QVariantList out;
    out.reserve(filters.size());
    for (const FileFilter& filter : filters) {
        QStringList patterns;
        QStringList mimeTypes;
        QVariantList rules;
        for (const FilterRule& rule : filter.rules) {
            if (rule.kind == FilterRule::Kind::Glob) {
                patterns.append(rule.pattern);
            } else {
                mimeTypes.append(rule.pattern);
            }
            rules.append(QVariantMap{
                {QStringLiteral("type"), static_cast<uint>(rule.kind)},
                {QStringLiteral("pattern"), rule.pattern},
            });
        }
        out.append(QVariantMap{
            {QStringLiteral("label"), filter.label},
            {QStringLiteral("patterns"), patterns},
            {QStringLiteral("mimeTypes"), mimeTypes},
            {QStringLiteral("rules"), rules},
        });
    }
    return out;
}

QList<FileFilter> parseVariantFilters(const QVariantList& rawFilters)
{
    QList<FileFilter> parsed;
    parsed.reserve(rawFilters.size());
    for (const QVariant& item : rawFilters) {
        FileFilter filter;
        if (item.metaType().id() == QMetaType::QString) {
            const QString text = item.toString().trimmed();
            if (text.isEmpty()) {
                continue;
            }
            filter.label = text;
            if (text.contains(QLatin1Char('/'))) {
                filter.rules.append(FilterRule{FilterRule::Kind::MimeType, text});
            } else {
                filter.rules.append(FilterRule{FilterRule::Kind::Glob, text});
            }
            parsed.append(filter);
            continue;
        }
        const QVariantMap map = item.toMap();
        filter.label = map.value(QStringLiteral("label")).toString();
        if (filter.label.isEmpty()) {
            filter.label = map.value(QStringLiteral("name")).toString();
        }
        if (filter.label.isEmpty()) {
            filter.label = map.value(QStringLiteral("text")).toString();
        }
        const QVariantList rawRules = map.value(QStringLiteral("rules")).toList();
        for (const QVariant& rawRule : rawRules) {
            const QVariantMap ruleMap = rawRule.toMap();
            const QString pattern = ruleMap.value(QStringLiteral("pattern")).toString().trimmed();
            if (pattern.isEmpty()) {
                continue;
            }
            const uint kindValue = ruleMap.value(QStringLiteral("type"), 0u).toUInt();
            const auto kind = kindValue == 1u ? FilterRule::Kind::MimeType : FilterRule::Kind::Glob;
            filter.rules.append(FilterRule{kind, pattern});
        }
        // Only fall back to patterns/mimeTypes when structured rules were not supplied,
        // so round-tripping setFilters(filters()) does not duplicate every rule.
        if (rawRules.isEmpty()) {
            for (const QString& pattern : map.value(QStringLiteral("patterns")).toStringList()) {
                const QString trimmed = pattern.trimmed();
                if (!trimmed.isEmpty()) {
                    filter.rules.append(FilterRule{FilterRule::Kind::Glob, trimmed});
                }
            }
            for (const QString& mime : map.value(QStringLiteral("mimeTypes")).toStringList()) {
                const QString trimmed = mime.trimmed();
                if (!trimmed.isEmpty()) {
                    filter.rules.append(FilterRule{FilterRule::Kind::MimeType, trimmed});
                }
            }
        }
        if (!filter.label.isEmpty() || !filter.rules.isEmpty()) {
            parsed.append(filter);
        }
    }
    return parsed;
}

QString normalizeMode(const QString& rawMode)
{
    if (rawMode == QLatin1String("save") || rawMode == QLatin1String("saveFiles")
        || rawMode == QLatin1String("folder")) {
        return rawMode;
    }
    return QStringLiteral("open");
}

} // namespace

FilePickerModel::FilePickerModel(QObject* parent)
    : QObject(parent)
{
}

FilePickerModel::~FilePickerModel() = default;

void FilePickerModel::ensureInitialized()
{
    if (m_initialized) {
        return;
    }
    m_initialized = true;
    const bool placesDiff = rebuildPlacesState();
    QString resolved;
    QString error;
    const QString home = QDir::homePath();
    if (home.isEmpty() || !resolveDirectory(home, &resolved, &error)) {
        if (!resolveDirectory(QStringLiteral("/"), &resolved, &error)) {
            resolved.clear();
        }
    }
    const bool pathDiff = (m_currentPath != resolved);
    m_currentPath = resolved;
    const bool crumbsDiff = rebuildBreadcrumbsState();
    const bool entriesDiff = rebuildEntriesState();
    const bool existsDiff = updateFileExistsState();
    const bool conflictsDiff = updateConflictingSaveFilesState();

    if (placesDiff) {
        Q_EMIT placesChanged();
    }
    if (pathDiff) {
        Q_EMIT currentPathChanged();
    }
    if (crumbsDiff) {
        Q_EMIT breadcrumbsChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
}

void FilePickerModel::configure(const QString& mode, const QList<FileFilter>& filters, int activeFilterIndex,
                                const QString& directory, const QString& fileName)
{
    m_initialized = true;
    const bool placesDiff = rebuildPlacesState();

    const QString normalizedMode = normalizeMode(mode);
    const bool modeDiff = (m_mode != normalizedMode);
    m_mode = normalizedMode;

    const int clamped = filters.isEmpty() ? 0 : std::clamp(activeFilterIndex, 0, static_cast<int>(filters.size()) - 1);
    const bool filtersDiff = (m_filters != filters);
    const bool indexDiff = (m_activeFilterIndex != clamped);
    m_filters = filters;
    m_filterList = filtersToVariantList(m_filters);
    m_activeFilterIndex = clamped;

    QString targetPath;
    QString unusedError;
    if (!directory.trimmed().isEmpty() && resolveDirectory(directory, &targetPath, &unusedError)) {
        // Use caller's requested directory.
    } else if (!m_currentPath.isEmpty() && resolveDirectory(m_currentPath, &targetPath, &unusedError)) {
        // Keep existing valid current path.
    } else if (const QString home = QDir::homePath();
               !home.isEmpty() && resolveDirectory(home, &targetPath, &unusedError)) {
        // Fall back to user home.
    } else {
        resolveDirectory(QStringLiteral("/"), &targetPath, &unusedError);
    }

    const bool pathDiff = (m_currentPath != targetPath);
    m_currentPath = targetPath;

    const bool nameDiff = (m_fileName != fileName);
    m_fileName = fileName;

    const bool errDiff = setLastErrorState({});
    const bool crumbsDiff = rebuildBreadcrumbsState();
    const bool entriesDiff = rebuildEntriesState();
    const bool existsDiff = updateFileExistsState();
    const bool conflictsDiff = updateConflictingSaveFilesState();

    if (errDiff) {
        Q_EMIT lastErrorChanged();
    }
    if (placesDiff) {
        Q_EMIT placesChanged();
    }
    if (modeDiff) {
        Q_EMIT modeChanged();
    }
    if (filtersDiff) {
        Q_EMIT filtersChanged();
    }
    if (indexDiff) {
        Q_EMIT activeFilterIndexChanged();
    }
    if (pathDiff) {
        Q_EMIT currentPathChanged();
    }
    if (crumbsDiff) {
        Q_EMIT breadcrumbsChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (nameDiff) {
        Q_EMIT fileNameChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
}

QString FilePickerModel::mode() const
{
    return m_mode;
}

void FilePickerModel::setMode(const QString& mode)
{
    const QString normalized = normalizeMode(mode);
    if (m_mode == normalized) {
        return;
    }
    m_mode = normalized;
    const bool entriesDiff = rebuildEntriesState();
    Q_EMIT modeChanged();
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
}

QString FilePickerModel::currentPath() const
{
    return m_currentPath;
}

void FilePickerModel::setCurrentPath(const QString& path)
{
    navigateTo(path);
}

QVariantList FilePickerModel::places() const
{
    return m_places;
}

QVariantList FilePickerModel::breadcrumbs() const
{
    return m_breadcrumbs;
}

QVariantList FilePickerModel::entries() const
{
    return m_entries;
}

QVariantList FilePickerModel::filters() const
{
    return m_filterList;
}

void FilePickerModel::setFilters(const QVariantList& filters)
{
    setStructuredFilters(parseVariantFilters(filters), 0);
}

QList<FileFilter> FilePickerModel::structuredFilters() const
{
    return m_filters;
}

void FilePickerModel::setStructuredFilters(const QList<FileFilter>& filters, int activeIndex)
{
    const int clamped = filters.isEmpty() ? 0 : std::clamp(activeIndex, 0, static_cast<int>(filters.size()) - 1);
    const bool filtersDiff = (m_filters != filters);
    const bool indexDiff = (m_activeFilterIndex != clamped);

    m_filters = filters;
    m_filterList = filtersToVariantList(m_filters);
    m_activeFilterIndex = clamped;

    const bool entriesDiff = (filtersDiff || indexDiff) ? rebuildEntriesState() : false;

    if (filtersDiff) {
        Q_EMIT filtersChanged();
    }
    if (indexDiff) {
        Q_EMIT activeFilterIndexChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
}

int FilePickerModel::activeFilterIndex() const
{
    return m_activeFilterIndex;
}

void FilePickerModel::setActiveFilterIndex(int index)
{
    const int clamped = m_filters.isEmpty() ? 0 : std::clamp(index, 0, static_cast<int>(m_filters.size()) - 1);
    if (m_activeFilterIndex == clamped) {
        return;
    }
    m_activeFilterIndex = clamped;
    const bool entriesDiff = rebuildEntriesState();
    Q_EMIT activeFilterIndexChanged();
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
}

QString FilePickerModel::fileName() const
{
    return m_fileName;
}

void FilePickerModel::setFileName(const QString& fileName)
{
    if (m_fileName == fileName) {
        return;
    }
    m_fileName = fileName;
    const bool existsDiff = updateFileExistsState();
    Q_EMIT fileNameChanged();
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
}

bool FilePickerModel::fileExists() const
{
    return m_fileExists;
}

QStringList FilePickerModel::saveFiles() const
{
    return m_saveFiles;
}

void FilePickerModel::setSaveFiles(const QStringList& fileNames)
{
    QStringList sanitized;
    sanitized.reserve(fileNames.size());
    for (const QString& raw : fileNames) {
        if (isValidEntryName(raw) && !sanitized.contains(raw)) {
            sanitized.append(raw);
        }
    }
    if (m_saveFiles == sanitized) {
        return;
    }
    m_saveFiles = std::move(sanitized);
    const bool conflictsDiff = updateConflictingSaveFilesState();
    Q_EMIT saveFilesChanged();
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
}

QStringList FilePickerModel::conflictingSaveFiles() const
{
    return m_conflictingSaveFiles;
}

bool FilePickerModel::showHidden() const
{
    return m_showHidden;
}

void FilePickerModel::setShowHidden(bool showHidden)
{
    if (m_showHidden == showHidden) {
        return;
    }
    m_showHidden = showHidden;
    const bool entriesDiff = rebuildEntriesState();
    Q_EMIT showHiddenChanged();
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
}

QString FilePickerModel::lastError() const
{
    return m_lastError;
}

bool FilePickerModel::resolveDirectory(const QString& path, QString* resolvedPath, QString* error) const
{
    QString target = path.trimmed();
    if (target.isEmpty()) {
        if (error) {
            *error = QStringLiteral("Path is empty");
        }
        return false;
    }
    if (target == QLatin1String("~")) {
        target = QDir::homePath();
    } else if (target.startsWith(QLatin1String("~/"))) {
        target = QDir::homePath() + target.mid(1);
    }

    if (!QDir::isAbsolutePath(target)) {
        if (m_currentPath.isEmpty()) {
            if (error) {
                *error = QStringLiteral("Path must be absolute");
            }
            return false;
        }
        target = QDir(m_currentPath).filePath(target);
    }

    const QFileInfo info(target);
    if (!info.exists()) {
        if (error) {
            *error = QStringLiteral("Folder does not exist");
        }
        return false;
    }
    if (!info.isDir()) {
        if (error) {
            *error = QStringLiteral("Path is not a folder");
        }
        return false;
    }
    if (!info.isReadable() || !info.isExecutable()) {
        if (error) {
            *error = QStringLiteral("Folder is not readable");
        }
        return false;
    }

    const QString canonical = info.canonicalFilePath();
    if (resolvedPath) {
        *resolvedPath = canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
    }
    return true;
}

bool FilePickerModel::navigateTo(const QString& path)
{
    QString resolved;
    QString error;
    if (!resolveDirectory(path, &resolved, &error)) {
        if (setLastErrorState(error)) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }

    bool placesDiff = false;
    if (!m_initialized) {
        m_initialized = true;
        placesDiff = rebuildPlacesState();
    }

    const bool errDiff = setLastErrorState({});
    const bool pathDiff = (m_currentPath != resolved);
    m_currentPath = resolved;
    const bool crumbsDiff = rebuildBreadcrumbsState();
    const bool entriesDiff = rebuildEntriesState();
    const bool existsDiff = updateFileExistsState();
    const bool conflictsDiff = updateConflictingSaveFilesState();

    if (errDiff) {
        Q_EMIT lastErrorChanged();
    }
    if (placesDiff) {
        Q_EMIT placesChanged();
    }
    if (pathDiff) {
        Q_EMIT currentPathChanged();
    }
    if (crumbsDiff) {
        Q_EMIT breadcrumbsChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
    return true;
}

bool FilePickerModel::createFolder(const QString& name)
{
    if (containsControlChars(name)) {
        if (setLastErrorState(QStringLiteral("Name cannot contain control characters"))) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }
    QString error;
    const QString trimmed = trimAsciiSpaces(name);
    if (!isValidEntryName(trimmed, &error)) {
        if (setLastErrorState(error)) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }
    if (m_currentPath.isEmpty()) {
        if (setLastErrorState(QStringLiteral("No current folder"))) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }

    QDir dir(m_currentPath);
    if (!dir.exists()) {
        if (setLastErrorState(QStringLiteral("Current folder does not exist"))) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }
    const QFileInfo existingInfo(dir.filePath(trimmed));
    if (existingInfo.exists() || existingInfo.isSymLink()) {
        if (setLastErrorState(QStringLiteral("A file or folder with that name already exists"))) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }
    if (!dir.mkdir(trimmed)) {
        if (setLastErrorState(QStringLiteral("Could not create folder"))) {
            Q_EMIT lastErrorChanged();
        }
        return false;
    }

    const bool errDiff = setLastErrorState({});
    const bool entriesDiff = rebuildEntriesState();
    const bool existsDiff = updateFileExistsState();
    const bool conflictsDiff = updateConflictingSaveFilesState();
    if (errDiff) {
        Q_EMIT lastErrorChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
    return true;
}

void FilePickerModel::refresh()
{
    if (!m_initialized) {
        ensureInitialized();
        return;
    }
    const bool placesDiff = rebuildPlacesState();
    const bool crumbsDiff = rebuildBreadcrumbsState();
    const bool entriesDiff = rebuildEntriesState();
    const bool existsDiff = updateFileExistsState();
    const bool conflictsDiff = updateConflictingSaveFilesState();

    if (placesDiff) {
        Q_EMIT placesChanged();
    }
    if (crumbsDiff) {
        Q_EMIT breadcrumbsChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
    }
    if (conflictsDiff) {
        Q_EMIT conflictingSaveFilesChanged();
    }
}

QString FilePickerModel::resolveSavePath(const QString& name) const
{
    if (m_currentPath.isEmpty() || containsControlChars(name)) {
        return {};
    }
    const QString trimmed = trimAsciiSpaces(name);
    if (!isValidEntryName(trimmed)) {
        return {};
    }
    return QDir(m_currentPath).filePath(trimmed);
}

QStringList FilePickerModel::conflictingFiles(const QStringList& fileNames) const
{
    QStringList conflicts;
    if (m_currentPath.isEmpty()) {
        return conflicts;
    }
    QDir dir(m_currentPath);
    QSet<QString> seen;
    for (const QString& raw : fileNames) {
        if (!isValidEntryName(raw) || seen.contains(raw)) {
            continue;
        }
        const QString target = dir.filePath(raw);
        const QFileInfo info(target);
        const bool exists = info.exists() ? !info.isDir() : info.isSymLink();
        if (exists) {
            seen.insert(raw);
            conflicts.append(raw);
        }
    }
    return conflicts;
}

bool FilePickerModel::ejectDevice(const QString& id)
{
    if (m_ejectingDevices.contains(id)) {
        return false;
    }
    const auto it = m_devices.constFind(id);
    if (it == m_devices.cend() || !it->ejectable) {
        const QString err = QStringLiteral("Device cannot be ejected");
        if (setLastErrorState(err)) {
            Q_EMIT lastErrorChanged();
        }
        Q_EMIT deviceEjectFailed(id, err);
        return false;
    }
    const QString objectPath = udisksBlockObjectPath(it->deviceNode);
    if (objectPath.isEmpty()) {
        const QString err = QStringLiteral("Device block path is not supported for eject");
        if (setLastErrorState(err)) {
            Q_EMIT lastErrorChanged();
        }
        Q_EMIT deviceEjectFailed(id, err);
        return false;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        const QString err = QStringLiteral("System D-Bus is unavailable");
        if (setLastErrorState(err)) {
            Q_EMIT lastErrorChanged();
        }
        Q_EMIT deviceEjectFailed(id, err);
        return false;
    }

    const QString mountPath = it->mountPath;
    m_ejectingDevices.insert(id);
    QDBusMessage msg =
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), objectPath,
                                       QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
    msg << QVariantMap{};

    QDBusPendingCall call = bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(call, this);
    const QPointer<FilePickerModel> guard(this);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, this, [guard, id, mountPath](QDBusPendingCallWatcher* w) {
            w->deleteLater();
            if (!guard) {
                return;
            }
            guard->m_ejectingDevices.remove(id);
            const QDBusReply<void> reply(*w);
            if (!reply.isValid()) {
                const QString err = reply.error().message().isEmpty() ? QStringLiteral("Could not eject device")
                                                                      : reply.error().message();
                if (guard->setLastErrorState(err)) {
                    Q_EMIT guard->lastErrorChanged();
                    if (!guard) {
                        return;
                    }
                }
                Q_EMIT guard->deviceEjectFailed(id, err);
                return;
            }
            if (guard->setLastErrorState({})) {
                Q_EMIT guard->lastErrorChanged();
                if (!guard) {
                    return;
                }
            }
            if (!mountPath.isEmpty()
                && (guard->m_currentPath == mountPath
                    || guard->m_currentPath.startsWith(mountPath + QLatin1Char('/')))) {
                const QString home = QDir::homePath();
                if (home.isEmpty() || !guard->navigateTo(home)) {
                    if (!guard) {
                        return;
                    }
                    (void)guard->navigateTo(QStringLiteral("/"));
                }
                if (!guard) {
                    return;
                }
            }
            guard->refresh();
            if (!guard) {
                return;
            }
            Q_EMIT guard->deviceEjected(id);
        });
    return true;
}

bool FilePickerModel::readBoundedRegularFile(const QString& path, qint64 maxBytes, QByteArray* out, bool checkStatSize)
{
    if (!out || path.isEmpty() || maxBytes <= 0) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        ::close(fd);
        return false;
    }
    if (checkStatSize && st.st_size > maxBytes) {
        ::close(fd);
        return false;
    }

    QByteArray buffer;
    buffer.reserve(static_cast<qsizetype>(std::min<qint64>(st.st_size, maxBytes)));
    char chunk[4096];
    while (true) {
        const qint64 remaining = maxBytes - static_cast<qint64>(buffer.size()) + 1;
        const auto toRead = static_cast<size_t>(std::min<qint64>(static_cast<qint64>(sizeof(chunk)), remaining));
        const ssize_t n = ::read(fd, chunk, toRead);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ::close(fd);
            return false;
        }
        if (n == 0) {
            break;
        }
        if (static_cast<qint64>(buffer.size()) + n > maxBytes) {
            ::close(fd);
            return false;
        }
        buffer.append(chunk, static_cast<qsizetype>(n));
    }
    ::close(fd);
    *out = std::move(buffer);
    return true;
}

bool FilePickerModel::isDisplayableMount(const QString& rootPath, const QByteArray& fsType)
{
    const QString cleaned = QDir::cleanPath(rootPath);
    if (cleaned.isEmpty() || cleaned == QLatin1String("/") || isSystemMountPath(cleaned)) {
        return false;
    }
    if (isPseudoFilesystem(fsType)) {
        return false;
    }
    return true;
}

bool FilePickerModel::isEjectableMount(const QString& rootPath, const QByteArray& device)
{
    const QString cleaned = QDir::cleanPath(rootPath);
    if (cleaned.startsWith(QLatin1String("/run/media/")) || cleaned.startsWith(QLatin1String("/media/"))) {
        return true;
    }
    return sysfsBlockIsRemovable(device);
}

bool FilePickerModel::isValidEntryName(const QString& name, QString* error)
{
    if (name.isEmpty()) {
        if (error) {
            *error = QStringLiteral("Name cannot be empty");
        }
        return false;
    }
    if (name == QLatin1String(".") || name == QLatin1String("..")) {
        if (error) {
            *error = QStringLiteral("Name cannot be . or ..");
        }
        return false;
    }
    for (const QChar ch : name) {
        const ushort code = ch.unicode();
        if (ch == QLatin1Char('/') || ch == QLatin1Char('\\')) {
            if (error) {
                *error = QStringLiteral("Name cannot contain path separators");
            }
            return false;
        }
        if (code < 0x20u || code == 0x7Fu) {
            if (error) {
                *error = QStringLiteral("Name cannot contain control characters");
            }
            return false;
        }
    }
    return true;
}

QString FilePickerModel::formatByteSize(qint64 bytes)
{
    if (bytes < 0) {
        return {};
    }
    const QLocale locale = QLocale::c();
    if (bytes < 1024) {
        return QString::number(bytes) + QStringLiteral(" B");
    }
    const double kb = static_cast<double>(bytes) / 1024.0;
    if (kb < 1024.0) {
        return locale.toString(kb, 'f', kb < 10.0 ? 1 : 0) + QStringLiteral(" KB");
    }
    const double mb = kb / 1024.0;
    if (mb < 1024.0) {
        return locale.toString(mb, 'f', mb < 10.0 ? 1 : 0) + QStringLiteral(" MB");
    }
    const double gb = mb / 1024.0;
    if (gb < 1024.0) {
        return locale.toString(gb, 'f', gb < 10.0 ? 1 : 0) + QStringLiteral(" GB");
    }
    const double tb = gb / 1024.0;
    return locale.toString(tb, 'f', tb < 10.0 ? 1 : 0) + QStringLiteral(" TB");
}

bool FilePickerModel::setLastErrorState(const QString& error)
{
    if (m_lastError == error) {
        return false;
    }
    m_lastError = error;
    return true;
}

bool FilePickerModel::rebuildPlacesState()
{
    QVariantList next;
    QHash<QString, DeviceEntry> nextDevices;
    QSet<QString> seenPaths;

    auto addPlace = [&](const QString& id, const QString& label, const QString& icon, const QString& rawPath) {
        if (rawPath.isEmpty()) {
            return;
        }
        const QFileInfo info(rawPath);
        if (!info.exists() || !info.isDir()) {
            return;
        }
        const QString canonical = info.canonicalFilePath();
        const QString resolved = canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
        if (seenPaths.contains(resolved)) {
            return;
        }
        seenPaths.insert(resolved);
        next.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("text"), label},
            {QStringLiteral("icon"), icon},
            {QStringLiteral("path"), resolved},
        });
    };

    QVariantList standardPlaces;
    const QString home = QDir::homePath();
    struct StandardEntry
    {
        const char* id;
        const char* label;
        const char* icon;
        QString path;
    };
    const QList<StandardEntry> candidates{
        {"home", "Home", "home", home},
        {"desktop", "Desktop", "screen", QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)},
        {"documents", "Documents", "file", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)},
        {"downloads", "Downloads", "download", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)},
        {"pictures", "Pictures", "image", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)},
        {"music", "Music", "music", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)},
        {"videos", "Videos", "camera", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)},
    };

    for (const StandardEntry& entry : candidates) {
        const qsizetype before = next.size();
        addPlace(QString::fromLatin1(entry.id), QString::fromLatin1(entry.label), QString::fromLatin1(entry.icon),
                 entry.path);
        if (next.size() > before) {
            standardPlaces.append(next.takeLast());
        }
    }

    if (!standardPlaces.isEmpty()) {
        next.append(QVariantMap{
            {QStringLiteral("heading"), true},
            {QStringLiteral("text"), QStringLiteral("Places")},
        });
        for (const QVariant& item : standardPlaces) {
            next.append(item);
        }
    }

    // Deduplicate devices against standard places and other devices, not against bookmarks,
    // so bookmarking a mounted drive never hides its ejectable Devices entry.
    QSet<QString> seenDevicePaths = seenPaths;

    QVariantList bookmarkPlaces;
    QByteArray bookmarksData;
    const QString bmPath = bookmarksFilePath();
    if (!bmPath.isEmpty() && readBoundedRegularFile(bmPath, kMaxBookmarksBytes, &bookmarksData)) {
        const QList<QByteArray> lines = bookmarksData.split('\n');
        for (QByteArray rawLine : lines) {
            if (bookmarkPlaces.size() >= kMaxBookmarks) {
                break;
            }
            if (rawLine.endsWith('\r')) {
                rawLine.chop(1);
            }
            const QString line = QString::fromUtf8(rawLine).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            const qsizetype sep = line.indexOf(QLatin1Char(' '));
            const QString uriStr = sep >= 0 ? line.left(sep) : line;
            const QString customLabel = sep >= 0 ? line.mid(sep + 1).trimmed() : QString();
            if (!uriStr.startsWith(QLatin1String("file://"))) {
                continue;
            }
            const QUrl url(uriStr, QUrl::StrictMode);
            if (!url.isValid() || !url.isLocalFile()) {
                continue;
            }
            const QString host = url.host();
            if (!host.isEmpty() && host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0) {
                continue;
            }
            const QString localPath = url.toLocalFile();
            if (localPath.isEmpty() || localPath.contains(QChar(0))) {
                continue;
            }
            const QFileInfo info(localPath);
            if (!info.exists() || !info.isDir() || !info.isReadable() || !info.isExecutable()) {
                continue;
            }
            const QString canonical = info.canonicalFilePath();
            const QString resolved = canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
            if (seenPaths.contains(resolved)) {
                continue;
            }
            seenPaths.insert(resolved);
            QString label = (!customLabel.isEmpty() && !containsControlChars(customLabel))
                ? customLabel
                : QFileInfo(resolved).fileName();
            if (label.isEmpty()) {
                label = resolved;
            }
            bookmarkPlaces.append(QVariantMap{
                {QStringLiteral("id"), QString(QStringLiteral("bookmark:") + resolved)},
                {QStringLiteral("text"), label},
                {QStringLiteral("icon"), QStringLiteral("folder")},
                {QStringLiteral("path"), resolved},
            });
        }
    }

    if (!bookmarkPlaces.isEmpty()) {
        next.append(QVariantMap{
            {QStringLiteral("heading"), true},
            {QStringLiteral("text"), QStringLiteral("Bookmarks")},
        });
        for (const QVariant& item : bookmarkPlaces) {
            next.append(item);
        }
    }

    QVariantList devicePlaces;
    const auto volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& volume : volumes) {
        const QString rootPath = QDir::cleanPath(volume.rootPath());
        if (!isDisplayableMount(rootPath, volume.fileSystemType())) {
            continue;
        }
        // Check path and filesystem type before isReady() to avoid blocking on autofs or gvfs mounts.
        if (!volume.isValid() || !volume.isReady()) {
            continue;
        }
        const QFileInfo info(rootPath);
        if (!info.exists() || !info.isDir() || !info.isReadable() || !info.isExecutable()) {
            continue;
        }
        const QString canonical = info.canonicalFilePath();
        const QString resolved = canonical.isEmpty() ? rootPath : canonical;
        if (seenDevicePaths.contains(resolved)) {
            continue;
        }
        seenDevicePaths.insert(resolved);
        QString label = volume.displayName().trimmed();
        if (label.isEmpty() || label == resolved) {
            label = info.fileName();
        }
        if (label.isEmpty()) {
            label = resolved;
        }
        const QString placeId = QStringLiteral("dev:") + resolved;
        const QByteArray deviceNode = volume.device();
        const bool ejectable = isEjectableMount(resolved, deviceNode);
        const qint64 totalBytes = volume.bytesTotal();
        const QString detail = totalBytes > 0 ? formatByteSize(totalBytes) : QString();
        nextDevices.insert(placeId, DeviceEntry{deviceNode, resolved, ejectable});
        devicePlaces.append(QVariantMap{
            {QStringLiteral("id"), placeId},
            {QStringLiteral("text"), label},
            {QStringLiteral("icon"), QStringLiteral("disk")},
            {QStringLiteral("path"), resolved},
            {QStringLiteral("detail"), detail},
            {QStringLiteral("ejectable"), ejectable},
        });
    }

    if (!devicePlaces.isEmpty()) {
        next.append(QVariantMap{
            {QStringLiteral("heading"), true},
            {QStringLiteral("text"), QStringLiteral("Devices")},
        });
        for (const QVariant& item : devicePlaces) {
            next.append(item);
        }
    }

    m_devices = std::move(nextDevices);
    if (m_places == next) {
        return false;
    }
    m_places = next;
    return true;
}

bool FilePickerModel::rebuildBreadcrumbsState()
{
    QVariantList next;
    if (m_currentPath.isEmpty()) {
        if (m_breadcrumbs.isEmpty()) {
            return false;
        }
        m_breadcrumbs.clear();
        return true;
    }

    const QFileInfo homeInfo(QDir::homePath());
    const QString homePath =
        homeInfo.canonicalFilePath().isEmpty() ? QDir::cleanPath(QDir::homePath()) : homeInfo.canonicalFilePath();

    if (!homePath.isEmpty() && (m_currentPath == homePath || m_currentPath.startsWith(homePath + QLatin1Char('/')))) {
        next.append(QVariantMap{
            {QStringLiteral("name"), QStringLiteral("Home")},
            {QStringLiteral("path"), homePath},
        });
        const QString relative = m_currentPath.mid(homePath.size());
        const QStringList segments = relative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString accum = homePath;
        for (const QString& segment : segments) {
            accum = QDir(accum).filePath(segment);
            next.append(QVariantMap{
                {QStringLiteral("name"), segment},
                {QStringLiteral("path"), accum},
            });
        }
    } else {
        next.append(QVariantMap{
            {QStringLiteral("name"), QStringLiteral("/")},
            {QStringLiteral("path"), QStringLiteral("/")},
        });
        const QStringList segments = m_currentPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString accum = QStringLiteral("/");
        for (const QString& segment : segments) {
            accum = QDir(accum).filePath(segment);
            next.append(QVariantMap{
                {QStringLiteral("name"), segment},
                {QStringLiteral("path"), accum},
            });
        }
    }

    if (m_breadcrumbs == next) {
        return false;
    }
    m_breadcrumbs = next;
    return true;
}

bool FilePickerModel::rebuildEntriesState()
{
    QVariantList next;
    if (!m_currentPath.isEmpty()) {
        QDir dir(m_currentPath);
        QDir::Filters dirFilters = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (m_showHidden) {
            dirFilters |= QDir::Hidden;
        }
        QFileInfoList infos = dir.entryInfoList(dirFilters);
        const QCollator collator = PhosphorNameOrder::nameCollator();
        std::sort(infos.begin(), infos.end(), [&collator](const QFileInfo& a, const QFileInfo& b) {
            if (a.isDir() != b.isDir()) {
                return a.isDir();
            }
            return PhosphorNameOrder::compareNames(collator, a.fileName(), b.fileName()) < 0;
        });

        QMimeDatabase mimeDb;
        const CompiledFilter compiledFilter = compileActiveFilter(m_filters, m_activeFilterIndex);
        next.reserve(infos.size());
        for (const QFileInfo& info : infos) {
            const bool isDir = info.isDir();
            const QString absPath = info.absoluteFilePath();
            QString mimeName;
            if (!isDir) {
                const bool sniffContent = info.suffix().isEmpty() && info.isFile() && info.isReadable();
                const auto matchMode = sniffContent ? QMimeDatabase::MatchDefault : QMimeDatabase::MatchExtension;
                mimeName = mimeDb.mimeTypeForFile(info, matchMode).name();
            }
            const bool isImage = !isDir && isRasterImageMime(mimeName);
            const QString thumbnail =
                (isImage && info.isFile() && info.isReadable() && info.size() > 0 && info.size() <= kMaxThumbnailBytes)
                ? QUrl::fromLocalFile(absPath).toString()
                : QString();

            bool selectable = true;
            if (m_mode == QLatin1String("folder") || m_mode == QLatin1String("saveFiles")) {
                selectable = isDir;
            } else if (!isDir) {
                selectable = compiledFilter.matches(info.fileName(), mimeName, mimeDb);
            }

            next.append(QVariantMap{
                {QStringLiteral("name"), info.fileName()},
                {QStringLiteral("path"), absPath},
                {QStringLiteral("isDir"), isDir},
                {QStringLiteral("isImage"), isImage},
                {QStringLiteral("thumbnail"), thumbnail},
                {QStringLiteral("size"), isDir ? QString() : formatByteSize(info.size())},
                {QStringLiteral("modified"), formatTimestamp(info.lastModified())},
                {QStringLiteral("selectable"), selectable},
                {QStringLiteral("icon"), iconForEntry(isDir, isImage, mimeName)},
            });
        }
    }

    if (m_entries == next) {
        return false;
    }
    m_entries = next;
    return true;
}

bool FilePickerModel::updateFileExistsState()
{
    bool exists = false;
    const QString target = resolveSavePath(m_fileName);
    if (!target.isEmpty()) {
        const QFileInfo info(target);
        exists = info.exists() ? !info.isDir() : info.isSymLink();
    }
    if (m_fileExists == exists) {
        return false;
    }
    m_fileExists = exists;
    return true;
}

bool FilePickerModel::updateConflictingSaveFilesState()
{
    const QStringList next = conflictingFiles(m_saveFiles);
    if (m_conflictingSaveFiles == next) {
        return false;
    }
    m_conflictingSaveFiles = next;
    return true;
}

} // namespace PhosphorShellFilePicker
