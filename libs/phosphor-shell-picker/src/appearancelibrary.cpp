// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorShellPicker/WallpaperCandidates.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <PhosphorTheme/IThemeService.h>
#include <PhosphorTheme/PaletteGenerator.h>
#include <PhosphorTheme/WallpaperScheme.h>

#include "pickercore.h"

#include <PhosphorNameOrder/NameCollator.h>

#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>
#include <QImageReader>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlEngine>
#include <QSaveFile>
#include <QSet>
#include <QThreadPool>

#include <algorithm>
#include <array>
#include <cerrno>
#include <utility>
#include <vector>

#include <unistd.h>

namespace PhosphorShellPicker {
namespace {
// Whether `path` is an image that the library takes: a readable file of up
// to 64 MB and 16384 × 16384 pixels. A raster format reads only its header.
// An SVG is parsed whole for its size: the file limit bounds that work.
bool acceptedImage(const QString& path)
{
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable() || file.size() > 64 * 1024 * 1024)
        return false;
    QImageReader reader(path);
    const QSize size = reader.size();
    return reader.canRead() && size.isValid() && qint64(size.width()) * size.height() <= qint64(16384) * 16384;
}
// The size of a picture as it shows: a photo can hold a turn of 90 degrees.
QString shownSize(const QImageReader& reader)
{
    const QSize size = reader.size();
    if (!size.isValid())
        return {};
    const QSize shown = reader.transformation() & QImageIOHandler::TransformationRotate90 ? size.transposed() : size;
    return QStringLiteral("%1 × %2").arg(shown.width()).arg(shown.height());
}
QString unreadableImageMessage()
{
    return AppearanceLibrary::tr(
        "This image could not be opened. Choose an image up to 64 MB and 16384 × 16384 pixels.");
}
WallpaperError notAnImage(const QString& path)
{
    // Not in a folder that the user may not search: the picture can be there.
    const bool isMissing =
        ::access(QFile::encodeName(path).constData(), F_OK) != 0 && (errno == ENOENT || errno == ENOTDIR);
    return {.problem = WallpaperProblem::NotAnImage, .message = unreadableImageMessage(), .isMissing = isMissing};
}
/// The library and the store compare paths as text: one file has one path.
QString cleanPathOf(const QString& path)
{
    return path.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}
WallpaperError replacedChoice()
{
    return {WallpaperProblem::Replaced,
            AppearanceLibrary::tr("The choice of the wallpaper ended before the image was read.")};
}
// Nobody has to wait for a result.
void tell(AppearanceLibrary::WallpaperDone& done, std::expected<void, WallpaperError> result)
{
    if (done)
        done(std::move(result));
}
const QString Path = QStringLiteral("path"), Colors = QStringLiteral("colors"), Name = QStringLiteral("name");
QString& singletonDirectoryStorage()
{
    static QString directory;
    return directory;
}
Q_LOGGING_CATEGORY(lcScheme, "phosphorshellpicker.scheme")
// The Material roles of a generated mode, as hex text. Other tokens are left
// out so wallpaperPalette stays within the 50 Material roles.
QVariantMap hexTokens(const QVariantMap& tokens)
{
    QVariantMap out;
    for (const char* role : PhosphorTheme::TokenNames::MaterialRoles) {
        const QString name = QString::fromLatin1(role);
        const QColor color = tokens.value(name).value<QColor>();
        if (color.isValid())
            out.insert(name, color.name(QColor::HexRgb));
    }
    return out;
}
// The settings that the user sees: the caches that the app makes in the
// background are not among them.
QVariantMap userSettings(QVariantMap values)
{
    values.remove(QStringLiteral("wallpaperPalette"));
    values.remove(QStringLiteral("wallpaperTraits"));
    return values;
}
}
void AppearanceLibrary::setSingletonDirectory(const QString& directory)
{
    singletonDirectoryStorage() = directory;
}
QString AppearanceLibrary::singletonDirectory()
{
    return singletonDirectoryStorage();
}
AppearanceLibrary::AppearanceLibrary(QObject* parent)
    : AppearanceLibrary(PhosphorTheme::AppearanceStore::create(nullptr, nullptr), singletonDirectory(), parent)
{
}
AppearanceLibrary::AppearanceLibrary(PhosphorTheme::AppearanceStore* store, const QString& directory, QObject* parent)
    : QObject(parent)
    , m_store(store)
    , m_directory(directory)
    , m_generator(std::make_unique<PhosphorTheme::PaletteGenerator>())
    , m_schemeRunner(m_generator.get())
{
    loadPresets();
    m_userSettings = userSettings(m_store->values());
    m_userEditing = m_store->editing();
    connect(m_store, &PhosphorTheme::AppearanceStore::changed, this, [this] {
        // Outside a preview, a new wallpaper of the user, or the end of a
        // preview, ends a wallpaper choice in flight: its result would undo
        // that change. Another setting, such as the palette, does not: the
        // result of the choice keeps it. A cache that the app writes in the
        // background does not either. An import writes no setting, so it
        // continues.
        auto settings = userSettings(m_store->values());
        const bool editing = m_store->editing();
        if (settings != m_userSettings || editing != m_userEditing) {
            const bool newWallpaper =
                settings.value(QStringLiteral("wallpapers")) != m_userSettings.value(QStringLiteral("wallpapers"));
            const bool previewEdge = editing != m_userEditing;
            m_userSettings = std::move(settings);
            m_userEditing = editing;
            // The picture of an older choice does not end a newer one whose file is not checked yet.
            if (!editing && !m_isLanding && (newWallpaper || previewEdge)) {
                const QPointer guard(this);
                cancel();
                if (!guard)
                    return;
            }
        }
        refreshWallpaperScheme();
    });
    connectSchemeRunner();
    refreshWallpaperScheme();
}
AppearanceLibrary::~AppearanceLibrary()
{
    // The generator ends a run in flight when it is destroyed, after the
    // members that its handlers read. Its signals must not reach this object
    // then.
    if (m_schemeRunner)
        m_schemeRunner->disconnect(this);
}
void AppearanceLibrary::connectSchemeRunner()
{
    if (!m_schemeRunner)
        return;
    connect(m_schemeRunner, SIGNAL(schemeReady(QVariantMap, QString)), this,
            SLOT(applyWallpaperScheme(QVariantMap, QString)));
    connect(m_schemeRunner, SIGNAL(failed(QString, QString)), this, SLOT(schemeFailed()));
    // A run that gives no scheme of both modes ends with paletteReady only.
    connect(m_schemeRunner, SIGNAL(paletteReady(QVariantMap, QString)), this, SLOT(onPaletteReadyWithoutScheme()));
}
void AppearanceLibrary::setSchemeRunnerForTest(QObject* runner)
{
    dropSchemeWork();
    if (m_schemeRunner)
        m_schemeRunner->disconnect(this);
    m_schemeRunner = runner ? runner : m_generator.get();
    connectSchemeRunner();
}
void AppearanceLibrary::onPaletteReadyWithoutScheme()
{
    if (!m_runKey.isEmpty())
        schemeFailed();
}
void AppearanceLibrary::schemeFailed()
{
    // m_schemeKey stays, so the same wallpaper and setting do not run again.
    // Without generated roles, the wallpaper palette is a ramp of the
    // wallpaper colors. Only the run in flight can fail: a run that a change
    // of the key ended was cancelled, and its signals do not come.
    const QString key = std::exchange(m_runKey, QString());
    if (key.isEmpty() || key != m_schemeKey)
        return;
    qCWarning(lcScheme) << "palette generator made no scheme of the wallpaper" << key.section(u'\n', 0, 0)
                        << "so the wallpaper palette is a ramp of its colors";
}
void AppearanceLibrary::dropSchemeWork()
{
    m_schemeKey.clear();
    m_runKey.clear();
    ++m_schemeGeneration;
    if (m_schemeRunner)
        QMetaObject::invokeMethod(m_schemeRunner, "cancel");
}
void AppearanceLibrary::refreshWallpaperScheme()
{
    using namespace PhosphorTheme;
    const auto values = m_store->values();
    const QString path = WallpaperScheme::primaryWallpaper(values);
    if (path.isEmpty()) {
        dropSchemeWork();
        return;
    }
    // The generated palette is made for the wallpaper palette only. The
    // traits (the luminance, for its glass) are made for every palette, so that
    // a change to the wallpaper palette has them at once.
    const QString setting = values.value(QStringLiteral("wallpaperScheme")).toString();
    const auto stored = values.value(QStringLiteral("wallpaperPalette")).toMap();
    const bool wantPalette = values.value(QStringLiteral("palette")).toString() == QLatin1String("wallpaper");
    const bool paletteCurrent = stored.value(QStringLiteral("path")).toString() == path
        && stored.value(QStringLiteral("scheme")).toString() == setting;
    const bool traitsCurrent =
        WallpaperScheme::backdropLuminance(values) >= 0 && WallpaperScheme::backdropLuminanceHigh(values) >= 0;
    if ((paletteCurrent || !wantPalette) && traitsCurrent) {
        // Nothing to make: work for another wallpaper or setting (a preview
        // that was discarded, say) ends, and a later choice of it runs again.
        dropSchemeWork();
        return;
    }
    const bool runGenerator = wantPalette && !paletteCurrent;
    const QString key = path + u'\n' + (runGenerator ? setting : QString());
    if (key == m_schemeKey)
        return;
    dropSchemeWork();
    m_schemeKey = key;
    const auto generation = m_schemeGeneration;
    QPointer<AppearanceLibrary> guard(this);
    QThreadPool::globalInstance()->start([guard, generation, path, setting, runGenerator] {
        const auto details = inspectImage(path);
        QMetaObject::invokeMethod(
            qApp,
            [guard, generation, path, setting, runGenerator, details] {
                if (!guard || generation != guard->m_schemeGeneration || details.isEmpty())
                    return;
                auto next = guard->m_store->values();
                if (WallpaperScheme::primaryWallpaper(next) != path)
                    return;
                const QVariantMap traits{
                    {Path, path},
                    {QStringLiteral("luminance"), details.value(QStringLiteral("luminance"))},
                    {QStringLiteral("luminanceLow"), details.value(QStringLiteral("luminanceLow"))},
                    {QStringLiteral("luminanceHigh"), details.value(QStringLiteral("luminanceHigh"))}};
                if (next.value(QStringLiteral("wallpaperTraits")).toMap() != traits) {
                    next[QStringLiteral("wallpaperTraits")] = traits;
                    if (!guard->m_store->setValues(next) && guard)
                        guard->fail(guard->m_store->error());
                    // A handler of that change can start other work.
                    if (!guard || generation != guard->m_schemeGeneration)
                        return;
                }
                if (!runGenerator) {
                    // The traits are made, so a later loss of them runs again.
                    guard->m_schemeKey.clear();
                    return;
                }
                if (!guard->m_schemeRunner)
                    return;
                const QString resolved =
                    WallpaperScheme::resolveType(setting, details.value(QStringLiteral("colorfulness")).toDouble(),
                                                 details.value(QStringLiteral("chroma")).toDouble());
                guard->m_schemeRunner->setProperty("type", resolved);
                guard->m_runKey = guard->m_schemeKey;
                QMetaObject::invokeMethod(guard->m_schemeRunner, "run", Q_ARG(QString, path));
            },
            Qt::QueuedConnection);
    });
}
void AppearanceLibrary::applyWallpaperScheme(const QVariantMap& modes, const QString& path)
{
    auto next = m_store->values();
    const QString wallpaper = PhosphorTheme::WallpaperScheme::primaryWallpaper(next);
    const QString setting = next.value(QStringLiteral("wallpaperScheme")).toString();
    // A result for a wallpaper or a setting that changed meanwhile is old.
    const QString key = std::exchange(m_runKey, QString());
    if (key.isEmpty() || key != m_schemeKey || key != wallpaper + u'\n' + setting
        || QFileInfo(wallpaper).absoluteFilePath() != path)
        return;
    const QString resolvedType = m_schemeRunner ? m_schemeRunner->property("type").toString() : QString();
    next[QStringLiteral("wallpaperPalette")] =
        QVariantMap{{QStringLiteral("dark"), hexTokens(modes.value(QStringLiteral("dark")).toMap())},
                    {QStringLiteral("light"), hexTokens(modes.value(QStringLiteral("light")).toMap())},
                    {Path, wallpaper},
                    {QStringLiteral("scheme"), setting},
                    {QStringLiteral("type"), resolvedType}};
    // A result that is not valid keeps the key, so it does not run again on
    // each change. A write that fails (a full disk) runs again later. A
    // handler of the write can start work for another wallpaper: its key
    // stays.
    const bool written = m_store->setValues(next);
    QVariantMap ignored;
    if (m_schemeKey == key && (written || PhosphorTheme::AppearanceStore::validate(next, ignored)))
        m_schemeKey.clear();
    if (!written)
        fail(m_store->error());
}
AppearanceLibrary* AppearanceLibrary::create(QQmlEngine*, QJSEngine*)
{
    static QPointer<AppearanceLibrary> instance;
    if (!instance)
        instance = new AppearanceLibrary(qApp);
    QQmlEngine::setObjectOwnership(instance, QQmlEngine::CppOwnership);
    return instance;
}
QStringList AppearanceLibrary::fonts() const
{
    return QFontDatabase::families();
}
bool AppearanceLibrary::fail(const QString& error)
{
    if (m_error != error) {
        m_error = error;
        Q_EMIT errorChanged();
    }
    return false;
}
void AppearanceLibrary::setWork(bool choosing, bool importing)
{
    m_choosing = choosing;
    m_importing = importing;
    updateBusy();
}
void AppearanceLibrary::updateBusy()
{
    const bool isBusy = m_choosing || m_importing || !m_checks.empty();
    if (std::exchange(m_isBusy, isBusy) != isBusy)
        Q_EMIT busyChanged();
}
void AppearanceLibrary::cancel()
{
    ++m_choiceGeneration;
    // A handler of busyChanged, or the caller, can choose again at once, so the member is free before that.
    WallpaperDone done = std::exchange(m_choiceDone, nullptr);
    auto checks = std::exchange(m_checks, {});
    setWork(false, m_importing);
    tell(done, std::unexpected(replacedChoice()));
    for (auto& [request, ended] : checks)
        tell(ended, std::unexpected(replacedChoice()));
}
void AppearanceLibrary::rescan()
{
    QVariantList next;
    const QString bundled = m_directory + QStringLiteral("/collection");
    if (!m_directory.isEmpty() && !QDir().mkpath(bundled)) {
        fail(tr("Cannot create the wallpaper library."));
        return;
    }
    struct Artwork
    {
        const char* id;
        const char* name;
        const char* colors;
        bool nature;
    };
    static constexpr std::array<Artwork, 8> kArt{{
        {"spectrum", QT_TR_NOOP("Soft orbit"), "#41d4e8,#6e9cfd,#b68aee,#f390b3", false},
        {"alpine", QT_TR_NOOP("Violet horizon"), "#919dcc,#aca0d7,#c0a5bd,#d4b8b5", false},
        {"iris", QT_TR_NOOP("After hours"), "#9cafdc,#ada0df,#d998bb,#ebbc9c", false},
        {"dunes", QT_TR_NOOP("Sundown"), "#e8c988,#d4b08a,#d3906c,#d27b83", false},
        {"tide", QT_TR_NOOP("Low tide"), "#79c7c4,#78a6c4,#9eadd1,#d4c0b1", true},
        {"moss", QT_TR_NOOP("Understory"), "#9bb897,#bcc394,#93b5af,#d2bc9b", true},
        {"graphite", QT_TR_NOOP("Fold"), "#a6b8c4,#a9abc0,#bba9bf,#ccb8b1", false},
        {"linen", QT_TR_NOOP("First light"), "#96afa9,#9eaec4,#c2a6b0,#d4bb98", false},
    }};
    QSet<QString> seen;
    // The bundled artwork is copied into the library folder, so the store
    // holds real files. Without a folder only the system's images are listed.
    if (!m_directory.isEmpty()) {
        for (const auto& entry : kArt) {
            const QString filename = QString::fromLatin1(entry.id)
                + (qstrcmp(entry.id, "alpine") == 0 ? QStringLiteral(".png") : QStringLiteral(".svg"));
            const QString path = bundled + u'/' + filename;
            if (!QFileInfo::exists(path)) {
                QFile source(QStringLiteral(":/phosphor/appearance/wallpapers/") + filename);
                QSaveFile target(path);
                if (!source.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly))
                    continue;
                const auto bytes = source.readAll();
                if (target.write(bytes) != bytes.size() || !target.commit())
                    continue;
            }
            QVariantList colors;
            colors.reserve(4);
            for (const auto& color : QString::fromLatin1(entry.colors).split(u','))
                colors.append(color);
            next.append(QVariantMap{
                {Path, path},
                {Name, tr(entry.name)},
                {QStringLiteral("collection"), entry.nature ? QStringLiteral("Nature") : QStringLiteral("Abstract")},
                {QStringLiteral("size"), qstrcmp(entry.id, "alpine") == 0 ? tr("2880 × 1800") : tr("Scalable artwork")},
                {Colors, std::move(colors)}});
            seen.insert(QFileInfo(path).canonicalFilePath());
        }
    }
    WallpaperCandidates candidates;
    auto directories = WallpaperCandidates::defaultDirectories();
    if (!m_directory.isEmpty())
        directories.prepend(m_directory + QStringLiteral("/images"));
    candidates.setDirectories(directories);
    candidates.rescan();
    auto discovered = candidates.candidates();
    const QString managedImagesDir =
        m_directory.isEmpty() ? QString() : QDir(m_directory).absoluteFilePath(QStringLiteral("images"));
    // Managed filenames carry a content hash for collision-free imports. The
    // original filename is the visible library label.
    const auto isManaged = [&managedImagesDir](const QVariant& entry) {
        return !managedImagesDir.isEmpty()
            && QFileInfo(entry.toMap().value(Path).toString()).absolutePath() == managedImagesDir;
    };
    const auto managedName = [](const QVariant& entry) {
        const QString baseName = QFileInfo(entry.toMap().value(Path).toString()).completeBaseName();
        return PickerCore::stripContentHashPrefix(baseName).toString();
    };
    // The managed files are first, and the scan sorted them by the hash.
    std::stable_sort(discovered.begin(), std::find_if_not(discovered.begin(), discovered.end(), isManaged),
                     [&managedName, collator = PhosphorNameOrder::nameCollator()](const auto& a, const auto& b) {
                         return PhosphorNameOrder::compareNames(collator, managedName(a), managedName(b)) < 0;
                     });
    const auto assignments = m_store->values().value(QStringLiteral("wallpapers")).toMap();
    for (const auto& value : assignments) {
        const auto path = value.toMap().value(Path).toString();
        discovered.prepend(QVariantMap{{Path, path}, {Name, QFileInfo(path).completeBaseName()}});
    }

    // Index existing wallpaper metadata once so rescan avoids O(N^2) lookups.
    QHash<QString, qsizetype> previousByPath;
    previousByPath.reserve(m_wallpapers.size());
    for (qsizetype i = 0; i < m_wallpapers.size(); ++i) {
        const QString existingPath = m_wallpapers.at(i).toMap().value(Path).toString();
        if (!existingPath.isEmpty()) {
            previousByPath.insert(existingPath, i);
        }
    }
    const QString addedCollection = QStringLiteral("Added");
    next.reserve(next.size() + discovered.size());
    seen.reserve(seen.size() + discovered.size());

    for (const auto& value : discovered) {
        auto candidate = value.toMap();
        const QFileInfo file(candidate.value(Path).toString());
        if (!file.isFile()) {
            continue;
        }
        const QString canonical = file.canonicalFilePath();
        if (seen.contains(canonical)) {
            continue;
        }
        seen.insert(canonical);
        if (isManaged(value)) {
            candidate[Name] = managedName(value);
        }
        candidate[QStringLiteral("collection")] = addedCollection;
        const auto prevIt = previousByPath.constFind(file.absoluteFilePath());
        if (prevIt != previousByPath.constEnd()) {
            const QVariantMap previous = m_wallpapers.at(*prevIt).toMap();
            const QVariant prevColors = previous.value(Colors);
            if (!prevColors.toList().isEmpty()) {
                candidate[Colors] = prevColors;
            }
        }
        next.append(std::move(candidate));
    }
    if (next != m_wallpapers) {
        m_wallpapers = next;
        Q_EMIT wallpapersChanged();
    }
}
QVariantMap AppearanceLibrary::wallpaper(const QString& path) const
{
    for (const auto& value : m_wallpapers) {
        if (value.toMap().value(Path).toString() == path)
            return value.toMap();
    }
    return {{Path, path},
            {Name, QFileInfo(path).completeBaseName()},
            {QStringLiteral("collection"), QStringLiteral("Added")}};
}
QString AppearanceLibrary::imageSize(const QString& path) const
{
    const QString known = wallpaper(path).value(QStringLiteral("size")).toString();
    if (!known.isEmpty() || path.isEmpty())
        return known;
    if (QFileInfo(path).suffix().startsWith(QLatin1String("svg"), Qt::CaseInsensitive))
        return tr("Scalable artwork");
    return shownSize(QImageReader(path));
}
QVariantMap AppearanceLibrary::inspectImage(const QString& path)
{
    if (!acceptedImage(path))
        return {};
    QImageReader reader(path);
    const QSize size = reader.size();
    const QString shown = shownSize(reader);
    reader.setAutoTransform(true);
    reader.setScaledSize(size.scaled(64, 64, Qt::KeepAspectRatio));
    const auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    const auto chosen = PickerCore::quantizeArgb32(image.constBits(), image.width(), image.height(),
                                                   static_cast<int>(image.bytesPerLine()));
    QVariantList colors;
    colors.reserve(4);
    for (const uint32_t argb : chosen) {
        colors.append(QColor::fromRgba(argb).name());
    }
    const auto traits = PhosphorTheme::WallpaperScheme::measure(image);
    return {{Colors, std::move(colors)},
            {QStringLiteral("size"), shown},
            {QStringLiteral("colorfulness"), traits.colorfulness},
            {QStringLiteral("chroma"), traits.chroma},
            {QStringLiteral("luminance"), traits.luminance},
            {QStringLiteral("luminanceLow"), traits.luminanceLow},
            {QStringLiteral("luminanceHigh"), traits.luminanceHigh}};
}
bool AppearanceLibrary::clearWallpaper(const QString& screen, const QStringList& screens)
{
    const QPointer guard(this);
    cancel();
    // Someone who waits for a choice can delete the library.
    if (!guard)
        return false;
    fail(QString());
    auto next = m_store->values();
    const auto current = next.value(QStringLiteral("wallpapers")).toMap();
    QVariantMap kept;
    if (!screen.isEmpty()) {
        // The wallpaper of all the displays stays on the others.
        kept = current;
        for (const auto& other : screens) {
            const auto wallpaper = current.value(other, current.value(QString()));
            if (wallpaper.isValid())
                kept[other] = wallpaper;
        }
        kept.remove(QString());
        kept.remove(screen);
    }
    next[QStringLiteral("wallpapers")] = kept;
    // The palette follows a display that still has a picture. A display that is
    // not connected keeps its picture, but the palette does not follow it.
    const auto shows = [&](const QString& name) {
        return screens.contains(name) && kept.contains(name);
    };
    QString source = next.value(QStringLiteral("paletteScreen")).toString();
    if (!shows(source)) {
        const auto other = std::find_if(screens.cbegin(), screens.cend(), shows);
        source = other == screens.cend() ? (kept.isEmpty() ? QString() : screen) : *other;
    }
    next[QStringLiteral("paletteScreen")] = source;
    if (!kept.contains(source)) {
        next[QStringLiteral("wallpaperColors")] =
            PhosphorTheme::AppearanceStore::defaults().value(QStringLiteral("wallpaperColors"));
        return m_store->setValues(next);
    }
    // The colors can be the ones of the picture that went.
    const QString left = PhosphorTheme::WallpaperScheme::primaryWallpaper(next);
    const auto colors = wallpaper(left).value(Colors).toList();
    if (!colors.isEmpty())
        next[QStringLiteral("wallpaperColors")] = colors;
    if (!m_store->setValues(next))
        return false;
    if (!guard)
        return true;
    // The library did not measure that picture: choose it again, which does.
    if (colors.isEmpty() && acceptedImage(left)) {
        chooseWallpaper(left, source, kept.value(source).toMap().value(QStringLiteral("fit")).toString());
    }
    return true;
}
bool AppearanceLibrary::chooseWallpaper(const QString& path, const QString& screen, const QString& fit)
{
    const QString file = cleanPathOf(path);
    if (!acceptedImage(file))
        return fail(unreadableImageMessage());
    fail(QString());
    startChoice(++m_requestCount, file, screen, fit, {});
    return true;
}
void AppearanceLibrary::chooseWallpaper(const QString& path, const QString& screen, const QString& fit,
                                        WallpaperDone done)
{
    const QString file = cleanPathOf(path);
    const quint64 request = ++m_requestCount;
    m_checks.emplace(request, std::move(done));
    QPointer<AppearanceLibrary> guard(this);
    fail(QString());
    if (guard)
        updateBusy();
    QThreadPool::globalInstance()->start([guard, request, file, screen, fit] {
        const auto error = acceptedImage(file) ? std::nullopt : std::optional(notAnImage(file));
        QMetaObject::invokeMethod(
            qApp,
            [guard, request, file, screen, fit, error] {
                // It is not there after a newer choice or the end of all choices.
                auto check = guard ? guard->m_checks.extract(request) : decltype(guard->m_checks)::node_type();
                if (check.empty())
                    return;
                if (!error) {
                    guard->startChoice(request, file, screen, fit, std::move(check.mapped()));
                    return;
                }
                guard->updateBusy();
                // A newer choice has an error or a good end of its own.
                if (guard && request == guard->m_requestCount)
                    guard->fail(error->message);
                tell(check.mapped(), std::unexpected(*error));
            },
            Qt::QueuedConnection);
    });
}
void AppearanceLibrary::startChoice(quint64 request, const QString& path, const QString& screen, const QString& fit,
                                    WallpaperDone done)
{
    const auto generation = ++m_choiceGeneration;
    std::vector<WallpaperDone> replaced;
    if (WallpaperDone last = std::exchange(m_choiceDone, std::move(done)))
        replaced.push_back(std::move(last));
    while (!m_checks.empty() && m_checks.begin()->first < request)
        replaced.push_back(std::move(m_checks.extract(m_checks.begin()).mapped()));
    setWork(true, m_importing);
    const auto known = wallpaper(path);
    QPointer<AppearanceLibrary> guard(this);
    QThreadPool::globalInstance()->start([guard, request, generation, path, screen, fit, known] {
        auto details = inspectImage(path);
        if (!known.value(Colors).toList().isEmpty() && !details.isEmpty())
            details[Colors] = known.value(Colors);
        // The file changed after the check.
        const auto error = details.isEmpty() ? std::optional(notAnImage(path)) : std::nullopt;
        QMetaObject::invokeMethod(
            qApp,
            [guard, request, generation, path, screen, fit, details, error] {
                if (!guard || generation != guard->m_choiceGeneration)
                    return;
                // The choice is over here: the change of the settings below must not end it as replaced.
                WallpaperDone done = std::exchange(guard->m_choiceDone, nullptr);
                guard->setWork(false, guard->m_importing);
                if (error) {
                    if (guard && request == guard->m_requestCount)
                        guard->fail(error->message);
                    tell(done, std::unexpected(*error));
                    return;
                }
                auto next = guard->m_store->values();
                auto wallpapers = next.value(QStringLiteral("wallpapers")).toMap();
                if (screen.isEmpty())
                    wallpapers.clear();
                wallpapers[screen] = QVariantMap{{Path, path}, {QStringLiteral("fit"), fit}};
                next[QStringLiteral("wallpapers")] = wallpapers;
                next[QStringLiteral("paletteScreen")] = screen;
                next[QStringLiteral("wallpaperColors")] = details.value(Colors);
                if (PhosphorTheme::WallpaperScheme::primaryWallpaper(next) == path)
                    next[QStringLiteral("wallpaperTraits")] =
                        QVariantMap{{Path, path},
                                    {QStringLiteral("luminance"), details.value(QStringLiteral("luminance"))},
                                    {QStringLiteral("luminanceLow"), details.value(QStringLiteral("luminanceLow"))},
                                    {QStringLiteral("luminanceHigh"), details.value(QStringLiteral("luminanceHigh"))}};
                guard->m_isLanding = true;
                const bool isSaved = guard->m_store->setValues(next);
                // A handler of that change can delete the library.
                if (!guard)
                    return;
                guard->m_isLanding = false;
                if (!isSaved) {
                    tell(done,
                         std::unexpected(WallpaperError{.problem = WallpaperProblem::NotSaved,
                                                        .message = guard->m_store->error(),
                                                        .saveProblem = guard->m_store->saveProblem()}));
                    return;
                }
                for (auto& value : guard->m_wallpapers) {
                    auto entry = value.toMap();
                    if (entry.value(Path).toString() == path) {
                        entry[Colors] = details.value(Colors);
                        value = entry;
                    }
                }
                Q_EMIT guard->wallpapersChanged();
                tell(done, {});
            },
            Qt::QueuedConnection);
    });
    for (WallpaperDone& ended : replaced)
        tell(ended, std::unexpected(replacedChoice()));
}
void AppearanceLibrary::importImages(const QList<QUrl>& urls)
{
    if (urls.isEmpty())
        return;
    if (urls.size() > 32) {
        fail(tr("Add up to 32 images at a time."));
        return;
    }
    const QString directory = m_directory + QStringLiteral("/images");
    if (m_directory.isEmpty() || !QDir().mkpath(directory)) {
        fail(tr("Cannot create the wallpaper library."));
        return;
    }
    const auto generation = ++m_importGeneration;
    setWork(m_choosing, true);
    fail(QString());
    QPointer<AppearanceLibrary> guard(this);
    QThreadPool::globalInstance()->start([guard, generation, directory, urls] {
        QStringList errors;
        for (const auto& url : urls) {
            const auto path = url.toLocalFile();
            if (!url.isLocalFile() || inspectImage(path).isEmpty()) {
                errors.append(tr("Could not read %1.").arg(url.fileName()));
                continue;
            }
            QFile source(path);
            if (!source.open(QIODevice::ReadOnly)) {
                errors.append(source.errorString());
                continue;
            }
            const auto bytes = source.read(64 * 1024 * 1024 + 1);
            if (bytes.size() > 64 * 1024 * 1024) {
                errors.append(tr("%1 is too large.").arg(url.fileName()));
                continue;
            }
            const auto hash =
                QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(12));
            QSaveFile target(directory + u'/' + hash + u'-' + QFileInfo(path).fileName());
            if (!target.open(QIODevice::WriteOnly) || target.write(bytes) != bytes.size() || !target.commit())
                errors.append(tr("Could not add %1.").arg(url.fileName()));
        }
        QMetaObject::invokeMethod(
            qApp,
            [guard, generation, errors] {
                if (!guard || generation != guard->m_importGeneration)
                    return;
                guard->setWork(guard->m_choosing, false);
                guard->rescan();
                // An import with no errors keeps the error of a wallpaper
                // choice that ran beside it.
                if (!errors.isEmpty())
                    guard->fail(errors.join(u'\n'));
            },
            Qt::QueuedConnection);
    });
}
}
