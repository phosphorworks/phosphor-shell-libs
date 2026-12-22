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
#include <QSaveFile>
#include <QSet>
#include <QUuid>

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
bool AppearanceLibrary::readPresets()
{
    m_presetsUnreadable = false;
    m_presetsOriginal.clear();
    m_removedLooks.clear();
    m_cleanedLooks.clear();
    m_presetsCopy.clear();
    m_presetsCopyError.clear();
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
        return fail(
            tr("Your saved looks cannot be read, so they are not overwritten. Fix or remove %1.").arg(presetsPath()));
    };
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
        return unreadable();
    const QByteArray bytes = file.readAll();
    const auto root = QJsonDocument::fromJson(bytes).object();
    const auto entries = root.value(QStringLiteral("presets")).toArray();
    if (root.value(QStringLiteral("version")).toInt() != 1 || !root.value(QStringLiteral("presets")).isArray()
        || entries.size() > 64)
        return unreadable();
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
        parts.append(tr("A copy of the original file could not be kept (%1). The file still has those looks and "
                        "values, and the next change tries the copy again.")
                         .arg(m_presetsCopyError));
    else if (!m_presetsCopyError.isEmpty())
        parts.append(tr("A copy of the original file could not be kept (%1), so those looks and values are lost.")
                         .arg(m_presetsCopyError));
    else if (m_presetsCopy.isEmpty())
        parts.append(tr("The next change keeps a copy of the file."));
    else
        parts.append(tr("A copy of the original file is %1.").arg(m_presetsCopy));
    return parts.join(u' ');
}
bool AppearanceLibrary::presetsWritable()
{
    // The user fixed or removed a file that could not be read: its looks
    // load first, so that a change goes onto them.
    if (m_presetsUnreadable) {
        const auto before = m_saved;
        loadPresets();
        if (m_saved != before)
            Q_EMIT presetsChanged();
    }
    return !m_presetsUnreadable;
}
bool AppearanceLibrary::writePresets(const QVariantList& presets)
{
    if (presets.size() > 64)
        return fail(tr("You can save up to 64 looks. Remove one before adding another."));
    const QString before = notice();
    if (!m_presetsOriginal.isEmpty() && !m_directory.isEmpty()) {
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
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory)
        || !saveJson(
            presetsPath(),
            {{QStringLiteral("version"), 1}, {QStringLiteral("presets"), QJsonArray::fromVariantList(presets)}},
            1024 * 1024)) {
        if (notice() != before)
            Q_EMIT noticeChanged();
        return fail(tr("Could not save your looks. Check the folder permissions and available space."));
    }
    m_presetsOriginal.clear();
    m_saved = presets;
    fail(QString());
    Q_EMIT presetsChanged();
    if (notice() != before)
        Q_EMIT noticeChanged();
    return true;
}
QString AppearanceLibrary::uniqueName(const QString& name) const
{
    if (!validName(name))
        return {};
    const QString trimmed = name.trimmed();
    for (const auto& spec : kBuiltInPresets) {
        if (tr(spec.name).compare(trimmed, Qt::CaseInsensitive) == 0) {
            return {};
        }
    }
    for (const auto& value : m_saved) {
        if (value.toMap().value(RecipeName).toString().compare(trimmed, Qt::CaseInsensitive) == 0)
            return {};
    }
    return trimmed;
}
bool AppearanceLibrary::savePreset(const QString& name, bool wallpaper, bool bar)
{
    if (!presetsWritable())
        return false;
    const auto valid = uniqueName(name);
    if (valid.isEmpty())
        return fail(tr("Choose a unique name using 1–60 printable characters."));
    auto next = m_saved;
    next.append(QVariantMap{{Id, QUuid::createUuid().toString()},
                            {RecipeName, valid},
                            {Settings, scopedSettings(m_store->values(), wallpaper, bar)}});
    return writePresets(next);
}
bool AppearanceLibrary::removePreset(const QString& id)
{
    if (!presetsWritable())
        return false;
    auto next = m_saved;
    for (qsizetype i = 0; i < next.size(); ++i) {
        if (next[i].toMap().value(Id).toString() == id) {
            next.removeAt(i);
            return writePresets(next);
        }
    }
    return fail(tr("This saved look is no longer available."));
}
bool AppearanceLibrary::inspectImport(const QUrl& url)
{
    m_imported.clear();
    Q_EMIT importedChanged();
    if (!url.isLocalFile())
        return fail(tr("Choose a local preset file."));
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());
    if (file.size() > 65536)
        return fail(tr("The preset is too large."));
    auto root = QJsonDocument::fromJson(file.readAll()).object();
    const auto kind = root.value(QStringLiteral("kind")).toString();
    // Accept the existing native version-1 settings export as well as named
    // appearance recipes. Browser study documents use a different contract.
    if (root.value(QStringLiteral("version")).toInt() != 1
        || (root.contains(QStringLiteral("kind")) && !root.value(QStringLiteral("kind")).isString())
        || (!kind.isEmpty() && kind != QStringLiteral("phosphor-appearance")))
        return fail(tr("Choose a Phosphor appearance preset (version 1)."));
    if (kind.isEmpty() && !root.contains(RecipeName))
        root[RecipeName] = QFileInfo(url.toLocalFile()).completeBaseName();
    // An import refuses a preset with a bad value and names it: nothing is
    // lost, and the user can fix the file.
    QStringList bad;
    const auto normalized = normalizeRecipe(root.toVariantMap(), bad);
    if (!bad.isEmpty())
        return fail(tr("This preset has an invalid value for %1.")
                        .arg(PhosphorTheme::AppearanceStore::settingLabel(bad.first())));
    if (normalized.isEmpty())
        return fail(tr("This preset contains invalid appearance settings."));
    m_imported = normalized;
    fail(QString());
    Q_EMIT importedChanged();
    return true;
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
    if (!m_store->setValues(next))
        return fail(m_store->error());
    fail(QString());
    return true;
}
bool AppearanceLibrary::saveImported(const QString& name)
{
    if (!presetsWritable())
        return false;
    const auto valid = uniqueName(name);
    if (valid.isEmpty() || m_imported.isEmpty())
        return fail(tr("Choose a unique name using 1–60 printable characters."));
    auto value = m_imported;
    value[Id] = QUuid::createUuid().toString();
    value[RecipeName] = valid;
    auto next = m_saved;
    next.append(value);
    return writePresets(next);
}
bool AppearanceLibrary::exportPreset(const QString& id, const QUrl& url)
{
    auto selected = recipe(id);
    if (selected.isEmpty() || !url.isLocalFile())
        return fail(tr("Choose a saved look and a local destination."));
    selected.remove(Id);
    selected.remove(QStringLiteral("builtIn"));
    selected[QStringLiteral("kind")] = QStringLiteral("phosphor-appearance");
    selected[QStringLiteral("version")] = 1;
    if (!saveJson(url.toLocalFile(), QJsonObject::fromVariantMap(selected)))
        return fail(tr("Could not export this look."));
    fail(QString());
    return true;
}
}
