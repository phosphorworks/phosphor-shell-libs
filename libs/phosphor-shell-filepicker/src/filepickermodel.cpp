// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellFilePicker/FilePickerModel.h>

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>

namespace PhosphorShellFilePicker {

namespace {

constexpr qint64 kMaxThumbnailBytes = 50LL * 1024LL * 1024LL;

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
    if (rawMode == QLatin1String("save") || rawMode == QLatin1String("folder")) {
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
    if (errDiff) {
        Q_EMIT lastErrorChanged();
    }
    if (entriesDiff) {
        Q_EMIT entriesChanged();
    }
    if (existsDiff) {
        Q_EMIT fileExistsChanged();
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
    return locale.toString(gb, 'f', gb < 10.0 ? 1 : 0) + QStringLiteral(" GB");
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
        {"videos", "Videos", "play", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)},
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

    QVariantList devicePlaces;
    const auto volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& volume : volumes) {
        const QString rootPath = QDir::cleanPath(volume.rootPath());
        if (rootPath.isEmpty() || rootPath == QLatin1String("/") || isSystemMountPath(rootPath)) {
            continue;
        }
        if (isPseudoFilesystem(volume.fileSystemType())) {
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
        if (seenPaths.contains(resolved)) {
            continue;
        }
        seenPaths.insert(resolved);
        QString label = volume.displayName().trimmed();
        if (label.isEmpty() || label == resolved) {
            label = info.fileName();
        }
        if (label.isEmpty()) {
            label = resolved;
        }
        devicePlaces.append(QVariantMap{
            {QStringLiteral("id"), QString(QStringLiteral("dev:") + resolved)},
            {QStringLiteral("text"), label},
            {QStringLiteral("icon"), QStringLiteral("disk")},
            {QStringLiteral("path"), resolved},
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
        std::sort(infos.begin(), infos.end(), [](const QFileInfo& a, const QFileInfo& b) {
            if (a.isDir() != b.isDir()) {
                return a.isDir();
            }
            const int cmp = QString::compare(a.fileName(), b.fileName(), Qt::CaseInsensitive);
            if (cmp != 0) {
                return cmp < 0;
            }
            return a.fileName() < b.fileName();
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
            if (m_mode == QLatin1String("folder")) {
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

} // namespace PhosphorShellFilePicker
