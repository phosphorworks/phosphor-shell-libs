// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorShellPicker/AppearanceLibrary.h>
#include <PhosphorTheme/AppearanceStore.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <array>
#include <utility>
namespace PhosphorShellPicker {
namespace {
Q_LOGGING_CATEGORY(lcLooks, "phosphorshellpicker.looks")
const QString Settings = QStringLiteral("settings"), RecipeName = QStringLiteral("name"), Id = QStringLiteral("id");

struct BuiltInPresetSpec
{
    const char* id;
    const char* name;
};

constexpr std::array<BuiltInPresetSpec, 3> kBuiltInPresets{{
    {"phosphor", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Phosphor")},
    {"paper", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Paper")},
    {"ember", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Ember")},
}};

QVariantMap filterScopedSettings(const QVariantMap& values, bool wallpaper, bool bar)
{
    static const std::array<QString, 18> kBaseKeys{
        QStringLiteral("accent"),
        QStringLiteral("palette"),
        QStringLiteral("libraryPaletteName"),
        QStringLiteral("libraryPalette"),
        QStringLiteral("libraryPaletteFormat"),
        QStringLiteral("material"),
        QStringLiteral("followSystemColorScheme"),
        QStringLiteral("colorMode"),
        QStringLiteral("density"),
        QStringLiteral("radius"),
        QStringLiteral("glow"),
        QStringLiteral("uiFont"),
        QStringLiteral("monoFont"),
        QStringLiteral("textScale"),
        QStringLiteral("focusStop"),
        QStringLiteral("wallpaperScheme"),
        QStringLiteral("surfaceTint"),
        QStringLiteral("wallpaperColors"),
    };
    static const QString kWallpapersKey = QStringLiteral("wallpapers");
    static const QString kPaletteScreenKey = QStringLiteral("paletteScreen");
    static const std::array<QString, 35> kBarKeys{
        QStringLiteral("barLayout"),
        QStringLiteral("barInset"),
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
        QStringLiteral("edge"),
        QStringLiteral("media"),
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

    QVariantMap result;
    const auto copyIfPresent = [&values, &result](const QString& key) {
        const auto it = values.constFind(key);
        if (it != values.constEnd()) {
            result.insert(it.key(), it.value());
        }
    };
    for (const auto& key : kBaseKeys) {
        copyIfPresent(key);
    }
    if (wallpaper) {
        copyIfPresent(kWallpapersKey);
        copyIfPresent(kPaletteScreenKey);
    }
    if (bar) {
        for (const auto& key : kBarKeys) {
            copyIfPresent(key);
        }
    }
    return result;
}

const std::array<QVariantMap, 3>& builtInScopedSettings()
{
    static const std::array<QVariantMap, 3> kCached = [] {
        std::array<QVariantMap, 3> out;
        static const std::array<QString, 41> kPreservedKeys{
            QStringLiteral("barLayout"),
            QStringLiteral("statsStyle"),
            QStringLiteral("statsMetrics"),
            QStringLiteral("statsMemoryUnit"),
            QStringLiteral("statsInterval"),
            QStringLiteral("statsGpuId"),
            QStringLiteral("uiFont"),
            QStringLiteral("wallpaperScheme"),
            QStringLiteral("surfaceTint"),
            QStringLiteral("monoFont"),
            QStringLiteral("textScale"),
            QStringLiteral("libraryPaletteName"),
            QStringLiteral("libraryPalette"),
            QStringLiteral("libraryPaletteFormat"),
            QStringLiteral("wallpaperColors"),
            QStringLiteral("drawerFused"),
            QStringLiteral("dockEnabled"),
            QStringLiteral("dockEdge"),
            QStringLiteral("dockIconSize"),
            QStringLiteral("dockMagnify"),
            QStringLiteral("dockDownloads"),
            QStringLiteral("dockTrash"),
            QStringLiteral("dockAutoHide"),
            QStringLiteral("appsScope"),
            QStringLiteral("appsGrouping"),
            QStringLiteral("appsNames"),
            QStringLiteral("appsIndicators"),
            QStringLiteral("appsFocusPill"),
            QStringLiteral("appsBadges"),
            QStringLiteral("appsCounts"),
            QStringLiteral("appsLively"),
            QStringLiteral("appsLines"),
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

        for (std::size_t i = 0; i < kBuiltInPresets.size(); ++i) {
            auto settings = PhosphorTheme::AppearanceStore::defaults();
            if (i == 1) {
                settings[QStringLiteral("palette")] = QStringLiteral("wallpaper");
                settings[QStringLiteral("colorMode")] = QStringLiteral("light");
                settings[QStringLiteral("material")] = QStringLiteral("solid");
                settings[QStringLiteral("radius")] = 24;
                settings[QStringLiteral("glow")] = false;
            } else if (i == 2) {
                settings[QStringLiteral("palette")] = QStringLiteral("ember");
                settings[QStringLiteral("material")] = QStringLiteral("solid");
                settings[QStringLiteral("density")] = QStringLiteral("compact");
                settings[QStringLiteral("radius")] = 8;
                settings[QStringLiteral("glow")] = false;
                settings[QStringLiteral("edge")] = QStringLiteral("bottom");
                settings[QStringLiteral("media")] = false;
            }
            auto scoped = filterScopedSettings(settings, false, true);
            // Built-in styles preserve app visibility choices as well as user fonts and wallpaper colors.
            for (const auto& key : kPreservedKeys) {
                scoped.remove(key);
            }
            out[i] = std::move(scoped);
        }
        return out;
    }();
    return kCached;
}

QVariantMap makeBuiltInPresetMap(std::size_t index)
{
    const auto& spec = kBuiltInPresets[index];
    return QVariantMap{
        {Id, QString::fromLatin1(spec.id)},
        {RecipeName, AppearanceLibrary::tr(spec.name)},
        {Settings, builtInScopedSettings()[index]},
        {QStringLiteral("builtIn"), true},
    };
}

bool validName(const QString& name)
{
    return PhosphorTheme::AppearanceStore::validName(name);
}
std::unexpected<PresetError> refused(PresetProblem problem, const QString& message)
{
    return std::unexpected(PresetError{problem, message});
}
QString badNameMessage()
{
    return AppearanceLibrary::tr("Choose a unique name using 1–60 printable characters.");
}
bool isIncluded(const QString& id)
{
    return std::ranges::any_of(kBuiltInPresets, [&id](const BuiltInPresetSpec& spec) {
        return id == QLatin1StringView(spec.id);
    });
}
constexpr qsizetype MaximumPresetsSize = 1024 * 1024;

bool saveJson(const QString& path, const QJsonObject& object, qsizetype maximum = 65536)
{
    QSaveFile file(path);
    const auto bytes = QJsonDocument(object).toJson();
    if (bytes.size() > maximum)
        return false;
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
}
QVariantMap AppearanceLibrary::scopedSettings(const QVariantMap& values, bool wallpaper, bool bar)
{
    return filterScopedSettings(values, wallpaper, bar);
}
QVariantList AppearanceLibrary::presets() const
{
    QVariantList result;
    result.reserve(static_cast<qsizetype>(kBuiltInPresets.size()) + m_saved.size());
    for (std::size_t i = 0; i < kBuiltInPresets.size(); ++i) {
        result.append(makeBuiltInPresetMap(i));
    }
    for (const auto& saved : m_saved) {
        result.append(saved);
    }
    return result;
}
QVariantMap AppearanceLibrary::recipe(const QString& id) const
{
    if (id == QStringLiteral("imported"))
        return m_imported;
    for (std::size_t i = 0; i < kBuiltInPresets.size(); ++i) {
        if (id == QLatin1StringView(kBuiltInPresets[i].id)) {
            return makeBuiltInPresetMap(i);
        }
    }
    for (const auto& value : m_saved) {
        const QVariantMap map = value.toMap();
        if (map.value(Id).toString() == id)
            return map;
    }
    return {};
}
QVariantMap AppearanceLibrary::normalizeRecipe(const QVariantMap& value, QStringList& dropped)
{
    if (!validName(value.value(RecipeName).toString())
        || value.value(Settings).metaType().id() != QMetaType::QVariantMap)
        return {};
    // A recipe that an earlier version saved has the keys of that version.
    // Only the keys that a look applies count: others are left out.
    auto source = scopedSettings(PhosphorTheme::AppearanceStore::upgrade(value.value(Settings).toMap()), true, true);
    // Before the setting "accent", the accent was always the primary color. A
    // look with a palette of that time must not take the accent of now.
    static const QString kAccent = QStringLiteral("accent");
    if (source.contains(QStringLiteral("palette")) && !source.contains(kAccent))
        source.insert(kAccent, PhosphorTheme::AppearanceStore::defaults().value(kAccent));
    QStringList bad;
    const auto validated = PhosphorTheme::AppearanceStore::sanitize(source, &bad);
    QVariantMap settings;
    for (auto it = source.cbegin(); it != source.cend(); ++it) {
        if (!bad.contains(it.key()))
            settings.insert(it.key(), validated.value(it.key()));
    }
    dropped = bad;
    if (settings.isEmpty())
        return {};
    return {{RecipeName, value.value(RecipeName).toString().trimmed()}, {Settings, settings}};
}
QString AppearanceLibrary::presetsPath() const
{
    return m_directory + QStringLiteral("/presets.json");
}
bool AppearanceLibrary::loadPresets()
{
    const QString before = notice();
    const bool loaded = readPresets();
    if (notice() != before)
        Q_EMIT noticeChanged();
    return loaded;
}
QString AppearanceLibrary::unreadablePresetsMessage() const
{
    return tr("Your saved looks cannot be read, so they are not overwritten. Fix or remove %1.").arg(presetsPath());
}
std::optional<QByteArray> AppearanceLibrary::presetsBytes() const
{
    QFile file(presetsPath());
    if (m_directory.isEmpty() || QFileInfo(file).isDir() || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return file.read(MaximumPresetsSize + 1);
}
bool AppearanceLibrary::readPresets()
{
    m_presetsBytes.reset();
    m_presetsUnreadable = false;
    if (m_directory.isEmpty())
        return true;
    // A directory is not a file of looks, and a write cannot replace it.
    QFile file(presetsPath());
    if (!file.exists() || QFileInfo(presetsPath()).isDir())
        return true;
    // A file that cannot be read as a whole is not overwritten: a write
    // would lose every look in it.
    const auto unreadable = [this] {
        m_presetsUnreadable = true;
        return fail(unreadablePresetsMessage());
    };
    m_presetsBytes = presetsBytes();
    if (!m_presetsBytes || m_presetsBytes->size() > MaximumPresetsSize)
        return unreadable();
    const QByteArray bytes = *m_presetsBytes;
    const auto root = QJsonDocument::fromJson(bytes).object();
    const auto entries = root.value(QStringLiteral("presets")).toArray();
    if (root.value(QStringLiteral("version")).toInt() != 1 || !root.value(QStringLiteral("presets")).isArray()
        || entries.size() > 64)
        return unreadable();
    // Until here, the notice and the original of the file before stay: when the
    // user breaks or removes that file, the next write still keeps the copy.
    m_presetsOriginal.clear();
    m_removedLooks.clear();
    m_cleanedLooks.clear();
    m_presetsCopy.clear();
    m_presetsCopyError.clear();
    // One bad look, or one bad value in a look, costs only that look or that
    // value. The first write keeps the original file as a copy.
    QSet<QString> ids, names;
    QVariantList loaded;
    for (const auto& entry : entries) {
        QStringList dropped;
        auto value = normalizeRecipe(entry.toObject().toVariantMap(), dropped);
        const auto id = entry.toObject().value(Id).toString();
        const auto name = value.value(RecipeName).toString().toCaseFolded();
        if (value.isEmpty() || QUuid(id).isNull() || ids.contains(id) || names.contains(name)) {
            const QString shown = entry.toObject().value(RecipeName).toString().trimmed();
            qCWarning(lcLooks) << "the saved look" << shown << "is not valid, so it is not loaded";
            m_removedLooks.append(shown.isEmpty() ? tr("a look without a name") : shown);
            continue;
        }
        if (!dropped.isEmpty()) {
            qCWarning(lcLooks) << "the saved look" << value.value(RecipeName).toString()
                               << "has values that are not valid:" << dropped;
            m_cleanedLooks.append(value.value(RecipeName).toString());
        }
        value[Id] = id;
        ids.insert(id);
        names.insert(name);
        loaded.append(value);
    }
    m_saved = loaded;
    if (!m_removedLooks.isEmpty() || !m_cleanedLooks.isEmpty())
        m_presetsOriginal = bytes;
    return true;
}
QString AppearanceLibrary::notice() const
{
    QStringList parts;
    if (!m_removedLooks.isEmpty())
        parts.append(tr("These saved looks are not valid and are not shown: %1.")
                         .arg(PhosphorTheme::AppearanceStore::someNames(m_removedLooks)));
    if (!m_cleanedLooks.isEmpty())
        parts.append(tr("These saved looks had values that are not valid, which were reset: %1.")
                         .arg(PhosphorTheme::AppearanceStore::someNames(m_cleanedLooks)));
    if (parts.isEmpty())
        return {};
    if (!m_presetsCopyError.isEmpty() && !m_presetsOriginal.isEmpty())
        parts.append(tr("A copy of the original file could not be kept (%1). The next change tries the copy again.")
                         .arg(m_presetsCopyError));
    else if (!m_presetsCopyError.isEmpty())
        parts.append(tr("A copy of the original file could not be kept (%1), so those looks and values are lost.")
                         .arg(m_presetsCopyError));
    else if (m_presetsCopy.isEmpty())
        parts.append(tr("The next change keeps a copy of the original file."));
    else
        parts.append(tr("A copy of the original file is %1.").arg(m_presetsCopy));
    return parts.join(u' ');
}
std::expected<void, PresetError> AppearanceLibrary::refreshPresets()
{
    // The user edited the file, or fixed or removed one that could not be
    // read: its looks load first, so that a change goes onto them.
    if (m_presetsUnreadable || presetsBytes() != m_presetsBytes) {
        const auto before = m_saved;
        // The error of the file from before is over. Another error stays.
        if (loadPresets() && m_error == unreadablePresetsMessage())
            fail(QString());
        if (m_saved != before)
            Q_EMIT presetsChanged();
    }
    if (m_presetsUnreadable)
        return refused(PresetProblem::NotSaved, unreadablePresetsMessage());
    return {};
}
std::expected<void, PresetError> AppearanceLibrary::refreshFor(const QString& id)
{
    // The user can have edited the look in the file. A look that the library
    // has can go out while the file is broken.
    if (isIncluded(id))
        return {};
    if (const auto readable = refreshPresets(); !readable && recipe(id).isEmpty())
        return readable;
    return {};
}
std::expected<void, PresetError> AppearanceLibrary::writePresets(const QVariantList& presets)
{
    if (presets.size() > 64)
        return refused(PresetProblem::NotSaved, tr("You can save up to 64 looks. Remove one before adding another."));
    const QString before = notice();
    if (!m_presetsOriginal.isEmpty() && !m_directory.isEmpty()) {
        // The user can have removed the folder too.
        QDir().mkpath(m_directory);
        // A copy that fails does not stop the save. The original bytes stay
        // until a save replaces the file, so a save that also fails tries the
        // copy again the next time.
        QString error;
        m_presetsCopy = PhosphorTheme::AppearanceStore::keepCopy(presetsPath(), m_presetsOriginal, &error);
        if (m_presetsCopy.isEmpty()) {
            m_presetsCopyError = error.isEmpty() ? tr("unknown error") : error;
        } else {
            m_presetsOriginal.clear();
            m_presetsCopyError.clear();
        }
    }
    const QJsonObject document{{QStringLiteral("version"), 1},
                               {QStringLiteral("presets"), QJsonArray::fromVariantList(presets)}};
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory)
        || !saveJson(presetsPath(), document, MaximumPresetsSize)) {
        if (notice() != before)
            Q_EMIT noticeChanged();
        return refused(PresetProblem::NotSaved,
                       tr("Could not save your looks. Check the folder permissions and available space."));
    }
    m_presetsOriginal.clear();
    m_presetsBytes = QJsonDocument(document).toJson();
    m_saved = presets;
    fail(QString());
    Q_EMIT presetsChanged();
    if (notice() != before)
        Q_EMIT noticeChanged();
    return {};
}
std::expected<QString, PresetError> AppearanceLibrary::keepRecipe(const QString& name, QVariantMap recipe, bool replace)
{
    if (const auto writable = refreshPresets(); !writable)
        return std::unexpected(writable.error());
    if (!validName(name))
        return refused(PresetProblem::NotValid, badNameMessage());
    const QString trimmed = name.trimmed();
    for (const auto& spec : kBuiltInPresets) {
        if (tr(spec.name).compare(trimmed, Qt::CaseInsensitive) == 0)
            return refused(PresetProblem::Included, badNameMessage());
    }
    auto next = m_saved;
    const auto same = std::ranges::find_if(next, [&trimmed](const QVariant& value) {
        return value.toMap().value(RecipeName).toString().compare(trimmed, Qt::CaseInsensitive) == 0;
    });
    const bool isNew = same == next.end();
    if (!isNew && !replace)
        return refused(PresetProblem::NameTaken, badNameMessage());
    const QString id = isNew ? QUuid::createUuid().toString() : same->toMap().value(Id).toString();
    recipe[Id] = id;
    recipe[RecipeName] = trimmed;
    if (isNew)
        next.append(recipe);
    else
        *same = recipe;
    return writePresets(next).transform([&id] {
        return id;
    });
}
std::expected<QString, PresetError> AppearanceLibrary::storePreset(const QString& name, bool wallpaper, bool bar,
                                                                   bool replace)
{
    // Not the defaults of a failed load: the values of the user.
    if (m_store->neverRead())
        return refused(PresetProblem::NotSaved, m_store->error());
    return keepRecipe(name, {{Settings, scopedSettings(m_store->values(), wallpaper, bar)}}, replace);
}
bool AppearanceLibrary::savePreset(const QString& name, bool wallpaper, bool bar)
{
    return report(storePreset(name, wallpaper, bar, false));
}
std::expected<void, PresetError> AppearanceLibrary::deletePreset(const QString& id)
{
    const QString missing = tr("This saved look is no longer available.");
    if (const auto writable = refreshPresets(); !writable)
        return writable;
    if (isIncluded(id))
        return refused(PresetProblem::Included, missing);
    auto next = m_saved;
    const auto removed = next.removeIf([&id](const QVariant& value) {
        return value.toMap().value(Id).toString() == id;
    });
    if (removed == 0)
        return refused(PresetProblem::NotFound, missing);
    return writePresets(next);
}
bool AppearanceLibrary::removePreset(const QString& id)
{
    return report(deletePreset(id));
}
std::expected<QVariantMap, PresetError> AppearanceLibrary::readRecipe(const QString& path)
{
    const auto notValid = [](const QString& message) {
        return refused(PresetProblem::NotValid, message);
    };
    // A read of a pipe or a device can wait without an end.
    const QFileInfo info(path);
    if (info.exists() && !info.isFile())
        return notValid(tr("Choose a local preset file."));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return notValid(file.errorString());
    if (file.size() > 65536)
        return notValid(tr("The preset is too large."));
    auto root = QJsonDocument::fromJson(file.readAll()).object();
    const auto kind = root.value(QStringLiteral("kind")).toString();
    // Accept the existing native version-1 settings export as well as named
    // appearance recipes. Browser study documents use a different contract.
    if (root.value(QStringLiteral("version")).toInt() != 1
        || (root.contains(QStringLiteral("kind")) && !root.value(QStringLiteral("kind")).isString())
        || (!kind.isEmpty() && kind != QStringLiteral("phosphor-appearance")))
        return notValid(tr("Choose a Phosphor appearance preset (version 1)."));
    if (kind.isEmpty() && !root.contains(RecipeName))
        root[RecipeName] = info.completeBaseName();
    // An import refuses a preset with a bad value and names it: nothing is
    // lost, and the user can fix the file.
    QStringList bad;
    const auto normalized = normalizeRecipe(root.toVariantMap(), bad);
    if (!bad.isEmpty())
        return notValid(tr("This preset has an invalid value for %1.")
                            .arg(PhosphorTheme::AppearanceStore::settingLabel(bad.first())));
    if (normalized.isEmpty())
        return notValid(tr("This preset contains invalid appearance settings."));
    return normalized;
}
bool AppearanceLibrary::inspectImport(const QUrl& url)
{
    m_imported.clear();
    Q_EMIT importedChanged();
    if (!url.isLocalFile())
        return fail(tr("Choose a local preset file."));
    const auto recipe = readRecipe(url.toLocalFile());
    if (!recipe)
        return report(recipe);
    m_imported = *recipe;
    fail(QString());
    Q_EMIT importedChanged();
    return true;
}
std::expected<QString, PresetError> AppearanceLibrary::addPresetFile(const QString& path, bool replace)
{
    return readRecipe(path).and_then([this, replace](const QVariantMap& recipe) {
        return keepRecipe(recipe.value(RecipeName).toString(), recipe, replace);
    });
}
bool AppearanceLibrary::previewPreset(const QString& id, bool wallpaper, bool bar)
{
    const auto selected = recipe(id);
    if (selected.isEmpty())
        return fail(tr("This look is no longer available."));
    const auto settings = scopedSettings(selected.value(Settings).toMap(), wallpaper, bar);
    for (const auto& value : settings.value(QStringLiteral("wallpapers")).toMap()) {
        const QFileInfo image(value.toMap().value(QStringLiteral("path")).toString());
        if (!image.isFile() || !image.isReadable() || inspectImage(image.absoluteFilePath()).isEmpty())
            return fail(tr(
                "A wallpaper in this preset cannot be opened. Preview it without wallpapers or add the image first."));
    }
    auto next = m_store->values();
    // A look of an earlier version does not name the screen of its palette, and
    // the screen of the look before it can have no wallpaper here.
    if (settings.contains(QStringLiteral("wallpapers")))
        next[QStringLiteral("paletteScreen")] = QString();
    // A look with another palette keeps the saved palette of the user, which it does not show.
    const bool hasSaved = settings.value(QStringLiteral("palette")).toString() == QLatin1String("library");
    for (auto it = settings.cbegin(); it != settings.cend(); ++it) {
        if (hasSaved || !it.key().startsWith(QLatin1String("libraryPalette")))
            next[it.key()] = it.value();
    }
    const QPointer guard(this);
    const bool isSet = m_store->setValues(next);
    // A handler of that change can delete the library.
    if (guard)
        fail(isSet ? QString() : m_store->error());
    return isSet;
}
bool AppearanceLibrary::saveImported(const QString& name)
{
    if (const auto writable = refreshPresets(); !writable)
        return report(writable);
    if (m_imported.isEmpty())
        return fail(badNameMessage());
    return report(keepRecipe(name, m_imported, false));
}
std::expected<void, PresetError> AppearanceLibrary::exportRecipe(const QString& id, const QString& path) const
{
    auto selected = recipe(id);
    if (selected.isEmpty())
        return refused(PresetProblem::NotFound, tr("Choose a saved look and a local destination."));
    selected.remove(Id);
    selected.remove(QStringLiteral("builtIn"));
    selected[QStringLiteral("kind")] = QStringLiteral("phosphor-appearance");
    selected[QStringLiteral("version")] = 1;
    if (!saveJson(path, QJsonObject::fromVariantMap(selected)))
        return refused(PresetProblem::NotSaved, tr("Could not export this look."));
    return {};
}
std::expected<void, PresetError> AppearanceLibrary::writePresetFile(const QString& id, const QString& path,
                                                                    bool replace)
{
    if (const auto readable = refreshFor(id); !readable)
        return readable;
    // "imported" is the look of the import dialog, which is not saved.
    if (id == QLatin1String("imported") || recipe(id).isEmpty())
        return refused(PresetProblem::NotFound, tr("This look is no longer available."));
    const QFileInfo file(path);
    if (file.exists() && !file.isFile())
        return refused(PresetProblem::NotValid, tr("Choose a saved look and a local destination."));
    if (file.exists() && !replace)
        return refused(PresetProblem::FileExists, tr("The file exists."));
    return exportRecipe(id, path);
}
bool AppearanceLibrary::exportPreset(const QString& id, const QUrl& url)
{
    if (!url.isLocalFile())
        return fail(tr("Choose a saved look and a local destination."));
    if (const auto readable = refreshFor(id); !readable)
        return report(readable);
    return report(exportRecipe(id, url.toLocalFile()));
}
}
