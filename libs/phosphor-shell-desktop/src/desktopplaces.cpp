// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellDesktop/DesktopPlaces.h>

#include "icontable.h"
#include "placefile.h"
#include "placewriter.h"
#include "shownicons.h"

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

Q_LOGGING_CATEGORY(lcDesktopPlaces, "phosphor.shell.desktop.places")

namespace PhosphorShellDesktop {

namespace {

constexpr std::chrono::milliseconds kSaveDelay{500};

} // namespace

struct DesktopPlaces::State
{
    // What the caller gives.
    QPointer<QAbstractItemModel> source;
    QList<DesktopMonitor> givenMonitors;
    QString stateFile;
    bool entriesComplete = true;
    bool arrange = false;
    bool align = true;
    bool locked = false;

    IconTable table;

    // What the views get.
    QHash<QString, MonitorIconsModel*> models;
    QHash<int, QByteArray> sourceRoles;
    int nameRole = -1;
    QByteArrayList rest;
    /// Each entry of the last picture, also one with no icon. Each new file
    /// that has no entry yet, and each new name that a rename waits for.
    QSet<QByteArray> files;
    struct Rename
    {
        QByteArray from;
        QByteArray to;
        bool isSure = true;
        QByteArray fileId;
    };
    /// What rename() told since the last picture.
    QList<Rename> renames;
    /// The models have these. The signal comes next.
    QList<Rename> toTell;
    bool isTelling = false;
    bool rolesChanged = false;
    bool isShowing = false;
    bool showAgain = false;

    // The file.
    QString problem;
    std::shared_ptr<PlaceFile> file;
    bool mayWrite = false;
    PlaceWriter writer;

    QTimer updateTimer;
    QTimer patienceTimer;
    QTimer saveTimer;

    void load();
    void takeRoles();
    [[nodiscard]] std::vector<SourceRow> rows() const;
    [[nodiscard]] bool isComplete() const
    {
        return entriesComplete && source && nameRole >= 0;
    }
};

void DesktopPlaces::State::load()
{
    table = IconTable({}, table.patience);
    file = std::make_shared<PlaceFile>();
    file->path = stateFile;
    problem.clear();
    mayWrite = !stateFile.isEmpty();
    if (stateFile.isEmpty()) {
        return;
    }
    std::expected<QByteArray, QString> text = readPlaceFile(stateFile);
    if (!text) {
        // What is in the file is not known, so it stays as it is.
        problem = text.error();
        mayWrite = false;
        return;
    }
    if (text->isNull()) {
        return;
    }
    ParsedPlaces parsed = parsePlaces(*text);
    table = IconTable(std::move(parsed.book), table.patience);
    problem = parsed.problem;
    mayWrite = !parsed.isUnknown;
    file->isBroken = parsed.isBroken;
    file->isDamaged = parsed.isDamaged;
    file->text = std::move(*text);
}

void DesktopPlaces::State::takeRoles()
{
    const QHash<int, QByteArray> roles = source ? source->roleNames() : QHash<int, QByteArray>();
    if (roles == sourceRoles || !source) {
        return;
    }
    sourceRoles = roles;
    rolesChanged = true;
    nameRole = roles.key("fileName", roles.key("name", -1));
    if (nameRole < 0) {
        qCWarning(lcDesktopPlaces, "the source model has no role fileName or name");
    }
}

std::vector<SourceRow> DesktopPlaces::State::rows() const
{
    std::vector<SourceRow> rows;
    if (!source || nameRole < 0) {
        return rows;
    }
    const int count = source->rowCount();
    rows.reserve(std::size_t(count));
    for (int row = 0; row < count; ++row) {
        const QModelIndex index = source->index(row, 0);
        QByteArray name = nameFrom(index.data(nameRole));
        if (!name.isEmpty()) {
            rows.emplace_back(std::move(name), index);
        }
    }
    return rows;
}

DesktopPlaces::DesktopPlaces(QObject* parent)
    : QObject(parent)
    , m_state(std::make_unique<State>())
{
    m_state->updateTimer.setSingleShot(true);
    m_state->updateTimer.setInterval(0);
    connect(&m_state->updateTimer, &QTimer::timeout, this, &DesktopPlaces::update);
    m_state->patienceTimer.setSingleShot(true);
    connect(&m_state->patienceTimer, &QTimer::timeout, this, &DesktopPlaces::update);
    m_state->saveTimer.setSingleShot(true);
    m_state->saveTimer.setInterval(kSaveDelay);
    connect(&m_state->saveTimer, &QTimer::timeout, this, &DesktopPlaces::save);
    connect(&m_state->writer, &PlaceWriter::ended, this, &DesktopPlaces::takeResults);
    if (QCoreApplication* const app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, [this] {
            updateNow();
            save();
            waitForSaved(PlaceWriter::patience);
        });
    }
}

DesktopPlaces::~DesktopPlaces()
{
    save();
    waitForSaved(PlaceWriter::patience);
}

QAbstractItemModel* DesktopPlaces::source() const
{
    return m_state->source;
}

void DesktopPlaces::setSource(QAbstractItemModel* source)
{
    if (m_state->source == source) {
        return;
    }
    if (m_state->source) {
        m_state->source->disconnect(this);
    }
    m_state->source = source;
    if (source) {
        connect(source, &QAbstractItemModel::rowsInserted, this, &DesktopPlaces::updateLater);
        connect(source, &QAbstractItemModel::rowsRemoved, this, &DesktopPlaces::updateLater);
        connect(source, &QAbstractItemModel::rowsMoved, this, &DesktopPlaces::updateLater);
        connect(source, &QAbstractItemModel::layoutChanged, this, &DesktopPlaces::updateLater);
        connect(source, &QAbstractItemModel::modelReset, this, &DesktopPlaces::updateLater);
        connect(source, &QObject::destroyed, this, [this] {
            updateLater();
            Q_EMIT sourceChanged();
        });
        connect(source, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex& first, const QModelIndex& last, const QList<int>& roles) {
                    if (first.parent().isValid()) {
                        return;
                    }
                    if (roles.isEmpty() || roles.contains(m_state->nameRole)) {
                        updateLater();
                    }
                    const auto models = m_state->models;
                    for (MonitorIconsModel* const model : models) {
                        model->sourceChanged(first.row(), last.row(), roles);
                    }
                });
    }
    updateLater();
    Q_EMIT sourceChanged();
}

bool DesktopPlaces::entriesComplete() const
{
    return m_state->entriesComplete;
}

void DesktopPlaces::setEntriesComplete(bool complete)
{
    if (std::exchange(m_state->entriesComplete, complete) != complete) {
        updateLater();
        Q_EMIT entriesCompleteChanged();
    }
}

QList<DesktopMonitor> DesktopPlaces::monitors() const
{
    return m_state->givenMonitors;
}

void DesktopPlaces::setMonitors(const QList<DesktopMonitor>& monitors)
{
    if (m_state->givenMonitors != monitors) {
        m_state->givenMonitors = monitors;
        updateLater();
        Q_EMIT monitorsChanged();
    }
}

QString DesktopPlaces::stateFile() const
{
    return m_state->stateFile;
}

void DesktopPlaces::setStateFile(const QString& path)
{
    if (m_state->stateFile == path) {
        return;
    }
    // The new path can be one that is written just now.
    save();
    waitForSaved(PlaceWriter::patience);
    const QString before = m_state->problem;
    m_state->stateFile = path;
    m_state->saveTimer.stop();
    m_state->load();
    setProblem(std::exchange(m_state->problem, before));
    updateLater();
    Q_EMIT stateFileChanged();
}

QString DesktopPlaces::problem() const
{
    return m_state->problem;
}

void DesktopPlaces::setProblem(const QString& problem)
{
    if (m_state->problem == problem) {
        return;
    }
    m_state->problem = problem;
    if (!problem.isEmpty()) {
        qCWarning(lcDesktopPlaces, "%s: %s", qUtf8Printable(m_state->stateFile), qUtf8Printable(problem));
    }
    Q_EMIT problemChanged();
}

bool DesktopPlaces::arrangeAutomatically() const
{
    return m_state->arrange;
}

void DesktopPlaces::setArrangeAutomatically(bool arrange)
{
    if (std::exchange(m_state->arrange, arrange) != arrange) {
        updateLater();
        Q_EMIT arrangeAutomaticallyChanged();
    }
}

bool DesktopPlaces::alignToGrid() const
{
    return m_state->align;
}

void DesktopPlaces::setAlignToGrid(bool align)
{
    if (std::exchange(m_state->align, align) != align) {
        updateLater();
        Q_EMIT alignToGridChanged();
    }
}

bool DesktopPlaces::isLocked() const
{
    return m_state->locked;
}

void DesktopPlaces::setLocked(bool locked)
{
    if (std::exchange(m_state->locked, locked) != locked) {
        Q_EMIT lockedChanged();
    }
}

int DesktopPlaces::restCount() const
{
    return int(m_state->rest.size());
}

QByteArrayList DesktopPlaces::rest() const
{
    return m_state->rest;
}

QStringList DesktopPlaces::restAsText() const
{
    QStringList names;
    names.reserve(m_state->rest.size());
    for (const QByteArray& name : std::as_const(m_state->rest)) {
        names.append(QString::fromUtf8(name));
    }
    return names;
}

MonitorIconsModel* DesktopPlaces::iconsOn(const QString& monitor)
{
    MonitorIconsModel*& model = m_state->models[monitor];
    if (!model) {
        model = new MonitorIconsModel(monitor, m_state->sourceRoles, this);
        MonitorIconsModel* const made = model;
        show();
        return made;
    }
    return model;
}

bool DesktopPlaces::move(const QVariantList& names, const QString& monitor, double column, double row)
{
    if (m_state->locked) {
        return false;
    }
    updateNow();
    QByteArrayList group;
    for (const QVariant& name : names) {
        group.append(nameFrom(name));
    }
    const Placement target{m_state->table.monitorNamed(monitor), {column, row}};
    if (!m_state->table.move(group, target, m_state->arrange, m_state->isComplete())) {
        return false;
    }
    save();
    show();
    return true;
}

bool DesktopPlaces::sortOnce()
{
    if (m_state->locked || m_state->arrange) {
        return false;
    }
    updateNow();
    m_state->table.sortOnce();
    save();
    show();
    return true;
}

bool DesktopPlaces::isSorted()
{
    updateNow();
    return m_state->arrange || m_state->table.isSorted();
}

bool DesktopPlaces::cleanUp()
{
    if (m_state->locked || m_state->arrange) {
        return false;
    }
    updateNow();
    m_state->table.cleanUp();
    save();
    show();
    return true;
}

void DesktopPlaces::rename(const QVariant& from, const QVariant& to, const QVariant& fileId)
{
    const QByteArray oldName = nameFrom(from);
    const QByteArray newName = nameFrom(to);
    if (!oldName.isEmpty() && !newName.isEmpty() && oldName != newName) {
        dropLostNames(); // the table can forget an open rename now
        m_state->renames.append({oldName, newName, m_state->table.rename(oldName, newName), nameFrom(fileId)});
        updateLater();
    }
}

void DesktopPlaces::expect(const QVariant& name, const QString& monitor, double column, double row)
{
    const QByteArray key = nameFrom(name);
    if (!key.isEmpty() && std::isfinite(column) && std::isfinite(row)) {
        m_state->table.expect(key, monitor, {column, row});
        updateLater();
    }
}

bool DesktopPlaces::hasIcon(const QByteArray& name) const
{
    return std::ranges::any_of(std::as_const(m_state->models), [&name](const MonitorIconsModel* model) {
        return model->rowOf(name) >= 0;
    });
}

bool DesktopPlaces::hasFile(const QByteArray& name) const
{
    return m_state->files.contains(name);
}

QVariantList DesktopPlaces::inDesktopOrder(const QVariantList& names, const QString& first) const
{
    struct Spot
    {
        // The number of the monitor, the column, and the exact place in it.
        std::tuple<int, double, double, double> place;
        QByteArray name;
    };
    std::vector<Spot> spots;
    for (const MonitorIconsModel* const model : std::as_const(m_state->models)) {
        const int monitor = model->monitor() == first ? -1 : m_state->table.monitorNamed(model->monitor());
        for (const QVariant& name : names) {
            const QModelIndex icon = model->index(model->rowOf(name));
            if (icon.isValid()) {
                const double column = icon.data(MonitorIconsModel::ColumnRole).toDouble();
                const double row = icon.data(MonitorIconsModel::RowRole).toDouble();
                spots.push_back({{monitor, std::round(column), row, column}, nameFrom(name)});
            }
        }
    }
    std::ranges::sort(spots, {}, &Spot::place);
    QVariantList ordered;
    ordered.reserve(qsizetype(spots.size()));
    for (const Spot& spot : spots) {
        ordered.append(spot.name);
    }
    return ordered;
}

QByteArrayList DesktopPlaces::iconNames() const
{
    QByteArrayList names;
    for (const MonitorIconsModel* const model : std::as_const(m_state->models)) {
        for (int row = 0; row < model->rowCount(); ++row) {
            names.append(model->nameAt(row).toByteArray());
        }
    }
    return names;
}

QVariant DesktopPlaces::iconData(const QByteArray& name, const QByteArray& role) const
{
    for (const MonitorIconsModel* const model : std::as_const(m_state->models)) {
        if (const int row = model->rowOf(name); row >= 0) {
            return model->index(row).data(model->roleNames().key(role, -1));
        }
    }
    return {};
}

void DesktopPlaces::setPatience(std::chrono::milliseconds patience)
{
    m_state->table.patience = patience;
}

std::chrono::milliseconds DesktopPlaces::patience() const
{
    return m_state->table.patience;
}

void DesktopPlaces::updateLater()
{
    if (!m_state->updateTimer.isActive()) {
        m_state->updateTimer.start();
    }
}

void DesktopPlaces::updateNow()
{
    if (m_state->updateTimer.isActive()) {
        update();
    }
}

void DesktopPlaces::dropLostNames()
{
    const QByteArrayList lost = m_state->table.lostNames();
    for (const QByteArray& name : lost) {
        m_state->files.remove(name);
    }
    if (!lost.isEmpty()) {
        Q_EMIT iconsChanged();
    }
}

void DesktopPlaces::update()
{
    m_state->updateTimer.stop();
    m_state->takeRoles();
    dropLostNames();
    IconTable& table = m_state->table;
    table.dropExpired();
    const bool gridsChanged = table.takeGrids(m_state->givenMonitors, m_state->align);
    table.takeRows(m_state->rows(), m_state->isComplete());
    table.placeAll(gridsChanged);
    if (const qint64 wait = table.nextUpdate(); wait >= 0) {
        m_state->patienceTimer.start(int(wait) + 1);
    }
    saveLater();
    show();
}

void DesktopPlaces::show()
{
    // A slot can call a function during a signal of a model. The models take
    // the new picture after the present one.
    m_state->showAgain = true;
    if (m_state->isShowing) {
        return;
    }
    m_state->isShowing = true;
    while (std::exchange(m_state->showAgain, false)) {
        ShownIcons shown;
        QByteArrayList rest;
        std::vector<Placement> places;
        std::vector<const IconTable::Entry*> entries;
        // The names of this picture. A slot can rename another file later.
        m_state->toTell += std::exchange(m_state->renames, {});
        const NameChanges nameChanges = std::exchange(m_state->table.nameChanges, {});
        const QByteArrayList others = m_state->table.awaitedNames() + m_state->table.waitingNames;
        m_state->files = QSet<QByteArray>(others.cbegin(), others.cend());
        for (const IconTable::Entry& entry : m_state->table.entries) {
            m_state->files.insert(entry.name);
            if (entry.source.isValid()) {
                entries.push_back(&entry);
                places.push_back(entry.place);
            }
        }
        if (m_state->arrange) {
            places = inOrder(m_state->table.monitors, places);
        }
        shown.icons.reserve(entries.size());
        shown.indexOf.reserve(qsizetype(entries.size()));
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (places[i].isSet()) {
                shown.indexOf.insert(entries[i]->name, int(shown.icons.size()));
                shown.icons.push_back({entries[i]->name, places[i], entries[i]->source});
            } else {
                rest.append(entries[i]->name);
            }
        }

        std::vector<std::pair<MonitorIconsModel*, int>> models;
        for (MonitorIconsModel* const model : std::as_const(m_state->models)) {
            models.emplace_back(model, m_state->table.monitorNamed(model->monitor()));
        }
        if (std::exchange(m_state->rolesChanged, false)) {
            for (const auto& [model, monitor] : models) {
                model->reset(m_state->sourceRoles);
            }
        }
        for (const auto& [model, monitor] : models) {
            model->rename(nameChanges);
        }
        // First out, then in, so that no icon is on two monitors.
        for (const auto& [model, monitor] : models) {
            model->removeOthers(shown, monitor);
        }
        for (const auto& [model, monitor] : models) {
            model->take(shown, monitor);
        }
        if (m_state->rest != rest) {
            m_state->rest = rest;
            Q_EMIT restChanged();
        }
    }
    m_state->isShowing = false;
    if (m_state->isTelling) {
        return; // a slot of `renamed` came here, and the loop below goes on
    }
    m_state->isTelling = true;
    while (!m_state->toTell.isEmpty()) {
        const State::Rename rename = m_state->toTell.takeFirst();
        Q_EMIT renamed(rename.from, rename.to, rename.isSure, rename.fileId);
    }
    m_state->isTelling = false;
    Q_EMIT iconsChanged();
}

void DesktopPlaces::saveLater()
{
    if (m_state->table.bookChanged && m_state->mayWrite && !m_state->saveTimer.isActive()) {
        m_state->saveTimer.start();
    }
}

void DesktopPlaces::save()
{
    m_state->saveTimer.stop();
    if (!m_state->table.bookChanged || !m_state->mayWrite) {
        return;
    }
    m_state->writer.write(m_state->file, m_state->table.book);
    m_state->table.bookChanged = false;
}

bool DesktopPlaces::waitForSaved(std::chrono::milliseconds time)
{
    const bool isOver = m_state->writer.wait(time);
    takeResults();
    return isOver && !m_state->table.bookChanged;
}

void DesktopPlaces::takeResults()
{
    const std::vector<PlaceWriter::Result> results = m_state->writer.takeResults();
    for (const PlaceWriter::Result& result : results) {
        if (result.file != m_state->file) {
            if (!result.outcome) {
                qCWarning(lcDesktopPlaces, "%s: %s", qUtf8Printable(result.file->path),
                          qUtf8Printable(result.outcome.error()));
            }
            continue;
        }
        if (!result.outcome) {
            // The next change writes again.
            m_state->table.bookChanged = true;
        }
        setProblem(result.outcome ? *result.outcome : result.outcome.error());
    }
}

} // namespace PhosphorShellDesktop
