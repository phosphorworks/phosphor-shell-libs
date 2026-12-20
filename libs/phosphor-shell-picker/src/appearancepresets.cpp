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
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <array>
#include <utility>
namespace PhosphorShellPicker {
namespace {
const QString Settings = QStringLiteral("settings"), RecipeName = QStringLiteral("name"), Id = QStringLiteral("id");

struct BuiltInPresetSpec
{
    const char* id;
    const char* name;
    const char* description;
};

constexpr std::array<BuiltInPresetSpec, 3> kBuiltInPresets{{
    {"phosphor", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Phosphor"),
     QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary",
                       "The original spectrum. Glass, light and room to breathe.")},
    {"paper", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Paper"),
     QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "A light canvas. Soft edges and a quieter glow.")},
    {"ember", QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Ember"),
     QT_TRANSLATE_NOOP("PhosphorShellPicker::AppearanceLibrary", "Honey, clay and rose. A compact, grounded look.")},
}};

QVariantMap filterScopedSettings(const QVariantMap& values, bool wallpaper, bool bar)
{
    static const std::array<QString, 20> kBaseKeys{
        QStringLiteral("palette"),
        QStringLiteral("libraryPaletteName"),
        QStringLiteral("libraryPalette"),
        QStringLiteral("material"),
        QStringLiteral("followSystemColorScheme"),
        QStringLiteral("darkMaterial"),
        QStringLiteral("density"),
        QStringLiteral("radius"),
        QStringLiteral("gap"),
        QStringLiteral("glow"),
        QStringLiteral("uiFont"),
        QStringLiteral("monoFont"),
        QStringLiteral("textScale"),
        QStringLiteral("focusStop"),
        QStringLiteral("wallpaperScheme"),
        QStringLiteral("surfaceTint"),
        QStringLiteral("wallpaperColors"),
        QStringLiteral("surfacePacks"),
        QStringLiteral("surfaceEffect"),
        QStringLiteral("desktopStyle"),
    };
    static const QString kWallpapersKey = QStringLiteral("wallpapers");
    static const std::array<QString, 33> kBarKeys{
        QStringLiteral("barLayout"),
        QStringLiteral("barInset"),
        QStringLiteral("drawerFused"),
        QStringLiteral("dockEnabled"),
        QStringLiteral("dockEdge"),
        QStringLiteral("dockIconSize"),
        QStringLiteral("dockMagnify"),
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
        static const std::array<QString, 35> kPreservedKeys{
            QStringLiteral("uiFont"),
            QStringLiteral("wallpaperScheme"),
            QStringLiteral("surfaceTint"),
            QStringLiteral("monoFont"),
            QStringLiteral("textScale"),
            QStringLiteral("libraryPaletteName"),
            QStringLiteral("libraryPalette"),
            QStringLiteral("wallpaperColors"),
            QStringLiteral("surfacePacks"),
            QStringLiteral("surfaceEffect"),
            QStringLiteral("desktopStyle"),
            QStringLiteral("drawerFused"),
            QStringLiteral("dockEnabled"),
            QStringLiteral("dockEdge"),
            QStringLiteral("dockIconSize"),
            QStringLiteral("dockMagnify"),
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
                settings[QStringLiteral("material")] = QStringLiteral("light");
                settings[QStringLiteral("radius")] = 24;
                settings[QStringLiteral("gap")] = 22;
                settings[QStringLiteral("glow")] = false;
            } else if (i == 2) {
                settings[QStringLiteral("palette")] = QStringLiteral("ember");
                settings[QStringLiteral("material")] = QStringLiteral("solid");
                settings[QStringLiteral("density")] = QStringLiteral("compact");
                settings[QStringLiteral("radius")] = 8;
                settings[QStringLiteral("gap")] = 10;
                settings[QStringLiteral("glow")] = false;
                settings[QStringLiteral("edge")] = QStringLiteral("bottom");
                settings[QStringLiteral("media")] = false;
            }
            auto scoped = filterScopedSettings(settings, false, true);
            // Built-in styles preserve app visibility choices as well as user fonts, effects and wallpaper colors.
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
        {QStringLiteral("description"), AppearanceLibrary::tr(spec.description)},
        {Settings, builtInScopedSettings()[index]},
        {QStringLiteral("builtIn"), true},
    };
}

bool validName(const QString& name)
{
    return !name.trimmed().isEmpty() && name.size() <= 60 && std::all_of(name.cbegin(), name.cend(), [](QChar c) {
        return c.isPrint();
    });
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
QVariantMap AppearanceLibrary::normalizeRecipe(const QVariantMap& value)
{
    if (!validName(value.value(RecipeName).toString())
        || value.value(Settings).metaType().id() != QMetaType::QVariantMap)
        return {};
    QVariantMap validated;
    // A recipe that an earlier version saved has the keys of that version.
    const auto source = PhosphorTheme::AppearanceStore::upgrade(value.value(Settings).toMap());
    if (source.isEmpty() || !PhosphorTheme::AppearanceStore::validate(source, validated))
        return {};
    const auto settings = scopedSettings(source, true, true);
    if (settings.isEmpty())
        return {};
    return {{RecipeName, value.value(RecipeName).toString().trimmed()}, {Settings, settings}};
}
void AppearanceLibrary::loadPresets()
{
    if (m_directory.isEmpty())
        return;
    QFile file(m_directory + QStringLiteral("/presets.json"));
    if (!file.exists())
        return;
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
        fail(tr("Could not read your saved looks."));
        return;
    }
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    const auto entries = root.value(QStringLiteral("presets")).toArray();
    if (root.value(QStringLiteral("version")).toInt() != 1 || !root.value(QStringLiteral("presets")).isArray()
        || entries.size() > 64) {
        fail(tr("The saved looks file is invalid."));
        return;
    }
    QSet<QString> ids, names;
    QVariantList loaded;
    for (const auto& entry : entries) {
        auto value = normalizeRecipe(entry.toObject().toVariantMap());
        const auto id = entry.toObject().value(Id).toString();
        const auto name = value.value(RecipeName).toString().toCaseFolded();
        if (value.isEmpty() || QUuid(id).isNull() || ids.contains(id) || names.contains(name)) {
            fail(tr("The saved looks file is invalid."));
            return;
        }
        value[Id] = id;
        ids.insert(id);
        names.insert(name);
        loaded.append(value);
    }
    m_saved = loaded;
}
bool AppearanceLibrary::writePresets(const QVariantList& presets)
{
    if (presets.size() > 64)
        return fail(tr("You can save up to 64 looks. Remove one before adding another."));
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory)
        || !saveJson(
            m_directory + QStringLiteral("/presets.json"),
            {{QStringLiteral("version"), 1}, {QStringLiteral("presets"), QJsonArray::fromVariantList(presets)}},
            1024 * 1024))
        return fail(tr("Could not save your looks. Check the folder permissions and available space."));
    m_saved = presets;
    fail(QString());
    Q_EMIT presetsChanged();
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
    const auto normalized = normalizeRecipe(root.toVariantMap());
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
    for (auto it = settings.cbegin(); it != settings.cend(); ++it)
        next[it.key()] = it.value();
    if (!m_store->setValues(next))
        return fail(m_store->error());
    fail(QString());
    return true;
}
bool AppearanceLibrary::saveImported(const QString& name)
{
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
    selected.remove(QStringLiteral("description"));
    selected[QStringLiteral("kind")] = QStringLiteral("phosphor-appearance");
    selected[QStringLiteral("version")] = 1;
    if (!saveJson(url.toLocalFile(), QJsonObject::fromVariantMap(selected)))
        return fail(tr("Could not export this look."));
    fail(QString());
    return true;
}
}
