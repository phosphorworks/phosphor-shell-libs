// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/DesktopMonitor.h>
#include <PhosphorShellDesktop/MonitorIconsModel.h>

#include <QAbstractItemModel>
#include <QByteArrayList>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

#include <chrono>
#include <memory>

namespace PhosphorShellDesktop {

/// Decides on which monitor and in which cell each desktop icon stands, and
/// saves the places.
///
/// The rows of `source` are the entries, in their sort order. The role
/// `fileName` (bytes or text) names an entry, or else the role `name`. Only
/// `fileName` with bytes tells two names apart that are not valid UTF-8.
///
/// Changes of the source and of the properties are joined. The models follow
/// in the next pass of the event loop.
///
/// A name in a function is bytes (`placeName` of a row) or text.
class DesktopPlaces : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DesktopPlaces)
    QML_ELEMENT
    Q_PROPERTY(QAbstractItemModel* source READ source WRITE setSource NOTIFY sourceChanged)
    /// False while the source loads, or while the folder cannot be read. An
    /// entry that is not in the source then keeps its place and its cell, and
    /// a new entry waits. True by default.
    Q_PROPERTY(bool entriesComplete READ entriesComplete WRITE setEntriesComplete NOTIFY entriesCompleteChanged)
    /// The monitors that are there. Add a monitor when its grid is known: one
    /// with no cells gives its icons to the others. Mark the primary one: until
    /// it is there with its cells, a new entry gets a cell that is not saved.
    /// With the primary monitor, it goes to the first free cell there.
    Q_PROPERTY(
        QList<PhosphorShellDesktop::DesktopMonitor> monitors READ monitors WRITE setMonitors NOTIFY monitorsChanged)
    /// The path of the file for the places. With no path, nothing is saved.
    /// Set it once, and use a file for one object only. A path that comes back
    /// while a slow disk still writes to it can lose the newest places.
    Q_PROPERTY(QString stateFile READ stateFile WRITE setStateFile NOTIFY stateFileChanged)
    /// Why the file was not read or written, or that a faulty one has a new
    /// name, in English, for a log. It is not a text for the user.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    /// The icons fill the columns in their sort order. The saved places stay,
    /// and come back when it is off.
    Q_PROPERTY(bool arrangeAutomatically READ arrangeAutomatically WRITE setArrangeAutomatically NOTIFY
                   arrangeAutomaticallyChanged)
    /// Each icon stands in a whole cell. True by default. When it is off, a
    /// move can end between cells.
    Q_PROPERTY(bool alignToGrid READ alignToGrid WRITE setAlignToGrid NOTIFY alignToGridChanged)
    /// Refuses `move()`, `sortOnce()` and `cleanUp()`. New files still get a
    /// place.
    Q_PROPERTY(bool locked READ isLocked WRITE setLocked NOTIFY lockedChanged)
    /// The entries that fit on no monitor.
    Q_PROPERTY(int restCount READ restCount NOTIFY restChanged)
    Q_PROPERTY(QStringList rest READ restAsText NOTIFY restChanged)

public:
    explicit DesktopPlaces(QObject* parent = nullptr);
    /// Saves the places, and waits up to 500 ms for the disk.
    ~DesktopPlaces() override;

    [[nodiscard]] QAbstractItemModel* source() const;
    void setSource(QAbstractItemModel* source);
    [[nodiscard]] bool entriesComplete() const;
    void setEntriesComplete(bool complete);
    [[nodiscard]] QList<DesktopMonitor> monitors() const;
    void setMonitors(const QList<DesktopMonitor>& monitors);
    [[nodiscard]] QString stateFile() const;
    void setStateFile(const QString& path);
    [[nodiscard]] QString problem() const;
    [[nodiscard]] bool arrangeAutomatically() const;
    void setArrangeAutomatically(bool arrange);
    [[nodiscard]] bool alignToGrid() const;
    void setAlignToGrid(bool align);
    [[nodiscard]] bool isLocked() const;
    void setLocked(bool locked);
    [[nodiscard]] int restCount() const;
    [[nodiscard]] QByteArrayList rest() const;
    [[nodiscard]] QStringList restAsText() const;

    /// The icons on the monitor with this connector name. The model lives as
    /// long as this object. It is empty while the monitor is not there.
    Q_INVOKABLE PhosphorShellDesktop::MonitorIconsModel* iconsOn(const QString& monitor);

    /// The user moves icons. The first one goes to the place, and the others
    /// keep their distance to it. The edges and taken cells move the whole
    /// group to the nearest free cells. Icons from another monitor than the
    /// first one follow as a group of their own, beside it. While the icons
    /// arrange automatically, only the monitor counts. A file that is gone loses
    /// its saved place when an icon goes to this cell. False when no icon moved.
    Q_INVOKABLE bool move(const QVariantList& names, const QString& monitor, double column, double row);
    /// Puts all icons into the columns of their monitor once, in the order of
    /// the source, and saves these places. False when it is not allowed.
    Q_INVOKABLE bool sortOnce();
    /// True when each icon stands where `sortOnce()` puts it, and while the icons arrange automatically. Ask when a
    /// menu opens, and not in a binding: no signal tells a change, and the call takes the changes that wait.
    Q_INVOKABLE [[nodiscard]] bool isSorted();
    /// Puts each icon that is between cells into its nearest cell. False when
    /// it is not allowed.
    Q_INVOKABLE bool cleanUp();

    /// Tells that a file has a new name. Call it after the rename succeeded,
    /// before or after the source shows it. The file keeps its place, also when
    /// it replaces another file. When the source still shows only the old name
    /// after 5 s, or both names had an icon and still have one, nothing changes.
    /// Call it soon, in the order of the renames, and before the file changes
    /// again.
    ///
    /// `fileId` is the role `fileId` that the file has under its new name, as bytes
    /// or text. With it, IconSelection selects the new name only when the source
    /// shows it with this id. Without the id, the name alone counts.
    Q_INVOKABLE void rename(const QVariant& from, const QVariant& to, const QVariant& fileId = {});
    /// Tells where a file that is about to appear goes, or one that appeared
    /// just now. The nearest free cell counts.
    Q_INVOKABLE void expect(const QVariant& name, const QString& monitor, double column, double row);
    /// Those of these names that have an icon, in the order of the desktop: the
    /// monitor `first`, then the primary one, and then the others by their name. On
    /// each monitor, by the columns from the top.
    Q_INVOKABLE [[nodiscard]] QVariantList inDesktopOrder(const QVariantList& names, const QString& first) const;
    /// True when a model of `iconsOn()` has this icon.
    [[nodiscard]] bool hasIcon(const QByteArray& name) const;
    /// True when the file is there. It has no icon while it has no cell, while
    /// no model shows its monitor, while the source is not complete, or while
    /// `rename()` waits for its new name. Follows with `iconsChanged`.
    [[nodiscard]] bool hasFile(const QByteArray& name) const;
    /// The names of the icons in all models of `iconsOn()`.
    [[nodiscard]] QByteArrayList iconNames() const;
    /// The data of an icon in a role of the source. Not valid without the icon
    /// or the role.
    [[nodiscard]] QVariant iconData(const QByteArray& name, const QByteArray& role) const;
    /// How long `rename()` and `expect()` wait for the source. 5 s by default.
    void setPatience(std::chrono::milliseconds patience);
    [[nodiscard]] std::chrono::milliseconds patience() const;

    /// Starts to write the file when a place changed. A thread does it, so
    /// `problem` follows later. The object does it itself: at once after
    /// `move()`, `sortOnce()` and `cleanUp()`, 500 ms after other changes, and
    /// when the event loop of the program ends.
    Q_INVOKABLE void save();
    /// Waits for a write that `save()` started. It starts none itself. False
    /// when it takes longer, or when a change is not written.
    bool waitForSaved(std::chrono::milliseconds time);

Q_SIGNALS:
    void sourceChanged();
    void entriesCompleteChanged();
    void monitorsChanged();
    void stateFileChanged();
    void problemChanged();
    void arrangeAutomaticallyChanged();
    void alignToGridChanged();
    void lockedChanged();
    void restChanged();
    /// The models of `iconsOn()` show a new picture, or `hasFile()` changed. An
    /// icon that went from one monitor to another is already there.
    void iconsChanged();
    /// The app told a new name with `rename()`, and the models have it now.
    /// `iconsChanged` comes next. The renames come in the order of the calls,
    /// so one can use the old name of another. `isSure` is false when nobody
    /// knows which file has the new name, for example because both names were
    /// there. `fileId` is the one that the app told, or empty.
    void renamed(const QByteArray& from, const QByteArray& to, bool isSure, const QByteArray& fileId);

private:
    struct State;

    void updateLater();
    /// Takes the changes that wait, if there are any.
    void updateNow();
    void update();
    /// Ends the renames that waited too long. A late timer must not let a new
    /// file take the name of one of them.
    void dropLostNames();
    /// Gives the places to the models.
    void show();
    void saveLater();
    void takeResults();
    void setProblem(const QString& problem);

    std::unique_ptr<State> m_state;
};

} // namespace PhosphorShellDesktop
