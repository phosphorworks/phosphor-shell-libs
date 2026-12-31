// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShellDesktop/DesktopPlaces.h>
#include <PhosphorShellDesktop/IconSelection.h>

#include <QMouseEvent>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <algorithm>
#include <memory>

/// A window with the view of two monitors, side by side. The second one has no
/// width at the start. The app part of the scene records what the views ask.
class IconScene
{
public:
    explicit IconScene(QAbstractItemModel* files)
    {
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors) {
                warnings.append(error.toString());
            }
        });
        QQmlComponent component(&engine);
        component.setData(kQml, QUrl(QStringLiteral("qrc:/scene.qml")));
        object.reset(component.createWithInitialProperties({{QStringLiteral("files"), QVariant::fromValue(files)}}));
        if (!object) {
            qFatal("%s", qPrintable(component.errorString()));
        }
        window = qobject_cast<QQuickWindow*>(object.get());
        first = window->findChild<QQuickItem*>(QStringLiteral("first"));
        second = window->findChild<QQuickItem*>(QStringLiteral("second"));
        other = window->findChild<QQuickItem*>(QStringLiteral("other"));
        places = window->findChild<PhosphorShellDesktop::DesktopPlaces*>();
        selection = window->findChild<PhosphorShellDesktop::IconSelection*>();
        window->show();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window)) {
            qFatal("the window is not active");
        }
        settle();
    }

    /// Lets the places, the layout and the callbacks follow.
    static void settle()
    {
        for (int i = 0; i < 4; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    }

    [[nodiscard]] static QList<QQuickItem*> icons(QQuickItem* view)
    {
        QList<QQuickItem*> found;
        collect(view, found);
        return found;
    }

    [[nodiscard]] QQuickItem* icon(const QByteArray& name) const
    {
        for (QQuickItem* const view : {first, second}) {
            for (QQuickItem* const icon : icons(view)) {
                if (nameOf(icon) == name) {
                    return icon;
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] static QQuickItem* part(QQuickItem* item, const QString& name)
    {
        if (item->objectName() == name) {
            return item;
        }
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            if (QQuickItem* const found = part(child, name)) {
                return found;
            }
        }
        return nullptr;
    }

    [[nodiscard]] static QByteArray nameOf(const QQuickItem* icon)
    {
        return icon->property("placeName").toByteArray();
    }

    [[nodiscard]] QByteArrayList selected() const
    {
        QByteArrayList names = selection->names();
        std::ranges::sort(names);
        return names;
    }

    [[nodiscard]] static QPoint centerOf(const QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->implicitHeight() / 2)).toPoint();
    }

    /// The value of an expression in the scene.
    [[nodiscard]] QVariant value(const QString& expression) const
    {
        QQmlExpression code(QQmlEngine::contextForObject(object.get()), object.get(), expression);
        const QVariant result = code.evaluate();
        if (code.hasError()) {
            qFatal("%s", qPrintable(code.error().toString()));
        }
        return result;
    }

    void press(QPoint at, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = {}) const
    {
        // With no delay of its own, the release moves the time stamp on. So two
        // presses in one place are not a double click.
        QTest::mousePress(window, button, modifiers, at);
        QTest::mouseRelease(window, button, modifiers, at);
        settle();
    }

    void press(const QByteArray& name, Qt::MouseButton button = Qt::LeftButton,
               Qt::KeyboardModifiers modifiers = {}) const
    {
        press(centerOf(icon(name)), button, modifiers);
    }

    /// One finger, for a short time.
    void tap(QPoint at) const
    {
        QTest::touchEvent(window, finger.get()).press(0, at, window);
        QCoreApplication::processEvents();
        QTest::touchEvent(window, finger.get()).release(0, at, window);
        settle();
    }

    void drag(QPoint from, QPoint to) const
    {
        QTest::mousePress(window, Qt::LeftButton, {}, from);
        for (int step = 1; step <= 8; ++step) {
            QTest::mouseMove(window, from + (to - from) * step / 8);
        }
        QCoreApplication::processEvents();
    }

    /// The pointer moves with the button down, and nothing else happens.
    void moveOnly(QPoint to) const
    {
        QMouseEvent event(QEvent::MouseMove, QPointF(to), QPointF(window->mapToGlobal(to)), Qt::NoButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &event);
    }

    void release(QPoint at) const
    {
        QTest::mouseRelease(window, Qt::LeftButton, {}, at);
        settle();
    }

    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) const
    {
        QTest::keyClick(window, key, modifiers);
        settle();
    }

    /// Holds a key: one press and two repeats.
    void hold(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) const
    {
        QTest::keyPress(window, key, modifiers);
        for (int i = 0; i < 2; ++i) {
            QKeyEvent repeat(QEvent::KeyPress, key, modifiers, {}, true);
            QCoreApplication::sendEvent(window, &repeat);
        }
        QTest::keyRelease(window, key, modifiers);
        settle();
    }

    void type(const QString& text) const
    {
        for (const QChar character : text) {
            QTest::keyClick(window, character.toLatin1());
        }
        settle();
    }

    [[nodiscard]] bool hasRing(const QByteArray& name) const
    {
        const QQuickItem* const item = icon(name);
        return item && item->property("current").toBool();
    }

    [[nodiscard]] int ringCount() const
    {
        int count = 0;
        for (QQuickItem* const view : {first, second}) {
            for (const QQuickItem* const icon : icons(view)) {
                count += icon->property("current").toBool() ? 1 : 0;
            }
        }
        return count;
    }

    [[nodiscard]] QQuickItem* field() const
    {
        QQuickItem* const inFirst = part(first, QStringLiteral("renameField"));
        return inFirst ? inFirst : part(second, QStringLiteral("renameField"));
    }

    std::unique_ptr<QPointingDevice> finger{QTest::createTouchDevice()};
    QQmlEngine engine;
    std::unique_ptr<QObject> object;
    QStringList warnings;
    QQuickWindow* window = nullptr;
    QQuickItem* first = nullptr;
    QQuickItem* second = nullptr;
    QQuickItem* other = nullptr;
    PhosphorShellDesktop::DesktopPlaces* places = nullptr;
    PhosphorShellDesktop::IconSelection* selection = nullptr;

private:
    static void collect(QQuickItem* item, QList<QQuickItem*>& found)
    {
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            if (child->property("placeName").isValid()) {
                found.append(child);
            } else {
                collect(child, found);
            }
        }
    }

    static constexpr auto kQml = R"(
        import QtQuick
        import Phosphor.Desktop

        Window {
            id: root

            required property var files
            property real firstWidth: 500
            property real secondWidth: 0
            property int size: DesktopIcon.Medium
            property bool shown: true
            property int problem: DesktopIcons.NoProblem
            property bool previews: true
            // What the views asked.
            property list<var> opened: []
            property int openCount: 0
            property var renameFrom
            property string renameTo
            property int renameCount: 0
            // The keys and the shortcut that came to the app.
            property var appKeys: []
            property int shortcutCount: 0
            property list<var> allNames: []
            property list<string> allIds: []
            property string allTo
            property int allCount: 0
            property int menuCount: 0
            property bool menuOnIcons: false
            property point menuAt
            property int folderCount: 0
            // Each cut, copy and paste, with its names and its ids.
            property var clips: []
            property list<var> cutNames: []
            property list<string> cutIds: []
            property bool acceptsFiles: false
            property list<var> sameDisk: []
            // The list for other programs, and the names of each call for it.
            property bool givesLists: false
            property QtObject fileShare: null
            // What the app does wrong: "undefined", "throws", "text" or "other bytes".
            property string listFault
            property var list
            property var listed: []
            function listOf(names) {
                listed = listed.concat([names]);
                if (listFault === "throws")
                    throw new Error("no list");
                return listFault === "text" ? "file:///d/a" : listFault === "other bytes" ? new Uint8Array(3) : list;
            }
            // The lists of other programs, each with its number.
            property var lists: []
            // The app answers at once with these paths. Each character is one byte.
            property list<string> answerAtOnce: []
            property list<string> refusedAtOnce: []
            function bytesOf(text) {
                return Uint8Array.from(text, character => character.charCodeAt(0)).buffer;
            }
            // Each action of a drop, with what the app gets.
            property var drops: []
            function record(...what) {
                drops = drops.concat([what]);
            }

            function monitorOf(view, primary) {
                return { identity: "", name: view.monitor, columns: view.columns, rows: view.rows, primary: primary };
            }

            // The app refuses the rename at once.
            function refuse() {
                first.finishRename(renameFrom, renameTo, "no");
            }

            width: 1000
            height: 500

            DesktopPlaces {
                id: desk
                source: root.files
                monitors: [root.monitorOf(first, true), root.monitorOf(second, false)].filter(monitor => monitor.columns > 0)
            }

            IconSelection {
                id: chosen
                places: desk
            }

            Shortcut {
                sequence: "Ctrl+D"
                onActivated: ++root.shortcutCount
            }

            Item {
                objectName: "other"
                activeFocusOnTab: true
            }

            component View: DesktopIcons {
                places: desk
                selection: chosen
                height: root.height
                inset: 16
                iconSize: root.size
                iconsShown: root.shown
                problem: root.problem
                previews: root.previews
                cutNames: root.cutNames
                cutIds: root.cutIds
                onCutRequested: (names, fileIds) => root.clips = root.clips.concat([["cut", names, fileIds]])
                onCopyRequested: names => root.clips = root.clips.concat([["copy", names]])
                onPasteRequested: root.clips = root.clips.concat([["paste"]])
                acceptsFiles: root.acceptsFiles
                fileListOf: !root.givesLists ? null : root.listFault === "undefined" ? undefined : root.listOf
                fileShare: root.fileShare
                sameDiskFolders: root.sameDisk
                onDragListRead: (id, list) => {
                    root.lists = root.lists.concat([[id, list]]);
                    if (root.answerAtOnce.length > 0)
                        setDragList(id, root.answerAtOnce.map(path => root.bytesOf(path)), "a", root.refusedAtOnce.map(name => root.bytesOf(name)));
                }
                onFilesDropped: (paths, isMove, column, row) => root.record("files", paths, isMove, column, row)
                onFilesDroppedInto: (paths, isMove, folder, folderId) => root.record("filesInto", paths, isMove, folder, folderId)
                onCopyHereRequested: (names, column, row) => root.record("copyHere", names, column, row)
                onCopyIntoRequested: (names, folder, folderId) => root.record("copyInto", names, folder, folderId)
                onMoveIntoRequested: (names, fileIds, folder, folderId) => root.record("moveInto", names, fileIds, folder, folderId)
                onTrashRequested: (names, fileIds) => root.record("trash", names, fileIds)
                onRemoveRequested: (names, fileIds) => root.record("remove", names, fileIds)
                onOpenRequested: names => {
                    root.opened = names;
                    ++root.openCount;
                }
                onRenameRequested: (name, newName) => {
                    root.renameFrom = name;
                    root.renameTo = newName;
                    ++root.renameCount;
                }
                onRenameAllRequested: (names, fileIds, newName) => {
                    root.allNames = names;
                    root.allIds = fileIds;
                    root.allTo = newName;
                    ++root.allCount;
                }
                Keys.onPressed: event => root.appKeys = root.appKeys.concat([event.key])
                onMenuRequested: (position, onIcons) => {
                    root.menuAt = position;
                    root.menuOnIcons = onIcons;
                    ++root.menuCount;
                }
                onFolderRequested: ++root.folderCount
            }

            View {
                id: first
                objectName: "first"
                monitor: "DP-1"
                width: root.firstWidth
            }

            View {
                id: second
                objectName: "second"
                monitor: "DP-2"
                x: root.firstWidth
                width: root.secondWidth
            }
        }
    )";
};
