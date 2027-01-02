// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/ShellPalette.h>
#include <PhosphorTheme/WallpaperScheme.h>
#include <PhosphorFsLoader/SettingsFile.h>
#include <PhosphorFsLoader/SettingsFileWatcher.h>
#include "phosphortheme_logging.h"
#include "themecore.h"
#include <QDateTime>
#include <QDir>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QColor>
#include <QHash>
#include <QPointer>
#include <QQmlEngine>
#include <QImageReader>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSValue>
#include <QSaveFile>
#include <QLockFile>
#include <QSet>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <cerrno>
#include <unistd.h>

namespace PhosphorTheme {
namespace {
QString& singletonPathStorage()
{
    static QString path;
    return path;
}

const QHash<QString, QStringList>& enumSchema()
{
    static const QHash<QString, QStringList> kEnums{
        {QStringLiteral("trayIcons"), {QStringLiteral("symbolic"), QStringLiteral("color")}},
        {QStringLiteral("statsStyle"), {QStringLiteral("traces"), QStringLiteral("meters"), QStringLiteral("numbers")}},
        {QStringLiteral("statsMemoryUnit"), {QStringLiteral("percent"), QStringLiteral("used")}},
        {QStringLiteral("palette"),
         QStringList{QStringLiteral("spectrum"), QStringLiteral("wallpaper"), QStringLiteral("ember"),
                     QStringLiteral("library")}
             + ShellPalette::includedPalettes()},
        {QStringLiteral("paletteBeforeWallpaper"), QStringList{QStringLiteral("included"), QStringLiteral("library")}},
        {QStringLiteral("includedPalette"),
         QStringList{QStringLiteral("spectrum"), QStringLiteral("ember")} + ShellPalette::includedPalettes()},
        {QStringLiteral("accent"), ShellPalette::accentNames()},
        {QStringLiteral("wallpaperScheme"), WallpaperScheme::types()},
        {QStringLiteral("surfaceTint"), WallpaperScheme::tintLevels()},
        {QStringLiteral("material"), {QStringLiteral("glass"), QStringLiteral("solid")}},
        {QStringLiteral("colorMode"), {QStringLiteral("dark"), QStringLiteral("light")}},
        {QStringLiteral("edge"), {QStringLiteral("top"), QStringLiteral("bottom")}},
        {QStringLiteral("dockEdge"),
         {QStringLiteral("bottom"), QStringLiteral("top"), QStringLiteral("left"), QStringLiteral("right")}},
        {QStringLiteral("dockAutoHide"), {QStringLiteral("never"), QStringLiteral("dodge"), QStringLiteral("always")}},
        {QStringLiteral("appsScope"), {QStringLiteral("all"), QStringLiteral("workspace")}},
        {QStringLiteral("appsGrouping"), {QStringLiteral("app"), QStringLiteral("window")}},
        {QStringLiteral("density"), {QStringLiteral("comfortable"), QStringLiteral("compact")}},
        {QStringLiteral("notificationGrouping"), {QStringLiteral("app"), QStringLiteral("time")}},
        {QStringLiteral("lockLayout"), {QStringLiteral("split"), QStringLiteral("centered")}},
        {QStringLiteral("visualizer"),
         {QStringLiteral("ribbon"), QStringLiteral("bars"), QStringLiteral("halo"), QStringLiteral("off")}},
    };
    return kEnums;
}

struct NumberRange
{
    QLatin1StringView key;
    int minimum;
    int maximum;
};

// The settings that are a whole number.
constexpr std::array<NumberRange, 10> kNumberRanges{{
    {QLatin1StringView("barInset"), 6, 30},
    {QLatin1StringView("dockIconSize"), 32, 64},
    {QLatin1StringView("dockMagnify"), 100, 200},
    {QLatin1StringView("focusStop"), -1, 3},
    {QLatin1StringView("gap"), 0, 200},
    {QLatin1StringView("radius"), 4, 30},
    {QLatin1StringView("statsInterval"), 1, 10},
    {QLatin1StringView("statusLimit"), 2, 6},
    {QLatin1StringView("textScale"), 90, 115},
    {QLatin1StringView("trayLimit"), 0, 4},
}};

const NumberRange* numberRange(const QString& key) noexcept
{
    const auto it = std::ranges::find_if(kNumberRanges, [&key](const NumberRange& range) {
        return key == range.key;
    });
    return it == kNumberRanges.end() ? nullptr : &*it;
}

constexpr std::array<QLatin1StringView, 10> kStatusIds{
    QLatin1StringView("wifi"),    QLatin1StringView("audio"),      QLatin1StringView("bluetooth"),
    QLatin1StringView("battery"), QLatin1StringView("microphone"), QLatin1StringView("nightlight"),
    QLatin1StringView("focus"),   QLatin1StringView("airplane"),   QLatin1StringView("power"),
    QLatin1StringView("awake"),
};

constexpr std::array<QLatin1StringView, 5> kMetrics{
    QLatin1StringView("cpu"),     QLatin1StringView("gpu"),     QLatin1StringView("memory"),
    QLatin1StringView("network"), QLatin1StringView("storage"),
};

template<std::size_t Size>
QString namesOf(const std::array<QLatin1StringView, Size>& ids)
{
    QStringList names;
    for (const QLatin1StringView id : ids)
        names.append(id);
    return names.join(QLatin1StringView(", "));
}

int statusIdIndex(QStringView id) noexcept
{
    for (int i = 0; i < static_cast<int>(kStatusIds.size()); ++i) {
        if (id == kStatusIds[static_cast<std::size_t>(i)]) {
            return i;
        }
    }
    return -1;
}

int statsMetricIndex(QStringView metric) noexcept
{
    for (int i = 0; i < static_cast<int>(kMetrics.size()); ++i) {
        if (metric == kMetrics[static_cast<std::size_t>(i)]) {
            return i;
        }
    }
    return -1;
}

bool isValidStatusPolicy(QStringView value) noexcept
{
    return value == QLatin1StringView("always") || value == QLatin1StringView("auto")
        || value == QLatin1StringView("hidden");
}

bool isValidTrayPolicy(QStringView value) noexcept
{
    return value == QLatin1StringView("pinned") || value == QLatin1StringView("auto")
        || value == QLatin1StringView("overflow") || value == QLatin1StringView("hidden");
}

bool isValidWallpaperFit(QStringView value) noexcept
{
    return value == QLatin1StringView("fill") || value == QLatin1StringView("fit")
        || value == QLatin1StringView("stretch") || value == QLatin1StringView("center");
}

// A map of palette token names to color strings, as a library palette and
// each mode of the wallpaper palette hold.
bool validTokens(const QVariant& value, qsizetype& jsonUpperBound)
{
    if (value.metaType().id() != QMetaType::QVariantMap)
        return false;
    const auto tokens = value.toMap();
    if (tokens.size() > MaxPaletteTokens)
        return false;
    for (auto token = tokens.cbegin(); token != tokens.cend(); ++token) {
        if (!ThemeCore::isValidPaletteTokenName(token.key()) || token.value().metaType().id() != QMetaType::QString)
            return false;
        const QString colorText = token.value().toString();
        if (!QColor(colorText).isValid())
            return false;
        jsonUpperBound += 64 + (token.key().size() + colorText.size()) * 6;
    }
    return true;
}

// True when each entry of a tray setting is valid, and no icon is there twice.
bool hasValidTrayEntries(const QString& key, const QVariant& value)
{
    if (key == QLatin1String("trayOrder") && value.metaType().id() == QMetaType::QVariantList) {
        const auto list = value.toList();
        QSet<QString> seen;
        for (const auto& entry : list) {
            const QString name = entry.toString();
            if (entry.metaType().id() != QMetaType::QString || !ThemeCore::isValidTrayPreferenceKey(name))
                return false;
            seen.insert(name);
        }
        return list.size() <= 256 && seen.size() == list.size();
    }
    if (key == QLatin1String("trayVisibility") && value.metaType().id() == QMetaType::QVariantMap) {
        const auto policies = value.toMap();
        for (auto policy = policies.cbegin(); policy != policies.cend(); ++policy) {
            if (!ThemeCore::isValidTrayPreferenceKey(policy.key())
                || policy.value().metaType().id() != QMetaType::QString
                || !isValidTrayPolicy(policy.value().toString()))
                return false;
        }
        return policies.size() <= 256;
    }
    return false;
}

struct PresetSignature
{
    QLatin1StringView name;
    QLatin1StringView palette;
    QLatin1StringView colorMode;
    QLatin1StringView material;
    QLatin1StringView density;
    int radius;
    bool glow;
    bool media;
    QLatin1StringView edge;
};

constexpr std::array<PresetSignature, 3> kPresetSignatures{{
    {QLatin1StringView("phosphor"), QLatin1StringView("spectrum"), QLatin1StringView("dark"),
     QLatin1StringView("glass"), QLatin1StringView("comfortable"), 18, true, true, QLatin1StringView("top")},
    {QLatin1StringView("paper"), QLatin1StringView("wallpaper"), QLatin1StringView("light"), QLatin1StringView("solid"),
     QLatin1StringView("comfortable"), 24, false, true, QLatin1StringView("top")},
    {QLatin1StringView("ember"), QLatin1StringView("ember"), QLatin1StringView("dark"), QLatin1StringView("solid"),
     QLatin1StringView("compact"), 8, false, false, QLatin1StringView("bottom")},
}};

// `values` with each change from `before` to `after`. A setting that `after`
// does not hold goes, so it takes its default.
QVariantMap withChanges(QVariantMap values, const QVariantMap& before, const QVariantMap& after)
{
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        if (!before.contains(it.key()) || before.value(it.key()) != it.value())
            values[it.key()] = it.value();
    }
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        if (!after.contains(it.key()))
            values.remove(it.key());
    }
    // One choice in two settings: the mode of the shell, or the one of the
    // system.
    static const QString kMode = QStringLiteral("colorMode");
    static const QString kFollows = QStringLiteral("followSystemColorScheme");
    if (before.value(kMode) != after.value(kMode) || before.value(kFollows) != after.value(kFollows)) {
        for (const QString& key : {kMode, kFollows}) {
            if (after.contains(key))
                values[key] = after.value(key);
        }
    }
    return values;
}

QVariantMap buildPresetMap(const PresetSignature& sig, const QVariantMap& base)
{
    QVariantMap next = base;
    next[QStringLiteral("palette")] = QString(sig.palette);
    next[QStringLiteral("colorMode")] = QString(sig.colorMode);
    next[QStringLiteral("material")] = QString(sig.material);
    next[QStringLiteral("density")] = QString(sig.density);
    next[QStringLiteral("radius")] = sig.radius;
    next[QStringLiteral("glow")] = sig.glow;
    next[QStringLiteral("media")] = sig.media;
    next[QStringLiteral("edge")] = QString(sig.edge);
    return next;
}

} // namespace
void AppearanceStore::setSingletonPath(const QString& path)
{
    singletonPathStorage() = path;
}
QString AppearanceStore::singletonPath()
{
    return singletonPathStorage();
}
AppearanceStore* AppearanceStore::create(QQmlEngine*, QJSEngine*)
{
    static QPointer<AppearanceStore> instance;
    if (!instance)
        instance = new AppearanceStore(qApp);
    QQmlEngine::setObjectOwnership(instance, QQmlEngine::CppOwnership);
    return instance;
}

QVariantMap AppearanceStore::defaults()
{
    static const QVariantMap kDefaults{
        {QStringLiteral("uiFont"), QString()},
        {QStringLiteral("monoFont"), QString()},
        {QStringLiteral("barLayout"),
         QVariantMap{{QStringLiteral("left"),
                      QVariantList{QVariantList{QStringLiteral("launcher"), QStringLiteral("workspaces"),
                                                QStringLiteral("placementmap"), QStringLiteral("focusedapp")}}},
                     {QStringLiteral("center"), QVariantList{QVariantList{QStringLiteral("clock")}}},
                     {QStringLiteral("right"),
                      QVariantList{QVariantList{QStringLiteral("media"), QStringLiteral("tray"),
                                                QStringLiteral("systemmetrics"), QStringLiteral("controlcenter"),
                                                QStringLiteral("notification"), QStringLiteral("power")}}}}},
        {QStringLiteral("wallpapers"), QVariantMap{}},
        {QStringLiteral("paletteScreen"), QString()},
        {QStringLiteral("wallpaperColors"),
         QVariantList{QStringLiteral("#919dcc"), QStringLiteral("#aca0d7"), QStringLiteral("#c0a5bd"),
                      QStringLiteral("#d4b8b5")}},
        {QStringLiteral("accent"), QStringLiteral("blue")},
        {QStringLiteral("focusStop"), -1},
        {QStringLiteral("textScale"), 100},
        {QStringLiteral("barInset"), 12},
        {QStringLiteral("palette"), QStringLiteral("spectrum")},
        {QStringLiteral("includedPalette"), QStringLiteral("spectrum")},
        {QStringLiteral("paletteBeforeWallpaper"), QStringLiteral("included")},
        {QStringLiteral("libraryPaletteName"), QString()},
        {QStringLiteral("libraryPalette"), QVariantMap{}},
        {QStringLiteral("libraryPaletteFormat"), ShellPalette::LibraryPaletteFormat},
        {QStringLiteral("wallpaperScheme"), QStringLiteral("auto")},
        {QStringLiteral("surfaceTint"), QStringLiteral("medium")},
        {QStringLiteral("wallpaperPalette"), QVariantMap{}},
        {QStringLiteral("wallpaperTraits"), QVariantMap{}},
        {QStringLiteral("material"), QStringLiteral("glass")},
        {QStringLiteral("followSystemColorScheme"), false},
        {QStringLiteral("colorMode"), QStringLiteral("dark")},
        {QStringLiteral("edge"), QStringLiteral("top")},
        {QStringLiteral("drawerFused"), true},
        {QStringLiteral("dockEnabled"), false},
        {QStringLiteral("dockEdge"), QStringLiteral("bottom")},
        {QStringLiteral("dockIconSize"), 40},
        {QStringLiteral("dockMagnify"), 140},
        {QStringLiteral("dockAutoHide"), QStringLiteral("never")},
        {QStringLiteral("dockDownloads"), true},
        {QStringLiteral("dockTrash"), true},
        {QStringLiteral("appsScope"), QStringLiteral("all")},
        {QStringLiteral("appsGrouping"), QStringLiteral("app")},
        {QStringLiteral("appsNames"), true},
        {QStringLiteral("appsIndicators"), true},
        {QStringLiteral("appsFocusPill"), true},
        {QStringLiteral("appsBadges"), true},
        {QStringLiteral("appsCounts"), true},
        {QStringLiteral("appsLively"), true},
        {QStringLiteral("appsLines"), true},
        {QStringLiteral("pinnedApps"), QVariantList{}},
        {QStringLiteral("density"), QStringLiteral("comfortable")},
        {QStringLiteral("radius"), 18},
        // The gap between windows: a copy of the value of the compositor,
        // which the host keeps the same. It is no part of a look.
        {QStringLiteral("gap"), 8},
        {QStringLiteral("glow"), true},
        {QStringLiteral("motion"), true},
        {QStringLiteral("media"), true},
        {QStringLiteral("notificationGrouping"), QStringLiteral("app")},
        {QStringLiteral("notificationPreviews"), true},
        {QStringLiteral("lockLayout"), QStringLiteral("centered")},
        {QStringLiteral("lockMedia"), false},
        {QStringLiteral("lockNotifications"), true},
        {QStringLiteral("statsStyle"), QStringLiteral("numbers")},
        {QStringLiteral("statsMetrics"), QVariantList{QStringLiteral("cpu")}},
        {QStringLiteral("statsMemoryUnit"), QStringLiteral("percent")},
        {QStringLiteral("statsInterval"), 2},
        {QStringLiteral("statsGpuId"), QString()},
        {QStringLiteral("trayIcons"), QStringLiteral("symbolic")},
        {QStringLiteral("trayLimit"), 2},
        {QStringLiteral("trayAttention"), false},
        {QStringLiteral("trayOrder"), QVariantList{}},
        {QStringLiteral("trayVisibility"), QVariantMap{}},
        {QStringLiteral("statusOrder"),
         QVariantList{QStringLiteral("focus"), QStringLiteral("awake"), QStringLiteral("wifi"), QStringLiteral("audio"),
                      QStringLiteral("battery"), QStringLiteral("bluetooth"), QStringLiteral("microphone"),
                      QStringLiteral("power"), QStringLiteral("nightlight"), QStringLiteral("airplane")}},
        {QStringLiteral("statusVisibility"),
         QVariantMap{{QStringLiteral("wifi"), QStringLiteral("always")},
                     {QStringLiteral("audio"), QStringLiteral("always")},
                     {QStringLiteral("bluetooth"), QStringLiteral("auto")},
                     {QStringLiteral("battery"), QStringLiteral("auto")},
                     {QStringLiteral("microphone"), QStringLiteral("auto")},
                     {QStringLiteral("nightlight"), QStringLiteral("hidden")},
                     {QStringLiteral("focus"), QStringLiteral("auto")},
                     {QStringLiteral("awake"), QStringLiteral("auto")},
                     {QStringLiteral("airplane"), QStringLiteral("auto")},
                     {QStringLiteral("power"), QStringLiteral("auto")}}},
        {QStringLiteral("statusLimit"), 4},
        {QStringLiteral("statusBatteryPercent"), false},
        {QStringLiteral("visualizer"), QStringLiteral("bars")}};
    return kDefaults;
}
namespace {
// A saved palette that the shell can use: it has a name, a surface and a primary.
bool isCompleteLibraryPalette(const QVariantMap& settings)
{
    const auto tokens = settings.value(QStringLiteral("libraryPalette")).toMap();
    return !settings.value(QStringLiteral("libraryPaletteName")).toString().trimmed().isEmpty()
        && tokens.contains(QStringLiteral("surface")) && tokens.contains(QStringLiteral("primary"));
}
}
struct AppearanceStore::FileRead
{
    FileState state = FileState::Missing;
    QByteArray bytes;
    // The settings of the file in the current keys, before sanitize().
    QVariantMap settings;
    // Only for NotSettings and Unreadable.
    PhosphorFsLoader::SettingsFileMistake mistake;

    bool isUsable() const
    {
        return state == FileState::Missing || state == FileState::Read;
    }
};
namespace {
// "line 12: a comma is missing", or only the reason.
QString mistakeText(const PhosphorFsLoader::SettingsFileMistake& mistake)
{
    if (mistake.line <= 0)
        return mistake.reason;
    return AppearanceStore::tr("line %1: %2").arg(mistake.line).arg(mistake.reason);
}
}
AppearanceStore::AppearanceStore(QObject* parent)
    : AppearanceStore(singletonPath(), parent)
{
    if (m_path.isEmpty())
        qCWarning(lcPhosphorTheme) << "AppearanceStore: no singleton path is set, so appearance settings are not saved";
}
AppearanceStore::AppearanceStore(const QString& path, QObject* parent)
    : QObject(parent)
    , m_path(path)
    , m_values(defaults())
{
    if (!path.isEmpty()) {
        m_previewLock = std::make_unique<QLockFile>(path + QStringLiteral(".preview.lock"));
        m_previewLock->setStaleLockTime(0);
        const FileRead read = readFile(path);
        if (!read.isUsable()) {
            // The file stays as it is: a write would put defaults over every
            // choice of the user. A write refuses until the file is readable.
            m_unreadable = true;
            m_neverRead = true;
            m_mistake = mistakeText(read.mistake);
            failUnreadable(m_mistake);
        } else {
            QStringList dropped;
            if (read.state == FileState::Read)
                m_values = sanitize(read.settings, &dropped);
            adoptLoad(dropped, read.bytes);
            m_fileBytes = read.bytes;
        }
    }
    m_fileValues = m_values;
    refreshDerived();
}
AppearanceStore::~AppearanceStore()
{
    if (m_previewLock && m_previewLock->isLocked())
        QFile::remove(m_path + QStringLiteral(".preview"));
}
QVariantMap AppearanceStore::effectiveValues(const QString& path, bool* previewActive)
{
    if (previewActive)
        *previewActive = false;
    const QString lockPath = path + QStringLiteral(".preview.lock");
    if (QFileInfo::exists(lockPath)) {
        QLockFile lock(lockPath);
        lock.setStaleLockTime(0);
        if (!lock.tryLock() && lock.error() == QLockFile::LockFailedError) {
            const FileRead preview = readFile(path + QStringLiteral(".preview"));
            if (preview.state == FileState::Read) {
                if (previewActive)
                    *previewActive = true;
                return sanitize(preview.settings);
            }
        }
    }
    const FileRead read = readFile(path);
    return read.state == FileState::Read ? sanitize(read.settings) : defaults();
}
QVariantMap AppearanceStore::paletteFor(const QVariantMap& settings) const
{
    auto merged = m_values;
    for (auto it = settings.cbegin(); it != settings.cend(); ++it)
        merged[it.key()] = it.value();
    QVariantMap validated;
    return ShellPalette::fromSettings(validate(merged, validated) ? validated : m_values).toVariant();
}
bool AppearanceStore::validate(const QVariantMap& values, QVariantMap& result)
{
    result = defaults();
    const auto& enums = enumSchema();
    QSet<QString> trayKeys;
    qsizetype variableJsonUpperBound = 0;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const auto defaultIt = result.constFind(it.key());
        if (defaultIt == result.constEnd())
            return false;
        const auto enumIt = enums.constFind(it.key());
        if (enumIt != enums.constEnd()) {
            if (it.value().metaType().id() != QMetaType::QString || !enumIt.value().contains(it.value().toString()))
                return false;
        } else if (it.key() == QLatin1String("libraryPaletteName")) {
            if (it.value().metaType().id() != QMetaType::QString
                || !ThemeCore::isPrintableLimited(it.value().toString(), 80))
                return false;
        } else if (it.key() == QLatin1String("libraryPalette")) {
            if (!validTokens(it.value(), variableJsonUpperBound))
                return false;
        } else if (it.key() == QLatin1String("libraryPaletteFormat")) {
            // upgrade() rewrites an older format, so only the current one stays.
            const auto type = it.value().metaType().id();
            if ((type != QMetaType::Int && type != QMetaType::LongLong && type != QMetaType::Double)
                || it.value().toDouble() != ShellPalette::LibraryPaletteFormat)
                return false;
        } else if (it.key() == QLatin1String("wallpaperPalette")) {
            // The roles that matugen gave for a wallpaper: an empty map, or a
            // "dark" and a "light" token map with the wallpaper ("path"), the
            // scheme type setting ("scheme") and the type that matugen made
            // ("type", which "auto" chose).
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto modes = it.value().toMap();
            const QString source = modes.value(QStringLiteral("path")).toString();
            if (!modes.isEmpty()
                && (modes.size() != 5 || !validTokens(modes.value(QStringLiteral("dark")), variableJsonUpperBound)
                    || !validTokens(modes.value(QStringLiteral("light")), variableJsonUpperBound)
                    || modes.value(QStringLiteral("path")).metaType().id() != QMetaType::QString || source.size() > 4096
                    || !QFileInfo(source).isAbsolute()
                    || modes.value(QStringLiteral("scheme")).metaType().id() != QMetaType::QString
                    || !WallpaperScheme::types().contains(modes.value(QStringLiteral("scheme")).toString())
                    || modes.value(QStringLiteral("type")).metaType().id() != QMetaType::QString
                    || modes.value(QStringLiteral("type")).toString() == QLatin1String("auto")
                    || !WallpaperScheme::types().contains(modes.value(QStringLiteral("type")).toString())))
                return false;
            variableJsonUpperBound += 128 + source.size() * 6;
        } else if (it.key() == QLatin1String("wallpaperTraits")) {
            // What the shell measured on a wallpaper: an empty map, or its
            // "path", its mean "luminance", and the luminance of its darkest
            // and lightest pixels ("luminanceLow", "luminanceHigh").
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto traits = it.value().toMap();
            const QString source = traits.value(QStringLiteral("path")).toString();
            const auto validLuminance = [&traits](const QString& key) {
                const auto type = traits.value(key).metaType().id();
                const double number = traits.value(key).toDouble();
                return (type == QMetaType::Int || type == QMetaType::Double || type == QMetaType::LongLong)
                    && std::isfinite(number) && number >= 0 && number <= 1;
            };
            if (!traits.isEmpty()
                && ((traits.size() != 2 && traits.size() != 4)
                    || traits.value(QStringLiteral("path")).metaType().id() != QMetaType::QString
                    || source.size() > 4096 || !QFileInfo(source).isAbsolute()
                    || !validLuminance(QStringLiteral("luminance"))
                    || (traits.size() == 4
                        && (!validLuminance(QStringLiteral("luminanceLow"))
                            || !validLuminance(QStringLiteral("luminanceHigh"))
                            || traits.value(QStringLiteral("luminanceLow")).toDouble()
                                > traits.value(QStringLiteral("luminanceHigh")).toDouble()))))
                return false;
            // Three numbers of up to 24 characters each, their keys and the
            // indentation, besides the path.
            variableJsonUpperBound += 256 + source.size() * 6;
        } else if (it.key() == QLatin1String("statusOrder")) {
            if (it.value().metaType().id() != QMetaType::QVariantList)
                return false;
            const auto list = it.value().toList();
            if (list.size() != qsizetype(kStatusIds.size()))
                return false;
            uint16_t seenMask = 0;
            for (const auto& entry : list) {
                if (entry.metaType().id() != QMetaType::QString)
                    return false;
                const int idx = statusIdIndex(entry.toString());
                if (idx < 0 || (seenMask & (1u << idx)) != 0u)
                    return false;
                seenMask |= static_cast<uint16_t>(1u << idx);
            }
        } else if (it.key() == QLatin1String("statusVisibility")) {
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto policies = it.value().toMap();
            auto normalized = defaultIt.value().toMap();
            for (auto policy = policies.cbegin(); policy != policies.cend(); ++policy) {
                if (statusIdIndex(policy.key()) < 0 || policy.value().metaType().id() != QMetaType::QString
                    || !isValidStatusPolicy(policy.value().toString()))
                    return false;
                normalized[policy.key()] = policy.value();
            }
            result[it.key()] = normalized;
            continue;
        } else if (it.key() == QLatin1String("trayOrder")) {
            if (it.value().metaType().id() != QMetaType::QVariantList)
                return false;
            const auto list = it.value().toList();
            if (list.size() > 256)
                return false;
            QSet<QString> seen;
            seen.reserve(list.size());
            for (const auto& entry : list) {
                if (entry.metaType().id() != QMetaType::QString)
                    return false;
                const auto key = entry.toString();
                if (!ThemeCore::isValidTrayPreferenceKey(key) || seen.contains(key))
                    return false;
                seen.insert(key);
                trayKeys.insert(key);
                variableJsonUpperBound += 32 + key.size() * 6;
            }
        } else if (it.key() == QLatin1String("trayVisibility")) {
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto policies = it.value().toMap();
            if (policies.size() > 256)
                return false;
            for (auto policy = policies.cbegin(); policy != policies.cend(); ++policy) {
                if (!ThemeCore::isValidTrayPreferenceKey(policy.key())
                    || policy.value().metaType().id() != QMetaType::QString)
                    return false;
                const QString policyValue = policy.value().toString();
                if (!isValidTrayPolicy(policyValue))
                    return false;
                trayKeys.insert(policy.key());
                variableJsonUpperBound += 48 + (policy.key().size() + policyValue.size()) * 6;
            }
        } else if (it.key() == QLatin1String("statsMetrics")) {
            if (it.value().metaType().id() != QMetaType::QVariantList)
                return false;
            const auto metrics = it.value().toList();
            if (metrics.isEmpty() || metrics.size() > 3)
                return false;
            uint8_t seenMask = 0;
            for (const auto& metric : metrics) {
                if (metric.metaType().id() != QMetaType::QString)
                    return false;
                const int idx = statsMetricIndex(metric.toString());
                if (idx < 0 || (seenMask & (1u << idx)) != 0u)
                    return false;
                seenMask |= static_cast<uint8_t>(1u << idx);
            }
        } else if (it.key() == QLatin1String("statsGpuId")) {
            if (it.value().metaType().id() != QMetaType::QString || !ThemeCore::isValidGpuId(it.value().toString()))
                return false;
        } else if (it.key() == QLatin1String("wallpapers")) {
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto wallpapers = it.value().toMap();
            if (wallpapers.size() > 32)
                return false;
            static const QString kFit = QStringLiteral("fit");
            static const QString kPath = QStringLiteral("path");
            for (auto wall = wallpapers.cbegin(); wall != wallpapers.cend(); ++wall) {
                const auto entry = wall.value().toMap();
                if (wall.key().size() > 128 || entry.size() != 2)
                    return false;
                const auto pathIt = entry.constFind(kPath);
                const auto fitIt = entry.constFind(kFit);
                if (pathIt == entry.constEnd() || fitIt == entry.constEnd()
                    || pathIt.value().metaType().id() != QMetaType::QString
                    || fitIt.value().metaType().id() != QMetaType::QString)
                    return false;
                const QString pathText = pathIt.value().toString();
                if (pathText.size() > 4096 || !QFileInfo(pathText).isAbsolute()
                    || !isValidWallpaperFit(fitIt.value().toString()))
                    return false;
                variableJsonUpperBound += 128 + (wall.key().size() + pathText.size()) * 6;
            }
        } else if (it.key() == QLatin1String("paletteScreen")) {
            if (it.value().metaType().id() != QMetaType::QString || it.value().toString().size() > 128)
                return false;
            variableJsonUpperBound += it.value().toString().size() * 6;
        } else if (it.key() == QLatin1String("wallpaperColors")) {
            if (it.value().metaType().id() != QMetaType::QVariantList)
                return false;
            const auto colors = it.value().toList();
            if (colors.size() != 4)
                return false;
            for (const auto& color : colors) {
                if (color.metaType().id() != QMetaType::QString)
                    return false;
                const QString colorText = color.toString();
                if (!QColor(colorText).isValid())
                    return false;
                variableJsonUpperBound += 32 + colorText.size() * 6;
            }
        } else if (it.key() == QLatin1String("barLayout")) {
            if (it.value().metaType().id() != QMetaType::QVariantMap)
                return false;
            const auto layout = it.value().toMap();
            if (layout.size() != 3 || !layout.contains(QStringLiteral("center"))
                || !layout.contains(QStringLiteral("left")) || !layout.contains(QStringLiteral("right")))
                return false;
            QSet<QString> seen;
            seen.reserve(24);
            for (const auto& region : layout) {
                if (region.metaType().id() != QMetaType::QVariantList)
                    return false;
                const auto regionList = region.toList();
                if (regionList.size() > 24)
                    return false;
                for (const auto& group : regionList) {
                    if (group.metaType().id() != QMetaType::QVariantList)
                        return false;
                    const auto groupList = group.toList();
                    if (groupList.isEmpty())
                        return false;
                    for (const auto& id : groupList) {
                        if (id.metaType().id() != QMetaType::QString)
                            return false;
                        const QString idText = id.toString();
                        if (!ThemeCore::isValidBarWidgetId(idText) || seen.contains(idText) || seen.size() >= 24)
                            return false;
                        seen.insert(idText);
                    }
                }
            }
        } else if (it.key() == QLatin1String("pinnedApps")) {
            if (it.value().metaType().id() != QMetaType::QVariantList)
                return false;
            const auto list = it.value().toList();
            if (list.size() > 64)
                return false;
            QSet<QString> seen;
            seen.reserve(list.size());
            for (const auto& entry : list) {
                if (entry.metaType().id() != QMetaType::QString)
                    return false;
                const QString idText = entry.toString();
                if (idText.trimmed().isEmpty() || idText != idText.trimmed()
                    || !ThemeCore::isPrintableLimited(idText, 128) || seen.contains(idText))
                    return false;
                seen.insert(idText);
                variableJsonUpperBound += 32 + idText.size() * 6;
            }
        } else if (it.key() == QLatin1String("uiFont") || it.key() == QLatin1String("monoFont")) {
            if (it.value().metaType().id() != QMetaType::QString
                || !ThemeCore::isPrintableLimited(it.value().toString(), 80))
                return false;
        } else if (defaultIt.value().metaType().id() == QMetaType::Bool) {
            if (it.value().metaType().id() != QMetaType::Bool)
                return false;
        } else {
            const auto type = it.value().metaType().id();
            if (type != QMetaType::Int && type != QMetaType::Double && type != QMetaType::LongLong)
                return false;
            const double number = it.value().toDouble();
            const NumberRange* const range = numberRange(it.key());
            if (!range || !std::isfinite(number) || std::floor(number) != number || number < range->minimum
                || number > range->maximum)
                return false;
            result[it.key()] = int(number);
            continue;
        }
        result[it.key()] = it.value();
    }
    if (trayKeys.size() > 256)
        return false;
    if (result.value(QStringLiteral("palette")).toString() == QLatin1String("library")
        && !isCompleteLibraryPalette(result))
        return false;
    // The included palette that "Library" goes back to is the one in use, or the last one that was.
    const QString palette = result.value(QStringLiteral("palette")).toString();
    if (palette != QLatin1String("library") && palette != QLatin1String("wallpaper"))
        result[QStringLiteral("includedPalette")] = palette;
    // "previous" goes back to the kind of palette in use before the one of the wallpaper.
    if (palette != QLatin1String("wallpaper"))
        result[QStringLiteral("paletteBeforeWallpaper")] =
            palette == QLatin1String("library") ? QStringLiteral("library") : QStringLiteral("included");
    // Keep every accepted setting document within the reader's 64 KiB limit.
    // Fixed keys plus barLayout cannot exceed 12 KiB, so skip serializing
    // JSON when the strict worst-case size bound already fits under 64 KiB.
    constexpr qsizetype kFixedJsonUpperBound = 12000;
    if (kFixedJsonUpperBound + variableJsonUpperBound <= 65536) {
        return true;
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                     {QStringLiteral("settings"), QJsonObject::fromVariantMap(result)}})
               .toJson()
               .size()
        <= 65536;
}
std::expected<void, QString> AppearanceStore::checkSetting(const QString& key, const QVariant& value)
{
    if (!defaults().contains(key))
        return std::unexpected(tr("There is no setting \"%1\".").arg(someNames({key})));
    QVariantMap ignored;
    if (validate({{key, value}}, ignored))
        return {};
    if (const auto choices = enumSchema().constFind(key); choices != enumSchema().constEnd()) {
        // "library" is a palette, but it needs the saved one beside it.
        if (value.metaType().id() == QMetaType::QString && choices->contains(value.toString()))
            return {};
        return std::unexpected(tr("%1 must be one of: %2.").arg(key, choices->join(QStringLiteral(", "))));
    }
    if (const NumberRange* const range = numberRange(key))
        return std::unexpected(
            tr("%1 must be a whole number from %2 to %3.").arg(key).arg(range->minimum).arg(range->maximum));
    if (defaults().value(key).metaType().id() == QMetaType::Bool)
        return std::unexpected(tr("%1 must be true or false.").arg(key));
    if (key == QLatin1String("uiFont") || key == QLatin1String("monoFont"))
        return std::unexpected(tr("%1 must be text with the name of a font family, at most 80 characters.").arg(key));
    if (key == QLatin1String("statsMetrics"))
        return std::unexpected(
            tr("%1 must be a list of one to three different metrics of: %2.").arg(key, namesOf(kMetrics)));
    if (key == QLatin1String("statusOrder"))
        return std::unexpected(tr("%1 must be a list with each of these one time: %2.").arg(key, namesOf(kStatusIds)));
    if (key == QLatin1String("statusVisibility"))
        return std::unexpected(
            tr("%1 must be an object that gives always, auto or hidden to some of: %2.").arg(key, namesOf(kStatusIds)));
    // Each entry is valid, so only the size of the file is left.
    if (hasValidTrayEntries(key, value))
        return std::unexpected(tr("%1 holds too much data.").arg(key));
    if (key == QLatin1String("trayVisibility"))
        return std::unexpected(
            tr("%1 must be an object that gives pinned, auto, overflow or hidden to tray icons, such "
               "as \"id:Example\", 256 at most. A name has at most 512 characters.")
                .arg(key));
    if (key == QLatin1String("trayOrder"))
        return std::unexpected(
            tr("%1 must be a list of different tray icons, such as \"id:Example\", 256 at most. A name has at most 512 "
               "characters.")
                .arg(key));
    if (key == QLatin1String("pinnedApps"))
        return std::unexpected(
            tr("%1 must be a list of different app IDs, 64 at most. An ID has at most 128 characters, and no space "
               "at its start or end.")
                .arg(key));
    if (key == QLatin1String("barLayout"))
        return std::unexpected(
            tr("%1 must be an object with left, center and right. Each is a list of groups of widget IDs. No group is "
               "empty, a widget is there one time at most, and there are 24 widgets at most. An ID has at most 80 "
               "characters: letters, digits, \"_\", \".\" and \"-\", and no sign is the first one.")
                .arg(key));
    if (key == QLatin1String("statsGpuId"))
        return std::unexpected(
            tr("%1 must be text with at most 80 characters: letters, digits, \"_\", \".\", \":\" and \"-\".").arg(key));
    if (key == QLatin1String("libraryPaletteName"))
        return std::unexpected(tr("%1 must be text with at most 80 characters.").arg(key));
    if (key == QLatin1String("libraryPalette"))
        return std::unexpected(
            tr("%1 must be an object that gives colors, such as \"#336699\", to roles of a palette, %2 at most. A role "
               "starts with a lowercase letter and has at most 64 characters: lowercase letters, digits and \"_\".")
                .arg(key)
                .arg(MaxPaletteTokens));
    return std::unexpected(tr("The value of %1 is not valid.").arg(key));
}
namespace {
QString libraryPaletteRule()
{
    return AppearanceStore::tr(
        "The palette \"library\" needs a saved palette with a name, a surface and a primary color.");
}
QString trayIconsRule()
{
    return AppearanceStore::tr("trayOrder and trayVisibility must have 256 different tray icons together at most.");
}
QString dataRule()
{
    return AppearanceStore::tr("The appearance settings hold too much data.");
}
}
QStringList AppearanceStore::whyDropped(const QVariantMap& settings, const QStringList& dropped)
{
    QStringList reasons;
    for (const QString& key : dropped) {
        if (!defaults().contains(key)) {
            reasons.append(tr("there is no setting \"%1\"").arg(someNames({key})));
            continue;
        }
        const auto checked = checkSetting(key, settings.value(key));
        QString reason;
        if (!checked)
            reason = checked.error();
        // The value is good, but not beside the other ones.
        else if (key == QLatin1String("palette"))
            reason = libraryPaletteRule();
        else if (key == QLatin1String("trayOrder") || key == QLatin1String("trayVisibility"))
            reason = trayIconsRule();
        else
            reason = dataRule();
        if (reason.endsWith(u'.'))
            reason.chop(1);
        reasons.append(reason);
    }
    return reasons;
}
QString AppearanceStore::whyInvalid(const QVariantMap& values)
{
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (const auto checked = checkSetting(it.key(), it.value()); !checked)
            return checked.error();
    }
    if (values.value(QStringLiteral("palette")).toString() == QLatin1String("library")
        && !isCompleteLibraryPalette(values))
        return libraryPaletteRule();
    QSet<QString> trayKeys;
    for (const auto& entry : values.value(QStringLiteral("trayOrder")).toList())
        trayKeys.insert(entry.toString());
    for (const auto& key : values.value(QStringLiteral("trayVisibility")).toMap().keys())
        trayKeys.insert(key);
    if (trayKeys.size() > 256)
        return trayIconsRule();
    return dataRule();
}
bool AppearanceStore::fail(const QString& error)
{
    if (m_error != error) {
        m_error = error;
        Q_EMIT errorChanged();
    }
    return false;
}
namespace {
// The order of the status icons in a file from a shell with other icons, for the icons of this one: the
// known icons keep their order, and a new icon goes after the one that it follows by default.
void adoptStatusOrder(QVariantMap& settings)
{
    static const QString kOrder = QStringLiteral("statusOrder");
    if (settings.value(kOrder).metaType().id() != QMetaType::QVariantList)
        return;
    const auto saved = settings.value(kOrder).toList();
    QVariantList order;
    for (const auto& entry : saved) {
        // Not an order: validate() refuses it.
        if (entry.metaType().id() != QMetaType::QString)
            return;
        if (statusIdIndex(entry.toString()) >= 0 && !order.contains(entry))
            order.append(entry);
    }
    qsizetype next = 0;
    const auto standard = AppearanceStore::defaults().value(kOrder).toList();
    for (const auto& id : standard) {
        const auto index = order.indexOf(id);
        if (index < 0)
            order.insert(next, id);
        next = (index < 0 ? next : index) + 1;
    }
    settings[kOrder] = order;
}
// The choices for the icons that this shell does not have go.
void adoptStatusVisibility(QVariantMap& settings)
{
    static const QString kVisibility = QStringLiteral("statusVisibility");
    if (settings.value(kVisibility).metaType().id() != QMetaType::QVariantMap)
        return;
    auto policies = settings.value(kVisibility).toMap();
    policies.removeIf([](const auto& policy) {
        return statusIdIndex(policy.key()) < 0;
    });
    settings[kVisibility] = policies;
}
void adoptStatusIcons(QVariantMap& settings)
{
    adoptStatusOrder(settings);
    adoptStatusVisibility(settings);
}
}
QVariantMap AppearanceStore::sanitize(const QVariantMap& saved, QStringList* dropped, const QVariantMap* current)
{
    QVariantMap settings = saved;
    adoptStatusIcons(settings);
    QVariantMap result;
    if (validate(settings, result))
        return result;
    // One bad value (a hand edit, or a cache of an older version) costs only
    // that value: it takes its default, and the other choices stay. Each
    // value is checked with the values kept before it, in this order: the
    // values that need no other value, the tray visibility before the tray
    // order (both count toward one limit), the library palette and its name
    // before the palette that names them, and last the caches that the app
    // makes again, so that the size limit drops a cache before a choice.
    static const QStringList kLast{QStringLiteral("trayVisibility"), QStringLiteral("trayOrder"),
                                   QStringLiteral("libraryPalette"), QStringLiteral("libraryPaletteName"),
                                   QStringLiteral("palette"),        QStringLiteral("wallpaperPalette"),
                                   QStringLiteral("wallpaperTraits")};
    QStringList order;
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (!kLast.contains(it.key()))
            order.append(it.key());
    }
    for (const QString& key : kLast) {
        if (settings.contains(key))
            order.append(key);
    }
    QVariantMap kept;
    QVariantMap checked;
    const auto keepIfValid = [&kept, &checked](const QString& key, const QVariant& value) {
        QVariantMap candidate = kept;
        candidate.insert(key, value);
        if (!validate(candidate, checked))
            return false;
        kept = std::move(candidate);
        return true;
    };
    QStringList refused;
    for (const QString& key : std::as_const(order)) {
        if (!keepIfValid(key, settings.value(key)))
            refused.append(key);
    }
    if (current) {
        const bool hasUnknownName = std::ranges::any_of(refused, [](const QString& key) {
            return !defaults().contains(key);
        });
        if (hasUnknownName) {
            // One of the missing settings can have the wrong name.
            for (auto it = current->cbegin(); it != current->cend(); ++it) {
                if (!settings.contains(it.key()) && !kLast.contains(it.key()))
                    keepIfValid(it.key(), it.value());
            }
        }
        for (const QString& key : kLast) {
            if (hasUnknownName && !settings.contains(key) && current->contains(key))
                keepIfValid(key, current->value(key));
        }
        // The palette "library" of the file is good again after its colors
        // took the ones from before.
        refused.removeIf([&](const QString& key) {
            if (keepIfValid(key, settings.value(key)))
                return true;
            if (current->contains(key))
                keepIfValid(key, current->value(key));
            return false;
        });
    }
    if (dropped)
        dropped->append(refused);
    if (!validate(kept, result))
        result = defaults();
    return result;
}
AppearanceStore::FileRead AppearanceStore::readFile(const QString& path)
{
    FileRead read;
    // A directory is not a file of the user, and a write cannot replace it.
    QFile file(path);
    if (!file.exists() || QFileInfo(path).isDir())
        return read;
    if (!file.open(QIODevice::ReadOnly)) {
        read.state = FileState::Unreadable;
        read.mistake.reason = tr("the file cannot be opened");
        return read;
    }
    read.bytes = file.read(65537);
    if (read.bytes.size() > 65536) {
        read.state = FileState::NotSettings;
        read.mistake.reason = tr("the file has more than 64 KiB");
        return read;
    }
    const auto root = PhosphorFsLoader::parseSettings(read.bytes);
    if (!root) {
        read.state = FileState::Unreadable;
        read.mistake = root.error();
        return read;
    }
    if (root->value(QStringLiteral("version")).toInt() != 1) {
        read.state = FileState::NotSettings;
        read.mistake.reason = tr("version must be 1");
        return read;
    }
    const auto settings = root->value(QStringLiteral("settings"));
    if (!settings.isObject()) {
        read.state = FileState::NotSettings;
        read.mistake.reason = tr("settings must be an object");
        return read;
    }
    read.settings = upgrade(settings.toObject().toVariantMap());
    read.state = FileState::Read;
    return read;
}
QString AppearanceStore::unreadableMessage(const QString& reason) const
{
    return tr("The appearance settings file cannot be read (%1), so it is not overwritten. Fix or remove %2.")
        .arg(reason, m_path);
}
bool AppearanceStore::failUnreadable(const QString& reason)
{
    m_fileError = unreadableMessage(reason);
    return fail(m_fileError);
}
void AppearanceStore::clearFileError()
{
    // Another error can be the newer one.
    const QString fileError = std::exchange(m_fileError, QString());
    if (!fileError.isEmpty() && m_error == fileError)
        fail(QString());
}
QString AppearanceStore::settingLabel(const QString& key)
{
    // "surfaceTint" reads "surface tint".
    QString label;
    for (const QChar c : key) {
        if (c.isUpper() && !label.isEmpty())
            label += u' ';
        label += c.toLower();
    }
    return label;
}
bool AppearanceStore::validName(const QString& name)
{
    return !name.trimmed().isEmpty() && name.size() <= 60 && std::all_of(name.cbegin(), name.cend(), [](QChar c) {
        return c.isPrint();
    });
}
QString AppearanceStore::someNames(const QStringList& names)
{
    // The names come from a file: a name that is not valid shows as a
    // placeholder, and the others are cut at about 40 characters. About
    // three names show, then "and N more".
    QStringList shown;
    for (qsizetype i = 0; i < std::min<qsizetype>(names.size(), 3); ++i) {
        const QString& name = names.at(i);
        if (!validName(name))
            shown.append(tr("a name that cannot be shown"));
        else
            shown.append(name.size() > 40 ? name.left(39) + QChar(0x2026) : name);
    }
    if (names.size() <= 3)
        return shown.join(QStringLiteral(", "));
    return tr("%1 and %n more", nullptr, int(names.size() - 3)).arg(shown.join(QStringLiteral(", ")));
}
void AppearanceStore::adoptLoad(const QStringList& dropped, const QByteArray& bytes)
{
    // Only the state: the caller emits noticeChanged when the notice changed.
    m_dropped = dropped;
    m_original = dropped.isEmpty() ? QByteArray() : bytes;
    m_backup.clear();
    m_noticeUnkept = false;
    m_copyError.clear();
    if (dropped.isEmpty())
        restoreNotice();
    for (const QString& key : dropped) {
        if (defaults().contains(key))
            qCWarning(lcPhosphorTheme) << "AppearanceStore: the saved value of" << key
                                       << (m_watcher ? "is not valid, so it does not count"
                                                     : "is not valid, so it takes its default");
        else
            qCWarning(lcPhosphorTheme) << "AppearanceStore: the saved setting" << key
                                       << "is not known, so it is left out";
    }
}
QString AppearanceStore::noticePath() const
{
    return m_path + QStringLiteral(".notice");
}
void AppearanceStore::keepNotice() const
{
    QSaveFile file(noticePath());
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("copy"), QFileInfo(m_backup).fileName()},
                                                 {QStringLiteral("settings"), QJsonArray::fromStringList(m_dropped)}})
                           .toJson(QJsonDocument::Compact);
    // The save of the settings goes on: without this file, only the next
    // start does not show the notice.
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        qCWarning(lcPhosphorTheme) << "AppearanceStore: cannot keep the notice for the next start:"
                                   << file.errorString();
}
void AppearanceStore::restoreNotice()
{
    QFile file(noticePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    // The settings file has at most 65536 bytes. An escape can make a name in
    // it six times as long here.
    const QJsonObject kept = QJsonDocument::fromJson(file.read(8 * 65536)).object();
    file.close();
    const QString copy = kept.value(QLatin1String("copy")).toString();
    const QString copyPath = m_path + copy.sliced(std::min(copy.size(), QFileInfo(m_path).fileName().size()));
    QStringList settings;
    for (const QJsonValue& key : kept.value(QLatin1String("settings")).toArray()) {
        if (key.isString())
            settings.append(key.toString());
    }
    // Only a copy beside the settings file, and only while it is there.
    if (settings.isEmpty() || !copy.startsWith(QFileInfo(m_path).fileName() + u'.') || copy.contains(u'/')
        || !QFileInfo(copyPath).isFile()) {
        QFile::remove(noticePath());
        return;
    }
    m_dropped = settings;
    m_backup = copyPath;
}
QString AppearanceStore::notice() const
{
    if (m_dropped.isEmpty())
        return {};
    QStringList labels;
    for (const QString& key : m_dropped)
        labels.append(settingLabel(key));
    const QString names = someNames(labels);
    if (!m_copyError.isEmpty() && !m_original.isEmpty())
        return tr("Some saved appearance settings are not valid or not known, so they were reset or dropped: %1. "
                  "A copy of the original file could not be kept (%2). The file still has their saved values, "
                  "and the next change tries the copy again.")
            .arg(names, m_copyError);
    if (!m_copyError.isEmpty())
        return tr("Some saved appearance settings are not valid or not known, so they were reset or dropped: %1. "
                  "A copy of the original file could not be kept (%2), so their saved values are lost.")
            .arg(names, m_copyError);
    if (m_backup.isEmpty())
        return tr("Some saved appearance settings are not valid or not known, so they were reset or dropped: %1. "
                  "The next change keeps a copy of the file.")
            .arg(names);
    return tr("Some saved appearance settings are not valid or not known, so they were reset or dropped: %1. "
              "A copy of the original file is %2.")
        .arg(names, m_backup);
}
void AppearanceStore::noticeIfChanged(const QString& before)
{
    if (notice() != before)
        Q_EMIT noticeChanged();
}
QString AppearanceStore::keepCopy(const QString& path, const QByteArray& bytes, QString* error)
{
    // A copy of its own for each cleaned load, so a later copy never
    // replaces one that the user has not seen. The name holds the UTC time to
    // the millisecond and a counter, so that the order of the names is the
    // order of the copies, also when daylight saving time ends. The last
    // three stay.
    const QFileInfo info(path);
    const QString stamp =
        path + u'.' + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) + u'-';
    const auto numbered = [&stamp](int n) {
        return stamp + QStringLiteral("%1.bak").arg(n, 3, 10, QChar(u'0'));
    };
    // The counter goes on after the highest one of this time, also when the
    // prune removed a lower one: a new copy never sorts before an older one.
    const QString prefix = QFileInfo(stamp).fileName();
    int n = 0;
    // Every copy, filtered by name: the name of the file is no glob, and can
    // have the characters of one ([, * or ?).
    for (const QString& name : info.absoluteDir().entryList({QStringLiteral("*.bak")}, QDir::Files)) {
        if (!name.startsWith(prefix))
            continue;
        bool ok = false;
        const int used = QStringView(name).sliced(prefix.size(), name.size() - prefix.size() - 4).toInt(&ok);
        if (ok)
            n = std::max(n, used + 1);
    }
    const QString copyPath = numbered(n);
    QSaveFile copy(copyPath);
    if (!copy.open(QIODevice::WriteOnly) || copy.write(bytes) != bytes.size() || !copy.commit()) {
        if (error)
            *error = copy.errorString();
        return {};
    }
    // Only the copies of this function count: a copy that the user made,
    // such as appearance.json.mine.bak, stays. The new copy always stays,
    // also when the clock went back.
    const QRegularExpression ours(QStringLiteral("^") + QRegularExpression::escape(info.fileName())
                                  + QStringLiteral("\\.\\d{8}-\\d{6}-\\d{3}-\\d{3,}\\.bak$"));
    const QString copyName = QFileInfo(copyPath).fileName();
    QDir directory = info.absoluteDir();
    QStringList older;
    for (const QString& name :
         directory.entryList({QStringLiteral("*.bak")}, QDir::Files, QDir::Name | QDir::Reversed)) {
        if (name != copyName && ours.match(name).hasMatch())
            older.append(name);
    }
    for (qsizetype i = 2; i < older.size(); ++i)
        directory.remove(older.at(i));
    return copyPath;
}
std::optional<AppearanceStore::Merged> AppearanceStore::mergedWithFile(const QVariantMap& values)
{
    const FileRead read = readFile(m_path);
    if (!read.isUsable()) {
        failUnreadable(mistakeText(read.mistake));
        return std::nullopt;
    }
    // A file that is gone can come back in a moment, because some editors
    // remove it before they write it. onFileRemoved() is for one that stays
    // away.
    if (read.state == FileState::Missing)
        return Merged{.values = values, .message = {}};
    if (read.bytes == m_fileBytes) {
        // The wrong values from the start, when the watch could not tell
        // them before this write replaces them.
        const bool isUntold = !m_original.isEmpty() && !m_hasFollowed;
        return Merged{.values = values, .message = isUntold ? wrongValuesMessage(read, m_dropped) : QString()};
    }
    QStringList dropped;
    const QVariantMap file = sanitize(read.settings, &dropped, &m_fileValues);
    QVariantMap wanted = withChanges(file, m_fileValues, values);
    QVariantMap merged;
    if (!validate(wanted, merged)) {
        // The palette "library" of the store, and a file that has no saved
        // palette any more.
        for (const QString& key : {QStringLiteral("libraryPalette"), QStringLiteral("libraryPaletteName"),
                                   QStringLiteral("libraryPaletteFormat")})
            wanted[key] = values.value(key);
        if (!validate(wanted, merged)) {
            fail(whyInvalid(wanted));
            return std::nullopt;
        }
    }
    const QString message = wrongValuesMessage(read, dropped);
    adoptLoad(dropped, read.bytes);
    return Merged{.values = merged, .message = message};
}
QString AppearanceStore::wrongValuesMessage(const FileRead& read, const QStringList& dropped) const
{
    if (dropped.isEmpty())
        return {};
    // At the start, the store has no value from before.
    const bool isStart = m_neverRead || (!m_hasFollowed && read.bytes == m_fileBytes);
    return PhosphorFsLoader::settingsFileMessage(m_path, whyDropped(read.settings, dropped),
                                                 isStart ? PhosphorFsLoader::SettingsFallback::Defaults
                                                         : PhosphorFsLoader::SettingsFallback::Current);
}
void AppearanceStore::tellPendingMistake()
{
    if (m_isFileHeld || m_editing)
        return;
    const QStringList messages = std::exchange(m_pendingMistakes, {});
    for (const QString& message : messages)
        Q_EMIT fileMistake(message);
}
std::optional<QVariantMap> AppearanceStore::write(const QVariantMap& values)
{
    // A mutator loads a file that is readable again before it builds its
    // change (takeFileChanges), so only a file that is still unreadable
    // comes here with the flag. write() emits no signal but the one of the
    // error: the caller emits after it has published the values.
    // During a hold or a preview, the store does not know that the user
    // corrected it. So with a watch, the merge below reads the file again.
    if (m_unreadable && !m_watcher) {
        failUnreadable(m_mistake);
        return std::nullopt;
    }
    // A store without a file keeps its values in memory only.
    if (m_path.isEmpty())
        return values;
    QVariantMap merged = values;
    QString message;
    if (m_watcher) {
        auto wanted = mergedWithFile(values);
        if (!wanted)
            return std::nullopt;
        merged = std::move(wanted->values);
        message = std::move(wanted->message);
    }
    if (!m_original.isEmpty()) {
        // A copy that fails does not stop the save. The original bytes stay
        // until a save replaces the file, so a save that also fails tries the
        // copy again the next time, and the notice says that the dropped
        // values, the only content that the save loses, are lost only then.
        QString error;
        const QString copy = keepCopy(m_path, m_original, &error);
        if (copy.isEmpty()) {
            m_copyError = error.isEmpty() ? tr("unknown error") : error;
        } else {
            m_original.clear();
            m_backup = copy;
            m_copyError.clear();
            m_noticeUnkept = true;
        }
    }
    const QByteArray document = documentOf(merged);
    if (!writeDocument(m_path, document))
        return std::nullopt;
    // Only now: until a save works, the file itself tells the next start which
    // values are not valid, and the user can still correct them there.
    if (std::exchange(m_noticeUnkept, false))
        keepNotice();
    m_original.clear();
    // The file has no mistake now, so the watch does not tell the old one.
    if (!message.isEmpty())
        m_pendingMistakes.append(message);
    m_unreadable = false;
    if (m_isFileHeld && merged != values) {
        // The other changes of the file wait for the end of the hold.
        m_fileBytes.reset();
        m_fileValues = values;
        return values;
    }
    m_neverRead = false;
    m_fileBytes = document;
    m_fileValues = merged;
    return merged;
}
bool AppearanceStore::takeFileChanges()
{
    m_saveProblem = SaveProblem::NoProblem;
    // A preview takes the changes of the file when it is applied or ends.
    if (m_editing || (!m_unreadable && !m_watcher))
        return true;
    // write() merges the changes of a held file.
    if (m_isFileHeld && m_watcher && !m_unreadable)
        return true;
    const FileRead read = readFile(m_path);
    if (!read.isUsable()) {
        m_unreadable = true;
        m_mistake = mistakeText(read.mistake);
        return failUnreadable(m_mistake);
    }
    if (m_isFileHeld && m_watcher)
        return true;
    if (m_watcher && read.state == FileState::Missing) {
        // As in mergedWithFile(): the watch tells when it stays away.
        m_unreadable = false;
        m_neverRead = false;
        clearFileError();
        return true;
    }
    if (!m_unreadable && read.bytes == m_fileBytes) {
        clearFileError();
        return true;
    }
    if (const QString message = adoptFile(read); m_watcher && !message.isEmpty()) {
        m_isMistakeTold = true;
        Q_EMIT fileMistake(message);
    }
    return true;
}
QString AppearanceStore::adoptFile(const FileRead& read)
{
    const QString before = notice();
    QStringList dropped;
    const QVariantMap values =
        read.state == FileState::Read ? sanitize(read.settings, &dropped, &m_values) : defaults();
    const QString message = wrongValuesMessage(read, dropped);
    adoptLoad(dropped, read.bytes);
    // All the state first, then the signals: a handler that changes a
    // setting finds a readable store with the values of the file.
    m_fileBytes = read.bytes;
    m_fileValues = values;
    m_neverRead = false;
    // Its message is made, so a handler that writes makes no second one.
    m_hasFollowed = m_watcher != nullptr;
    const bool wasUnreadable = std::exchange(m_unreadable, false);
    publish(values);
    if (wasUnreadable)
        fail(QString());
    clearFileError();
    noticeIfChanged(before);
    return message;
}
void AppearanceStore::followFile()
{
    if (m_path.isEmpty() || m_watcher)
        return;
    m_watcher = std::make_unique<PhosphorFsLoader::SettingsFileWatcher>(m_path);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::settingsRead, this,
            &AppearanceStore::onFileChanged);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::fileRemoved, this,
            &AppearanceStore::onFileRemoved);
    connect(m_watcher.get(), &PhosphorFsLoader::SettingsFileWatcher::mistakeFound, this,
            &AppearanceStore::onFileMistake);
    updateFileHold();
    // The file can have changed since the store read it, and a mistake from
    // then has no message yet.
    m_watcher->recheck();
}
void AppearanceStore::setFileHeld(bool held)
{
    m_isFileHeld = held;
    // Before the message of a newer save.
    tellPendingMistake();
    updateFileHold();
}
void AppearanceStore::updateFileHold()
{
    if (m_watcher)
        m_watcher->setHeld(m_isFileHeld || m_editing);
}
void AppearanceStore::onFileChanged()
{
    const FileRead read = readFile(m_path);
    // The file changed again since the watch read it, and the watch tells
    // that too.
    if (read.state == FileState::Missing || read.state == FileState::Unreadable)
        return;
    if (read.state == FileState::NotSettings) {
        onFileMistake(read.mistake);
        return;
    }
    const bool isTold = std::exchange(m_isMistakeTold, false);
    // A write of the store itself, or the same bytes again. The second one
    // has a message when a value is wrong.
    const bool isKnown = !m_unreadable && read.bytes == m_fileBytes && (m_original.isEmpty() || isTold);
    QString message;
    if (isKnown)
        clearFileError();
    else
        message = adoptFile(read);
    m_hasFollowed = true;
    if (!message.isEmpty())
        Q_EMIT fileMistake(message);
}
void AppearanceStore::onFileRemoved()
{
    m_hasFollowed = true;
    const FileRead read = readFile(m_path);
    if (read.state != FileState::Missing)
        return;
    if (!m_unreadable && read.bytes == m_fileBytes) {
        clearFileError();
        return;
    }
    adoptFile(read);
}
void AppearanceStore::onFileMistake(const PhosphorFsLoader::SettingsFileMistake& mistake)
{
    m_hasFollowed = true;
    m_unreadable = true;
    m_mistake = mistakeText(mistake);
    const QString message = PhosphorFsLoader::settingsFileMessage(
        m_path, mistake,
        m_neverRead ? PhosphorFsLoader::SettingsFallback::Defaults : PhosphorFsLoader::SettingsFallback::Current);
    failUnreadable(m_mistake);
    Q_EMIT fileMistake(message);
}
namespace {
/// Why `path` was not written. `systemError` is the `errno` after the try, because Qt tells no full quota, and no disk
/// that has no place for one more file.
AppearanceStore::SaveProblem saveProblemOf(const QString& path, int systemError)
{
    using Problem = AppearanceStore::SaveProblem;
    if (systemError == ENOSPC || systemError == EDQUOT)
        return Problem::DiskFull;
    // For a link, Qt writes in the folder of its target.
    const QString target = QFileInfo(path).canonicalFilePath();
    const QString file = target.isEmpty() ? path : target;
    QString folder = QFileInfo(file).absolutePath();
    while (!QFileInfo::exists(folder) && folder != QLatin1String("/"))
        folder = QFileInfo(folder).absolutePath();
    for (const auto& [place, mode] : {std::pair(folder, W_OK | X_OK), std::pair(file, W_OK)}) {
        if (::access(QFile::encodeName(place).constData(), mode) == 0)
            continue;
        if (errno == EROFS)
            return Problem::ReadOnlyDisk;
        if (errno == EACCES || errno == EPERM)
            return Problem::NoPermission;
    }
    return Problem::OtherProblem;
}
} // namespace
QByteArray AppearanceStore::documentOf(const QVariantMap& values)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                     {QStringLiteral("settings"), QJsonObject::fromVariantMap(values)}})
        .toJson();
}
bool AppearanceStore::writeDocument(const QString& path, const QByteArray& document)
{
    // A store without a file keeps its values in memory only. A success
    // does not clear the error: the caller clears it after it has published
    // the values, so that a handler of errorChanged reads them.
    if (m_path.isEmpty())
        return true;
    errno = 0;
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        m_saveProblem = saveProblemOf(path, errno);
        return fail(tr("Cannot create the appearance settings directory."));
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(document) != document.size() || !file.commit()) {
        m_saveProblem = saveProblemOf(path, file.error() == QFileDevice::ResourceError ? ENOSPC : errno);
        return fail(file.errorString());
    }
    return true;
}
void AppearanceStore::publish(const QVariantMap& values)
{
    if (m_values == values)
        return;
    static const std::array<QString, 7> kGeometryKeys{
        QStringLiteral("edge"),         QStringLiteral("density"),  QStringLiteral("barInset"),
        QStringLiteral("dockEnabled"),  QStringLiteral("dockEdge"), QStringLiteral("dockIconSize"),
        QStringLiteral("dockAutoHide"),
    };
    bool geometry = false;
    for (const QString& key : kGeometryKeys)
        geometry |= m_values.value(key) != values.value(key);
    m_values = values;
    refreshDerived();
    Q_EMIT changed();
    if (geometry)
        Q_EMIT geometryChanged();
}
void AppearanceStore::refreshDerived()
{
    // Every derived value is up to date before the first signal, so a
    // handler of one reads the others new.
    auto roles = ShellPalette::roles(m_values);
    auto palette = ShellPalette::fromSettings(m_values, roles).toVariant();
    const bool follows = ShellPalette::followsWallpaper(m_values);
    const double luminance = follows ? WallpaperScheme::backdropLuminance(m_values) : -1;
    const double luminanceLow = follows ? WallpaperScheme::backdropLuminanceLow(m_values) : -1;
    const double luminanceHigh = follows ? WallpaperScheme::backdropLuminanceHigh(m_values) : -1;
    QString wallpaper = WallpaperScheme::primaryWallpaper(m_values);
    const bool tint = ShellPalette::surfaceTintApplies(m_values);
    const bool newPalette = palette != m_palette;
    const bool newRoles = roles != m_roles;
    const bool newLuminance = luminance != m_backdropLuminance || luminanceLow != m_backdropLuminanceLow
        || luminanceHigh != m_backdropLuminanceHigh;
    const bool newWallpaper = wallpaper != m_primaryWallpaper;
    const bool newTint = tint != m_surfaceTintApplies;
    m_palette = std::move(palette);
    if (newRoles) {
        m_roles = std::move(roles);
        m_light = !m_roles.value(QStringLiteral("dark")).toBool();
    }
    m_backdropLuminance = luminance;
    m_backdropLuminanceLow = luminanceLow;
    m_backdropLuminanceHigh = luminanceHigh;
    m_primaryWallpaper = std::move(wallpaper);
    m_surfaceTintApplies = tint;
    if (newPalette)
        Q_EMIT paletteChanged();
    if (newRoles)
        Q_EMIT rolesChanged();
    if (newLuminance)
        Q_EMIT backdropLuminanceChanged();
    if (newWallpaper)
        Q_EMIT primaryWallpaperChanged();
    if (newTint)
        Q_EMIT surfaceTintAppliesChanged();
}
bool AppearanceStore::dirty() const
{
    if (!m_editing)
        return false;
    // Neither what the wallpaper gives nor the memory of the palettes before it shows on the desktop.
    static const std::array<QString, 4> kDerived{QStringLiteral("wallpaperPalette"), QStringLiteral("wallpaperTraits"),
                                                 QStringLiteral("includedPalette"),
                                                 QStringLiteral("paletteBeforeWallpaper")};
    auto values = m_values;
    auto saved = m_saved;
    for (const QString& key : kDerived) {
        values.remove(key);
        saved.remove(key);
    }
    return values != saved;
}
bool AppearanceStore::commit(const QVariantMap& values)
{
    m_saveProblem = SaveProblem::NoProblem;
    QVariantMap validated;
    if (!validate(values, validated))
        return fail(whyInvalid(values));
    const QString before = notice();
    if (m_editing) {
        if (!writeDocument(m_path + QStringLiteral(".preview"), documentOf(validated)))
            return false;
    } else {
        const auto written = write(validated);
        if (!written) {
            noticeIfChanged(before);
            return false;
        }
        validated = *written;
    }
    publish(validated);
    fail(QString());
    // After the values are in memory: a handler of the notice that changes
    // a setting builds on them.
    noticeIfChanged(before);
    tellPendingMistake();
    return true;
}
double AppearanceStore::contrast(const QColor& a, const QColor& b) const
{
    return ShellPalette::contrast(a, b);
}
bool AppearanceStore::isLightGround(const QColor& ground) const
{
    return ShellPalette::isLightGround(ground);
}
bool AppearanceStore::beginPreview()
{
    if (m_editing)
        return true;
    // A preview of defaults would hide that the file cannot be saved.
    if (!takeFileChanges())
        return false;
    // The user corrected it during a hold, and the store reads it after that.
    if (m_neverRead)
        return failUnreadable(m_mistake);
    if (m_previewLock && (!QDir().mkpath(QFileInfo(m_path).absolutePath()) || !m_previewLock->tryLock()))
        return fail(tr("Cannot start a preview. Another Appearance window may be using these settings."));
    if (!writeDocument(m_path + QStringLiteral(".preview"), documentOf(m_values))) {
        if (m_previewLock)
            m_previewLock->unlock();
        return false;
    }
    m_saved = m_values;
    m_editing = true;
    updateFileHold();
    Q_EMIT changed();
    fail(QString());
    return true;
}
bool AppearanceStore::applyPreview()
{
    return savePreview(true);
}
bool AppearanceStore::saveProgramChange()
{
    return savePreview(false);
}
bool AppearanceStore::savePreview(bool isApply)
{
    m_saveProblem = SaveProblem::NoProblem;
    if (!m_editing)
        return fail(tr("No preview is open."));
    const QString before = notice();
    const bool hadOriginal = !m_original.isEmpty();
    const auto written = write(m_values);
    if (!written) {
        noticeIfChanged(before);
        return false;
    }
    // The file now holds the values that a revert carried.
    m_derivedUnwritten = false;
    // The first write after a cleaned load keeps the copy, and the notice
    // names it. A later apply, after the user saw that, clears the notice.
    if (isApply && !hadOriginal && notice() == before && !m_dropped.isEmpty()) {
        QFile::remove(noticePath());
        m_dropped.clear();
        m_backup.clear();
        m_copyError.clear();
    }
    // With the changes that came from the file, also in the draft that other
    // processes read.
    m_saved = *written;
    if (*written != m_values)
        writeDocument(m_path + QStringLiteral(".preview"), documentOf(*written));
    // The draft does not count: the settings are in the file.
    m_saveProblem = SaveProblem::NoProblem;
    publish(*written);
    Q_EMIT changed();
    fail(QString());
    noticeIfChanged(before);
    return true;
}
void AppearanceStore::keepDerivedForSaved()
{
    // The palette of matugen and the traits that came for the saved
    // wallpaper during the preview stay: else the end of the preview drops
    // them, and the work runs again.
    const QString path = WallpaperScheme::primaryWallpaper(m_saved);
    if (path.isEmpty())
        return;
    const auto keep = [this](const QString& key, const QVariantMap& value) {
        if (m_saved.value(key).toMap() != value) {
            m_saved[key] = value;
            m_derivedUnwritten = true;
        }
    };
    const auto palette = m_values.value(QStringLiteral("wallpaperPalette")).toMap();
    if (palette.value(QStringLiteral("path")).toString() == path
        && palette.value(QStringLiteral("scheme")).toString()
            == m_saved.value(QStringLiteral("wallpaperScheme")).toString())
        keep(QStringLiteral("wallpaperPalette"), palette);
    const auto traits = m_values.value(QStringLiteral("wallpaperTraits")).toMap();
    if (traits.value(QStringLiteral("path")).toString() == path)
        keep(QStringLiteral("wallpaperTraits"), traits);
}
void AppearanceStore::revertPreview()
{
    if (!m_editing)
        return;
    keepDerivedForSaved();
    commit(m_saved);
}
void AppearanceStore::endPreview()
{
    if (!m_editing)
        return;
    keepDerivedForSaved();
    if (m_previewLock) {
        QFile::remove(m_path + QStringLiteral(".preview"));
        m_previewLock->unlock();
    }
    // The file holds the carried values too, as after a change outside a
    // preview: else the next start does the work again. A failed write
    // keeps them in memory, and the next save writes them. As an apply does,
    // the write of a store that does not follow the file puts its values over
    // the file: a write of another process during the preview goes.
    const QString before = notice();
    bool isWritten = false;
    if (std::exchange(m_derivedUnwritten, false)) {
        m_saveProblem = SaveProblem::NoProblem;
        if (const auto written = write(m_saved)) {
            m_saved = *written;
            isWritten = true;
        }
    }
    publish(m_saved);
    if (isWritten)
        clearFileError();
    m_editing = false;
    m_saved.clear();
    Q_EMIT changed();
    // The write can keep the copy of a cleaned load, and the notice names it.
    noticeIfChanged(before);
    // Before the message of a newer save.
    tellPendingMistake();
    // Last, because it can read the file.
    updateFileHold();
}
bool AppearanceStore::setValues(const QVariantMap& values)
{
    // The caller built the map from the values before the file was read
    // again. Only its changes go over the values of the file.
    const QVariantMap before = m_values;
    if (!takeFileChanges())
        return false;
    return commit(m_values == before ? values : withChanges(m_values, before, values));
}
bool AppearanceStore::setWallpaper(const QString& path, const QString& screen, const QString& fit)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    const QFileInfo info(path);
    QImageReader reader(path);
    if (!info.isFile() || !info.isReadable() || !reader.canRead())
        return fail(tr("Choose a readable image."));
    auto wallpapers = m_values.value(QStringLiteral("wallpapers")).toMap();
    if (screen.isEmpty())
        wallpapers.clear();
    wallpapers[screen] = QVariantMap{{QStringLiteral("path"), info.absoluteFilePath()}, {QStringLiteral("fit"), fit}};
    auto next = m_values;
    next[QStringLiteral("wallpapers")] = wallpapers;
    next[QStringLiteral("paletteScreen")] = screen;
    return setValues(next);
}
bool AppearanceStore::setValue(const QString& key, const QVariant& value)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    auto next = m_values;
    // QML passes arrays/objects through QVariant as QJSValue. Normalize at
    // this boundary so the same strict validation serves native and QML callers.
    next[key] = value.metaType().id() == qMetaTypeId<QJSValue>() ? value.value<QJSValue>().toVariant() : value;
    if (key == QLatin1String("colorMode"))
        next[QStringLiteral("followSystemColorScheme")] = false;
    return commit(next);
}
bool AppearanceStore::setLibraryPalette(const QString& name, const QVariantMap& tokens)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    if (tokens.size() > MaxPaletteTokens)
        return fail(tr("This palette has too many colors."));
    QVariantMap colors;
    for (auto token = tokens.cbegin(); token != tokens.cend(); ++token) {
        if (!ThemeCore::isValidPaletteTokenName(token.key()))
            return fail(tr("This palette contains an invalid color name."));
        const QColor color =
            token.value().value<QColor>().isValid() ? token.value().value<QColor>() : QColor(token.value().toString());
        if (!color.isValid())
            return fail(tr("This palette contains an invalid color."));
        colors.insert(token.key(), color.name(QColor::HexRgb));
    }
    const QColor surface(colors.value(QStringLiteral("surface")).toString());
    if (name.trimmed().isEmpty() || !colors.contains(QStringLiteral("primary")) || !surface.isValid())
        return fail(tr("This palette needs a surface and a primary color."));
    auto next = m_values;
    next[QStringLiteral("palette")] = QStringLiteral("library");
    next[QStringLiteral("libraryPaletteName")] = name.trimmed();
    next[QStringLiteral("libraryPalette")] = colors;
    next[QStringLiteral("libraryPaletteFormat")] = ShellPalette::LibraryPaletteFormat;
    next[QStringLiteral("followSystemColorScheme")] = false;
    const QColor ground(colors.value(QStringLiteral("background"), colors.value(QStringLiteral("surface"))).toString());
    next[QStringLiteral("colorMode")] =
        ShellPalette::isLightGround(ground) ? QStringLiteral("light") : QStringLiteral("dark");
    return commit(next);
}
bool AppearanceStore::choosePalette(const QString& id)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    const bool included = ShellPalette::includedPalettes().contains(id);
    if (!included && id != QLatin1String("spectrum") && id != QLatin1String("ember"))
        return fail(tr("Unknown palette."));
    auto next = m_values;
    next[QStringLiteral("palette")] = id;
    if (included) {
        // The palette shows the mode that it is made for. The user can change
        // the mode after it.
        next[QStringLiteral("followSystemColorScheme")] = false;
        next[QStringLiteral("colorMode")] =
            ShellPalette::isLightPalette(id) ? QStringLiteral("light") : QStringLiteral("dark");
    }
    return commit(next);
}
bool AppearanceStore::choosePaletteSource(const QString& source)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    static const QString kPalette = QStringLiteral("palette");
    static const QString kIncludedPalette = QStringLiteral("includedPalette");
    static const QString kLibrary = QStringLiteral("library");
    static const QString kWallpaper = QStringLiteral("wallpaper");
    const QString current = m_values.value(kPalette).toString();
    if (source == QLatin1String("custom")) {
        // A saved palette stays stored while the shell uses another one.
        const auto tokens = m_values.value(QStringLiteral("libraryPalette")).toMap();
        if (tokens.isEmpty())
            return fail(tr("There is no saved palette yet."));
        return setLibraryPalette(m_values.value(QStringLiteral("libraryPaletteName")).toString(), tokens);
    }
    // A saved palette set its own color mode, so the included one sets its mode again.
    if (source == kLibrary && current == kLibrary)
        return choosePalette(m_values.value(kIncludedPalette).toString());
    auto next = m_values;
    if (source == kWallpaper) {
        next[kPalette] = kWallpaper;
    } else if (source == QLatin1String("previous")) {
        // Only the palette goes back. The user can have changed the color mode after it.
        if (current != kWallpaper)
            return true;
        const bool saved = next.value(QStringLiteral("paletteBeforeWallpaper")).toString() == kLibrary
            && isCompleteLibraryPalette(next);
        next[kPalette] = saved ? QVariant(kLibrary) : next.value(kIncludedPalette);
    } else if (source == kLibrary) {
        next[kPalette] = next.value(kIncludedPalette);
    } else {
        return fail(tr("Unknown palette."));
    }
    return commit(next);
}
QVariantMap AppearanceStore::savedValues() const
{
    return m_editing ? m_saved : m_values;
}
bool AppearanceStore::setColorMode(const QString& mode, bool systemDark)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    if (mode != QLatin1String("system") && mode != QLatin1String("light") && mode != QLatin1String("dark"))
        return false;
    auto next = m_values;
    next[QStringLiteral("followSystemColorScheme")] = mode == QLatin1String("system");
    const bool dark = mode == QLatin1String("system") ? systemDark : mode == QLatin1String("dark");
    next[QStringLiteral("colorMode")] = dark ? QStringLiteral("dark") : QStringLiteral("light");
    return commit(next);
}
bool AppearanceStore::updateSystemColorScheme(bool dark)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    // Environmental updates must not alter the saved baseline or the user's
    // draft while an Appearance transaction is open. The controller retries
    // when it ends, against whichever mode was applied or restored.
    if (m_editing || !m_values.value(QStringLiteral("followSystemColorScheme")).toBool())
        return true;
    const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
    if (m_values.value(QStringLiteral("colorMode")).toString() == mode)
        return true;
    auto next = m_values;
    next[QStringLiteral("colorMode")] = mode;
    return commit(next);
}
bool AppearanceStore::moveWidget(const QString& id, const QString& region, int index)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    if (!region.isEmpty() && region != QLatin1String("left") && region != QLatin1String("center")
        && region != QLatin1String("right"))
        return fail(tr("Unknown bar region."));
    auto layout = m_values.value(QStringLiteral("barLayout")).toMap();
    for (auto it = layout.begin(); it != layout.end(); ++it) {
        QVariantList groups;
        for (const auto& entry : it.value().toList()) {
            auto group = entry.toList();
            group.removeAll(id);
            if (!group.isEmpty())
                groups.append(QVariant(group));
        }
        it.value() = groups;
    }
    if (!region.isEmpty()) {
        auto groups = layout.value(region).toList();
        // The index counts widgets, independent of the optional visual groups.
        int offset = 0;
        bool inserted = false;
        for (auto& entry : groups) {
            auto group = entry.toList();
            if (index >= 0 && index <= offset + group.size()) {
                group.insert(qBound(0, index - offset, int(group.size())), id);
                entry = group;
                inserted = true;
                break;
            }
            offset += group.size();
        }
        if (!inserted)
            groups.append(QVariant(QVariantList{id}));
        layout[region] = groups;
    }
    return setValue(QStringLiteral("barLayout"), layout);
}
bool AppearanceStore::resetBarLayout()
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    return setValue(QStringLiteral("barLayout"), defaults().value(QStringLiteral("barLayout")));
}
QVariantMap AppearanceStore::presetValues(const QString& preset)
{
    static const std::array<QVariantMap, 3> kPresets{
        buildPresetMap(kPresetSignatures[0], defaults()),
        buildPresetMap(kPresetSignatures[1], defaults()),
        buildPresetMap(kPresetSignatures[2], defaults()),
    };
    for (std::size_t i = 0; i < kPresetSignatures.size(); ++i) {
        if (preset == kPresetSignatures[i].name) {
            return kPresets[i];
        }
    }
    return {};
}
bool AppearanceStore::applyPreset(const QString& preset)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    auto next = presetValues(preset);
    if (next.isEmpty()) {
        return fail(tr("Unknown appearance preset."));
    }
    static const std::array<QString, 56> kPreservedKeys{
        QStringLiteral("includedPalette"),
        QStringLiteral("paletteBeforeWallpaper"),
        QStringLiteral("libraryPalette"),
        QStringLiteral("libraryPaletteName"),
        QStringLiteral("libraryPaletteFormat"),
        QStringLiteral("wallpapers"),
        QStringLiteral("paletteScreen"),
        QStringLiteral("wallpaperColors"),
        QStringLiteral("wallpaperPalette"),
        QStringLiteral("wallpaperTraits"),
        QStringLiteral("wallpaperScheme"),
        QStringLiteral("surfaceTint"),
        QStringLiteral("barLayout"),
        QStringLiteral("drawerFused"),
        QStringLiteral("dockEnabled"),
        QStringLiteral("dockEdge"),
        QStringLiteral("dockIconSize"),
        QStringLiteral("dockMagnify"),
        QStringLiteral("dockAutoHide"),
        QStringLiteral("dockDownloads"),
        QStringLiteral("dockTrash"),
        QStringLiteral("appsScope"),
        QStringLiteral("appsGrouping"),
        QStringLiteral("appsNames"),
        QStringLiteral("appsIndicators"),
        QStringLiteral("appsFocusPill"),
        QStringLiteral("appsBadges"),
        QStringLiteral("appsCounts"),
        QStringLiteral("appsLively"),
        QStringLiteral("appsLines"),
        QStringLiteral("pinnedApps"),
        QStringLiteral("uiFont"),
        QStringLiteral("monoFont"),
        QStringLiteral("motion"),
        QStringLiteral("visualizer"),
        QStringLiteral("textScale"),
        QStringLiteral("gap"),
        QStringLiteral("lockLayout"),
        QStringLiteral("lockMedia"),
        QStringLiteral("lockNotifications"),
        QStringLiteral("notificationGrouping"),
        QStringLiteral("notificationPreviews"),
        QStringLiteral("statsStyle"),
        QStringLiteral("statsMetrics"),
        QStringLiteral("statsMemoryUnit"),
        QStringLiteral("statsInterval"),
        QStringLiteral("statsGpuId"),
        QStringLiteral("trayIcons"),
        QStringLiteral("trayLimit"),
        QStringLiteral("trayAttention"),
        QStringLiteral("trayOrder"),
        QStringLiteral("trayVisibility"),
        QStringLiteral("statusOrder"),
        QStringLiteral("statusVisibility"),
        QStringLiteral("statusLimit"),
        QStringLiteral("statusBatteryPercent"),
    };
    for (const QString& key : kPreservedKeys)
        next[key] = m_values.value(key);
    return commit(next);
}

QVariantMap AppearanceStore::palette() const
{
    return m_palette;
}

QVariantMap AppearanceStore::roles() const
{
    return m_roles;
}

bool AppearanceStore::light() const
{
    return m_light;
}

double AppearanceStore::backdropLuminance() const
{
    return m_backdropLuminance;
}

double AppearanceStore::backdropLuminanceLow() const
{
    return m_backdropLuminanceLow;
}

double AppearanceStore::backdropLuminanceHigh() const
{
    return m_backdropLuminanceHigh;
}

QString AppearanceStore::primaryWallpaper() const
{
    return m_primaryWallpaper;
}

QStringList AppearanceStore::wallpaperSchemes()
{
    return WallpaperScheme::types();
}

QStringList AppearanceStore::surfaceTints()
{
    return WallpaperScheme::tintLevels();
}

QVariantMap AppearanceStore::upgrade(QVariantMap settings)
{
    // Settings that no longer exist. They go without a message, because the
    // user cannot choose them again.
    for (const auto& key : {QStringLiteral("surfaceEffect"), QStringLiteral("surfacePacks"),
                            QStringLiteral("desktopStyle"), QStringLiteral("presentation")})
        settings.remove(key);
    // The light mode was a material. Now colorMode is the mode, and the
    // material is only the weight of the surfaces: the bar and its panels were
    // opaque in the light mode, so that material is now solid. A shell that
    // follows the system changed between the two materials. It keeps the one
    // of the dark mode, which was the choice of the user.
    static const QString kMode = QStringLiteral("colorMode");
    static const QString kMaterial = QStringLiteral("material");
    static const QStringList kMaterials{QStringLiteral("glass"), QStringLiteral("solid")};
    const QString darkMaterial = settings.take(QStringLiteral("darkMaterial")).toString();
    if (settings.contains(kMaterial)) {
        const QString material = settings.value(kMaterial).toString();
        const bool light = material == QLatin1String("light");
        if (!settings.contains(kMode))
            settings[kMode] = light ? QStringLiteral("light") : QStringLiteral("dark");
        const bool follows = settings.value(QStringLiteral("followSystemColorScheme")).toBool();
        if (light && !follows)
            settings[kMaterial] = QStringLiteral("solid");
        else if (!kMaterials.contains(material) && kMaterials.contains(darkMaterial))
            settings[kMaterial] = darkMaterial;
        else if (light)
            settings[kMaterial] = QStringLiteral("solid");
    }
    // accentIndex chose the stop that was the accent of the shell. The accent
    // is now the primary role of the palette, which is that stop's default
    // (1), and the choice marks the focus: focusStop. The default becomes
    // "follow the theme" (-1), so a file that kept the default keeps its look.
    static const QString kOld = QStringLiteral("accentIndex");
    // The scheme types and tint levels are lowercase, without the "scheme-"
    // of matugen's own spelling. A hand edit in that spelling still counts.
    for (const QString& key : {QStringLiteral("wallpaperScheme"), QStringLiteral("surfaceTint")}) {
        const auto value = settings.constFind(key);
        if (value == settings.constEnd() || value.value().metaType().id() != QMetaType::QString)
            continue;
        QString text = value.value().toString().trimmed().toLower();
        if (text.startsWith(QLatin1String("scheme-")))
            text = text.mid(7);
        settings[key] = text;
    }
    // A library palette of an older format (a file without the key is
    // format 1) moves its light grounds to the roles that Theme reads for
    // them now, with the same colors. A palette of the current format stays.
    static const QString kFormat = QStringLiteral("libraryPaletteFormat");
    static const QString kPalette = QStringLiteral("libraryPalette");
    if (!ShellPalette::isCurrentLibraryFormat(settings.value(kFormat))) {
        if (settings.value(kPalette).metaType().id() == QMetaType::QVariantMap) {
            QVariantMap tokens = ShellPalette::migrateLightLadder(settings.value(kPalette).toMap());
            for (auto token = tokens.begin(); token != tokens.end(); ++token) {
                if (token.value().metaType().id() == QMetaType::QColor)
                    token.value() = token.value().value<QColor>().name(QColor::HexRgb);
            }
            settings[kPalette] = tokens;
        }
        if (settings.contains(kPalette) || settings.contains(kFormat))
            settings[kFormat] = ShellPalette::LibraryPaletteFormat;
    }
    const auto it = settings.constFind(kOld);
    if (it == settings.constEnd())
        return settings;
    const QVariant old = it.value();
    settings.remove(kOld);
    if (!settings.contains(QStringLiteral("focusStop"))) {
        // Only a whole number from 0 to 3 was a stop.
        const auto type = old.metaType().id();
        const bool number = type == QMetaType::Int || type == QMetaType::Double || type == QMetaType::LongLong;
        const double value = number ? old.toDouble() : 1;
        const bool stop = std::isfinite(value) && value == std::floor(value) && value >= 0 && value <= 3;
        const int index = stop ? int(value) : 1;
        settings[QStringLiteral("focusStop")] = index == 1 ? -1 : index;
    }
    return settings;
}

QString AppearanceStore::currentPreset() const
{
    static const QString kPaletteKey = QStringLiteral("palette");
    static const QString kColorModeKey = QStringLiteral("colorMode");
    static const QString kMaterialKey = QStringLiteral("material");
    static const QString kDensityKey = QStringLiteral("density");
    static const QString kRadiusKey = QStringLiteral("radius");
    static const QString kGlowKey = QStringLiteral("glow");
    static const QString kMediaKey = QStringLiteral("media");
    static const QString kEdgeKey = QStringLiteral("edge");

    const QString paletteVal = m_values.value(kPaletteKey).toString();
    const QString colorModeVal = m_values.value(kColorModeKey).toString();
    const QString materialVal = m_values.value(kMaterialKey).toString();
    const QString densityVal = m_values.value(kDensityKey).toString();
    const QVariant radiusVal = m_values.value(kRadiusKey);
    const QVariant glowVal = m_values.value(kGlowKey);
    const QVariant mediaVal = m_values.value(kMediaKey);
    const QString edgeVal = m_values.value(kEdgeKey).toString();
    // A preset has the accent of its palette.
    if (m_values.value(QStringLiteral("accent")) != defaults().value(QStringLiteral("accent")))
        return QStringLiteral("custom");

    for (const PresetSignature& sig : kPresetSignatures) {
        if (paletteVal == sig.palette && colorModeVal == sig.colorMode && materialVal == sig.material
            && densityVal == sig.density && radiusVal == sig.radius && glowVal == sig.glow && mediaVal == sig.media
            && edgeVal == sig.edge) {
            return QString(sig.name);
        }
    }
    return QStringLiteral("custom");
}

bool AppearanceStore::importPreset(const QUrl& url)
{
    // A file that the user fixed loads first: the change builds on it.
    if (!takeFileChanges())
        return false;
    if (!url.isLocalFile())
        return fail(tr("Choose a local preset file."));
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());
    if (file.size() > 65536)
        return fail(tr("The preset is too large."));
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("version")).toInt() != 1 || !root.value(QStringLiteral("settings")).isObject())
        return fail(tr("Invalid appearance preset."));
    auto settings = upgrade(root.value(QStringLiteral("settings")).toObject().toVariantMap());
    adoptStatusIcons(settings);
    // The gap between windows belongs to the desktop, not to a look.
    settings[QStringLiteral("gap")] = m_values.value(QStringLiteral("gap"));
    return commit(settings);
}
bool AppearanceStore::exportPreset(const QUrl& url)
{
    if (!url.isLocalFile())
        return fail(tr("Choose a local preset file."));
    // Not the defaults of a failed load: the values of the user.
    if (!takeFileChanges())
        return false;
    if (m_neverRead)
        return failUnreadable(m_mistake);
    QSaveFile file(url.toLocalFile());
    const auto bytes = documentOf(m_values);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(file.errorString());
    fail(QString());
    return true;
}
}
