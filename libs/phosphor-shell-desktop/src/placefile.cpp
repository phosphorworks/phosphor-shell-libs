// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "placefile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <optional>
#include <utility>

namespace PhosphorShellDesktop {

namespace {

constexpr QLatin1String kVersion("version");
constexpr QLatin1String kMonitors("monitors");
constexpr QLatin1String kPlaces("places");
constexpr QLatin1String kIdentity("identity");
constexpr QLatin1String kName("name");
constexpr QLatin1String kHadTwin("hadTwin");
constexpr QLatin1String kMonitor("monitor");
constexpr QLatin1String kColumn("column");
constexpr QLatin1String kRow("row");
constexpr QLatin1String kGone("gone");

bool canSave(const QByteArray& name)
{
    return !name.isEmpty() && name.size() <= kMaxNameBytes && !name.contains('/') && !name.contains('\0');
}

std::optional<double> coordinate(const QJsonValue& value)
{
    const double number = value.toDouble(-1);
    if (!std::isfinite(number) || number < 0 || number > kMaxCells - 1) {
        return std::nullopt;
    }
    return number;
}

std::optional<SavedPlace> placeFrom(const QJsonValue& value, std::size_t monitors)
{
    const QJsonObject object = value.toObject();
    const std::optional<double> column = coordinate(object.value(kColumn));
    const std::optional<double> row = coordinate(object.value(kRow));
    const qint64 monitor = object.value(kMonitor).toInteger(-1);
    const QJsonValue gone = object.value(kGone);
    const qint64 goneNumber = gone.isUndefined() ? 0 : gone.toInteger(-1);
    if (!column || !row || monitor < 0 || monitor >= qint64(monitors) || goneNumber < 0
        || goneNumber > kMaxGoneNumber) {
        return std::nullopt;
    }
    return SavedPlace{int(monitor), rounded({*column, *row}), goneNumber};
}

} // namespace

ParsedPlaces parsePlaces(const QByteArray& text)
{
    ParsedPlaces parsed;
    if (text.isEmpty()) {
        // There is nothing to keep, so it is not broken.
        parsed.problem = QStringLiteral("the file is empty");
        return parsed;
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError) {
        parsed.isBroken = true;
        parsed.problem = QStringLiteral("%1 at byte %2").arg(error.errorString()).arg(error.offset);
        return parsed;
    }
    const QJsonObject root = document.object();
    if (root.contains(kVersion) && !root.value(kVersion).isDouble()) {
        parsed.isUnknown = true;
        parsed.problem = QStringLiteral("the version is not a number, so the file stays as it is");
        return parsed;
    }
    const double version = root.value(kVersion).toDouble();
    if (version > kPlaceFileVersion) {
        parsed.isUnknown = true;
        parsed.problem = QStringLiteral("version %1 is newer than %2, so the file stays as it is")
                             .arg(version)
                             .arg(kPlaceFileVersion);
        return parsed;
    }
    if (version != kPlaceFileVersion || !root.value(kMonitors).isArray() || !root.value(kPlaces).isObject()) {
        parsed.isBroken = true;
        parsed.problem = QStringLiteral("this is not a file of icon places");
        return parsed;
    }

    const QJsonArray monitors = root.value(kMonitors).toArray();
    for (const QJsonValue& value : monitors) {
        // A monitor that is not valid keeps its number. It matches no monitor.
        const QJsonObject object = value.toObject();
        parsed.book.monitors.push_back(
            {object.value(kIdentity).toString(), object.value(kName).toString(), object.value(kHadTwin).toBool()});
    }
    const QJsonObject places = root.value(kPlaces).toObject();
    parsed.book.places.reserve(places.size());
    qsizetype wrong = 0;
    for (auto it = places.constBegin(); it != places.constEnd(); ++it) {
        const QByteArray key = it.key().toUtf8();
        const QByteArray name = QByteArray::fromPercentEncoding(key);
        const std::optional<SavedPlace> place = placeFrom(it.value(), parsed.book.monitors.size());
        if (!place || !canSave(name) || name.toPercentEncoding() != key) {
            ++wrong;
            continue;
        }
        parsed.book.places.insert(name, *place);
    }
    if (wrong > 0) {
        parsed.isDamaged = true;
        parsed.problem = QStringLiteral("%1 of %2 places are not valid").arg(wrong).arg(places.size());
    }
    return parsed;
}

QByteArray placesToText(const PlaceBook& book)
{
    std::vector<std::pair<QByteArray, SavedPlace>> places;
    places.reserve(std::size_t(book.places.size()));
    for (auto place = book.places.cbegin(); place != book.places.cend(); ++place) {
        if (canSave(place.key())) {
            places.emplace_back(place.key(), *place);
        }
    }
    // Files that are there, then the ones that went away last.
    std::ranges::sort(places, [](const auto& a, const auto& b) {
        const qint64 goneA = a.second.goneNumber;
        const qint64 goneB = b.second.goneNumber;
        if (goneA != goneB) {
            return goneA == 0 || (goneB != 0 && goneA > goneB);
        }
        return a.first < b.first;
    });
    if (places.size() > std::size_t(kMaxSavedPlaces)) {
        places.resize(std::size_t(kMaxSavedPlaces));
    }

    // Only the monitors that a place names.
    std::vector<int> numbers(book.monitors.size(), -1);
    for (const auto& [name, place] : places) {
        numbers[place.monitor] = 0;
    }
    QJsonArray monitors;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (numbers[i] < 0) {
            continue;
        }
        numbers[i] = int(monitors.size());
        QJsonObject object{{kIdentity, book.monitors[i].identity}, {kName, book.monitors[i].name}};
        if (book.monitors[i].hadTwin) {
            object.insert(kHadTwin, true);
        }
        monitors.append(object);
    }
    // QJsonObject keeps its keys sorted, and a sorted insert is a fast one.
    std::ranges::sort(places, {}, [](const auto& entry) {
        return entry.first;
    });
    QJsonObject entries;
    for (const auto& [name, place] : places) {
        QJsonObject object{{kMonitor, numbers[place.monitor]}, {kColumn, place.cell.column}, {kRow, place.cell.row}};
        if (place.goneNumber != 0) {
            object.insert(kGone, place.goneNumber);
        }
        entries.insert(QString::fromLatin1(name.toPercentEncoding()), object);
    }
    const QJsonObject root{{kVersion, kPlaceFileVersion}, {kMonitors, monitors}, {kPlaces, entries}};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::expected<QByteArray, QString> readPlaceFile(const QString& path)
{
    // QFileInfo::exists() is false for a folder that cannot be read too.
    const QByteArray name = QFile::encodeName(path);
    struct stat info{};
    if (::stat(name.constData(), &info) != 0) {
        const int reason = errno;
        // A link to a file that is not there is not "no file".
        if (::lstat(name.constData(), &info) != 0 && errno == ENOENT) {
            return QByteArray();
        }
        return std::unexpected(qt_error_string(reason));
    }
    if (!S_ISREG(info.st_mode)) {
        return std::unexpected(QStringLiteral("it is not a file"));
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(file.errorString());
    }
    const QByteArray text = file.read(kMaxPlaceFileBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        return std::unexpected(file.errorString());
    }
    if (text.size() > kMaxPlaceFileBytes) {
        return std::unexpected(QStringLiteral("it is larger than %1 bytes").arg(kMaxPlaceFileBytes));
    }
    return text.isNull() ? QByteArray("") : text;
}

std::expected<void, QString> writePlaceFile(const QString& path, const QByteArray& text)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return std::unexpected(QStringLiteral("cannot make its folder"));
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(text) != text.size() || !file.commit()) {
        return std::unexpected(file.errorString());
    }
    return {};
}

namespace {

/// Keeps the text of a faulty file as `path`.broken before it is written over.
std::expected<void, QString> keepFaulty(PlaceFile& file)
{
    const std::expected<QByteArray, QString> present = readPlaceFile(file.path);
    if (!present) {
        return std::unexpected(present.error());
    }
    // Another program can have replaced the file since it was read.
    if (*present == file.text) {
        const QString kept = file.path + QStringLiteral(".broken");
        std::expected<void, QString> done;
        if (file.isDamaged) {
            done = writePlaceFile(kept, file.text);
            file.note = QStringLiteral("some places were not valid, and a copy of the file is now %1").arg(kept);
        } else {
            if (std::rename(QFile::encodeName(file.path).constData(), QFile::encodeName(kept).constData()) != 0) {
                done = std::unexpected(qt_error_string(errno));
            }
            file.note = QStringLiteral("the file was faulty, and its name is now %1").arg(kept);
        }
        if (!done) {
            file.note.clear();
            return std::unexpected(QStringLiteral("cannot keep the faulty file as %1: %2").arg(kept, done.error()));
        }
    }
    file.isBroken = false;
    file.isDamaged = false;
    return {};
}

} // namespace

std::expected<QString, QString> savePlaces(PlaceFile& file, const PlaceBook& book)
{
    const QByteArray text = placesToText(book);
    if (text == file.text) {
        return file.note;
    }
    if (file.isBroken || file.isDamaged) {
        if (const std::expected<void, QString> kept = keepFaulty(file); !kept) {
            return std::unexpected(kept.error());
        }
    }
    if (const std::expected<void, QString> written = writePlaceFile(file.path, text); !written) {
        return std::unexpected(written.error());
    }
    file.text = text;
    return file.note;
}

} // namespace PhosphorShellDesktop
