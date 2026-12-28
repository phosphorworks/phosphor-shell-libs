// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "iconfiles.h"
#include "testhome.h"

#include <PhosphorShell/PopupWindow.h>

#include <QAccessible>
#include <QCursor>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <memory>
#include <utility>

using namespace Qt::StringLiterals;

namespace {

constexpr auto kQml = R"(
    import QtQuick
    import Phosphor.Desktop

    Window {
        id: root

        required property var files
        // What the menu asked, for example "sortRequested 2".
        property list<string> asked: []
        property int closedCount: 0
        property int menuCount: 0

        width: 1000
        height: 700

        DesktopPlaces {
            id: places
            source: root.files
            monitors: [{ identity: "", name: "DP-1", columns: view.columns, rows: view.rows, primary: true }]
                .filter(monitor => monitor.columns > 0)
        }

        IconSelection {
            id: chosen
            places: places
        }

        DesktopIcons {
            id: view
            objectName: "view"
            anchors.fill: parent
            places: places
            selection: chosen
            monitor: "DP-1"
            focus: true
            onMenuRequested: (position, onIcons) => {
                ++root.menuCount;
                if (!onIcons)
                    menu.open(position);
            }

            DesktopMenu {
                id: menu
                objectName: "menu"
                anchors.fill: parent
                canPaste: true
                undoText: "Undo rename"
                templates: ["Letter", "Invoice"]
                hasDisplays: true
                hasAppearance: true
                onClosed: ++root.closedCount

                Component.onCompleted: {
                    for (const key in menu) {
                        if (key.endsWith("Requested"))
                            menu[key].connect(value => root.asked.push(value === undefined ? key : key + " " + value));
                    }
                }
            }
        }
    }
)";

/// Puts each popup at the side of its anchor before it shows, as the compositor does. The offscreen platform shows a
/// popup at its last place, or at the pointer, and gives it the hover there.
class PopupPlacer : public QObject
{
public:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // Qt sends this event before the platform shows the window.
        auto* const popup = event->type() == QEvent::Show ? qobject_cast<QWindow*>(watched) : nullptr;
        if (popup && popup->transientParent()) {
            const QRect anchor = popup->property("_q_waylandPopupAnchorRect").toRect();
            const auto side = Qt::Edges::fromInt(popup->property("_q_waylandPopupAnchor").toInt());
            const QPoint at(side.testFlag(Qt::RightEdge) ? anchor.x() + anchor.width() : anchor.x(),
                            side.testFlag(Qt::BottomEdge) ? anchor.y() + anchor.height() : anchor.y());
            popup->setPosition(popup->transientParent()->position() + at);
        }
        return QObject::eventFilter(watched, event);
    }
};

/// The desktop of one monitor with its menu.
class MenuScene
{
public:
    MenuScene()
        : files({{.fileName = "Notes.txt"}})
    {
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors) {
                warnings.append(error.toString());
            }
        });
        QQmlComponent component(&engine);
        component.setData(kQml, QUrl(u"qrc:/scene.qml"_s));
        object.reset(component.createWithInitialProperties(
            {{u"files"_s, QVariant::fromValue(static_cast<QAbstractItemModel*>(&files))}}));
        if (!object) {
            qFatal("%s", qPrintable(component.errorString()));
        }
        window = qobject_cast<QQuickWindow*>(object.get());
        menu = window->findChild<QQuickItem*>(u"menu"_s);
        main = window->findChild<PhosphorShell::PopupWindow*>(u"menuWindow"_s);
        sub = window->findChild<PhosphorShell::PopupWindow*>(u"submenuWindow"_s);
        window->show();
        window->requestActivate();
        if (!QTest::qWaitForWindowActive(window)) {
            qFatal("the window is not active");
        }
        // An entry under the pointer opens its submenu. No popup comes to this place.
        QCursor::setPos(window->position() - QPoint(50, 50));
        qApp->installEventFilter(&placer);
        settle();
    }

    void settle() const
    {
        for (int i = 0; i < 4; ++i) {
            QCoreApplication::processEvents();
        }
    }

    /// The window of a popup, or null while it does not show.
    static QQuickWindow* windowOf(PhosphorShell::PopupWindow* popup)
    {
        if (!popup->isPopupVisible()) {
            return nullptr;
        }
        auto* const content = popup->findChild<QQuickItem*>(u"PopupWindowContent"_s);
        return content ? content->window() : nullptr;
    }

    void open(QPointF at = {200, 100})
    {
        QMetaObject::invokeMethod(menu, "open", Q_ARG(QPointF, at));
        settle();
    }

    [[nodiscard]] bool isShown() const
    {
        return menu->property("shown").toBool();
    }

    /// No entry and no window of the menu is there.
    [[nodiscard]] bool isGone() const
    {
        return !isShown() && !main->isPopupVisible() && !sub->isPopupVisible();
    }

    /// As the compositor of the shell: the keyboard stays with the desktop, and Qt gives the keys to the menu.
    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) const
    {
        window->requestActivate();
        QCoreApplication::processEvents();
        QTest::keyClick(window, key, modifiers);
        settle();
    }

    [[nodiscard]] QStringList asked() const
    {
        return object->property("asked").toStringList();
    }

    static void collect(QQuickItem* item, const QString& name, QList<QQuickItem*>& found)
    {
        if (!item->isVisible()) {
            return;
        }
        if (item->objectName() == name) {
            found.append(item);
        }
        const QList<QQuickItem*> children = item->childItems();
        for (QQuickItem* const child : children) {
            collect(child, name, found);
        }
    }

    /// The rows of a menu as text: "-" for a line, "# " before a heading, "~" before a dim entry, "*" after a check.
    static QStringList rows(PhosphorShell::PopupWindow* popup)
    {
        QStringList texts;
        QQuickWindow* const shown = windowOf(popup);
        if (!shown) {
            return texts;
        }
        QList<std::pair<qreal, QString>> found;
        for (const QString& name : {u"menuItem"_s, u"menuSection"_s, u"menuSeparator"_s}) {
            QList<QQuickItem*> items;
            collect(shown->contentItem(), name, items);
            for (QQuickItem* const item : std::as_const(items)) {
                QString text = item->property("text").toString();
                if (name == "menuSeparator"_L1) {
                    text = u"-"_s;
                } else if (name == "menuSection"_L1) {
                    text.prepend(u"# "_s);
                } else {
                    if (!item->isEnabled()) {
                        text.prepend(u'~');
                    }
                    if (item->property("isChecked").toBool()) {
                        text.append(u'*');
                    }
                }
                found.emplaceBack(item->mapToScene({}).y(), text);
            }
        }
        std::ranges::stable_sort(found, {}, &std::pair<qreal, QString>::first);
        for (const auto& [y, text] : std::as_const(found)) {
            texts.append(text);
        }
        return texts;
    }

    static QQuickItem* row(PhosphorShell::PopupWindow* popup, const QString& text)
    {
        QList<QQuickItem*> items;
        if (QQuickWindow* const shown = windowOf(popup)) {
            collect(shown->contentItem(), u"menuItem"_s, items);
        }
        for (QQuickItem* const item : std::as_const(items)) {
            if (item->property("text").toString() == text) {
                return item;
            }
        }
        return nullptr;
    }

    /// The panel of an open menu.
    static QQuickItem* panel(PhosphorShell::PopupWindow* popup)
    {
        QList<QQuickItem*> items;
        if (QQuickWindow* const shown = windowOf(popup)) {
            collect(shown->contentItem(), u"menuPanel"_s, items);
            collect(shown->contentItem(), u"submenuPanel"_s, items);
        }
        return items.value(0);
    }

    static QPoint centerOf(const QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    }

    void click(PhosphorShell::PopupWindow* popup, const QString& text)
    {
        const QQuickItem* const item = row(popup, text);
        QVERIFY2(item, qPrintable(text));
        QTest::mouseMove(item->window(), centerOf(item) + QPoint(1, 0));
        QTest::mouseMove(item->window(), centerOf(item));
        settle();
        QTest::mouseClick(item->window(), Qt::LeftButton, {}, centerOf(item));
        settle();
    }

    PopupPlacer placer;
    IconFilesModel files;
    QQmlEngine engine;
    QStringList warnings;
    std::unique_ptr<QObject> object;
    QQuickWindow* window = nullptr;
    QQuickItem* menu = nullptr;
    PhosphorShell::PopupWindow* main = nullptr;
    PhosphorShell::PopupWindow* sub = nullptr;
};

const QStringList kView{
    u"# Icon size"_s,    u"Small"_s,       u"Medium*"_s,  u"Large"_s, u"-"_s,         u"Arrange automatically"_s,
    u"Align to grid*"_s, u"Lock places"_s, u"Clean up"_s, u"-"_s,     u"Previews*"_s, u"Trash*"_s,
    u"Desktop icons*"_s};

} // namespace

/// The menu of the empty desktop, in popup windows.
class TestDesktopMenu : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // ShellEngine registers PopupWindow, and no engine is here.
        qmlRegisterType<PhosphorShell::PopupWindow>("Phosphor.Shell", 1, 0, "PopupWindow");
    }

    /// The texts and the order of the design.
    void theEntriesOfTheDesign()
    {
        MenuScene s;
        QVERIFY(s.isGone());
        s.open();
        QCOMPARE(MenuScene::rows(s.main),
                 (QStringList{u"New"_s, u"Paste"_s, u"Undo rename"_s, u"Select all"_s, u"-"_s, u"View"_s, u"Sort by"_s,
                              u"-"_s, u"Open in Files"_s, u"Open a terminal here"_s, u"-"_s, u"Wallpaper"_s,
                              u"Displays"_s, u"Appearance"_s}));
        s.click(s.main, u"New"_s);
        QCOMPARE(MenuScene::rows(s.sub),
                 (QStringList{u"Folder"_s, u"Text file"_s, u"-"_s, u"Link to an app"_s, u"Link to a location"_s, u"-"_s,
                              u"# Templates"_s, u"Letter"_s, u"Invoice"_s}));
        s.click(s.main, u"View"_s);
        QCOMPARE(MenuScene::rows(s.sub), kView);
        s.click(s.main, u"Sort by"_s);
        QCOMPARE(MenuScene::rows(s.sub),
                 (QStringList{u"Name*"_s, u"Type"_s, u"Size"_s, u"Date changed"_s, u"-"_s, u"Reverse order"_s,
                              u"Folders first*"_s}));
        QCOMPARE(s.warnings, QStringList());
    }

    void whatIsNotPossible()
    {
        MenuScene s;
        s.menu->setProperty("canPaste", false);
        s.menu->setProperty("undoText", QString());
        s.menu->setProperty("templates", QStringList());
        s.menu->setProperty("hasDisplays", false);
        s.menu->setProperty("hasAppearance", false);
        s.menu->setProperty("arrangeAutomatically", true);
        s.open();
        const QStringList rows = MenuScene::rows(s.main);
        QCOMPARE(rows.first(4), (QStringList{u"New"_s, u"~Paste"_s, u"~Undo"_s, u"Select all"_s}));
        QCOMPARE(rows.last(2), (QStringList{u"-"_s, u"Wallpaper"_s}));
        s.click(s.main, u"New"_s);
        QCOMPARE(MenuScene::rows(s.sub).size(), 5);
        s.click(s.main, u"View"_s);
        QCOMPARE(MenuScene::rows(s.sub).mid(5, 4),
                 (QStringList{u"Arrange automatically*"_s, u"~Align to grid*"_s, u"~Lock places"_s, u"~Clean up"_s}));
        // A dim entry does nothing.
        s.click(s.main, u"Paste"_s);
        QVERIFY(s.isShown());
        QCOMPARE(s.asked(), QStringList());
    }

    /// The desktop shows no icons, so only their entries are dim.
    void theHomeFolderIsTheDesktopFolder()
    {
        MenuScene s;
        s.menu->setProperty("isHomeFolder", true);
        s.open();
        QCOMPARE(MenuScene::rows(s.main).first(7),
                 (QStringList{u"~New"_s, u"~Paste"_s, u"~Undo rename"_s, u"~Select all"_s, u"-"_s, u"View"_s,
                              u"Sort by"_s}));
        s.click(s.main, u"View"_s);
        QStringList view = kView;
        view.last() = u"~Desktop icons"_s;
        QCOMPARE(MenuScene::rows(s.sub), view);
    }

    void eachEntryAsksTheApp_data()
    {
        QTest::addColumn<QString>("opener");
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("asked");
        const auto row = [](const char* opener, const char* entry, const char* asked) {
            QTest::addRow("%s", asked) << QString::fromLatin1(opener) << QString::fromLatin1(entry)
                                       << QString::fromLatin1(asked);
        };
        row("", "Paste", "pasteRequested");
        row("", "Undo rename", "undoRequested");
        row("", "Select all", "selectAllRequested");
        row("", "Open in Files", "filesRequested");
        row("", "Open a terminal here", "terminalRequested");
        row("", "Wallpaper", "wallpaperRequested");
        row("", "Displays", "displaysRequested");
        row("", "Appearance", "appearanceRequested");
        row("New", "Folder", "newFolderRequested");
        row("New", "Text file", "newTextFileRequested");
        row("New", "Link to an app", "newAppLinkRequested");
        row("New", "Link to a location", "newLocationLinkRequested");
        row("New", "Letter", "templateRequested 0");
        row("New", "Invoice", "templateRequested 1");
        row("View", "Small", "iconSizeRequested 0");
        row("View", "Large", "iconSizeRequested 2");
        row("View", "Arrange automatically", "arrangeAutomaticallyRequested true");
        row("View", "Align to grid", "alignToGridRequested false");
        row("View", "Lock places", "lockPlacesRequested true");
        row("View", "Clean up", "cleanUpRequested");
        row("View", "Previews", "previewsRequested false");
        row("View", "Trash", "trashShownRequested false");
        row("View", "Desktop icons", "iconsShownRequested false");
        row("Sort by", "Type", "sortRequested 2");
        row("Sort by", "Size", "sortRequested 3");
        row("Sort by", "Date changed", "sortRequested 4");
        row("Sort by", "Reverse order", "reverseOrderRequested true");
        row("Sort by", "Folders first", "foldersFirstRequested false");
    }

    void eachEntryAsksTheApp()
    {
        QFETCH(QString, opener);
        QFETCH(QString, entry);
        QFETCH(QString, asked);
        MenuScene s;
        s.open();
        if (!opener.isEmpty()) {
            s.click(s.main, opener);
            QVERIFY(s.isShown());
        }
        s.click(opener.isEmpty() ? s.main : s.sub, entry);
        QCOMPARE(s.asked(), QStringList{asked});
        QVERIFY(!s.isShown());
        QCOMPARE(s.object->property("closedCount").toInt(), 1);
        QTRY_VERIFY(s.isGone());
        // The menu changes no setting itself.
        s.open();
        if (opener == "View"_L1) {
            s.click(s.main, opener);
            QCOMPARE(MenuScene::rows(s.sub), kView);
        }
    }

    /// A menu at a point, and a submenu beside its entry, each in a window of its own.
    void theWindowsAreAtTheirPlaces()
    {
        MenuScene s;
        s.open({200, 100});
        QQuickWindow* const main = MenuScene::windowOf(s.main);
        QVERIFY(main);
        QCOMPARE(main->transientParent(), s.window);
        QCOMPARE(main->flags() & Qt::WindowType_Mask, Qt::Popup);
        // The popup goes from the bottom left corner of the anchor to the bottom right.
        const QRect spot = main->property("_q_waylandPopupAnchorRect").toRect();
        QCOMPARE(QPoint(spot.left(), spot.top() + spot.height()), QPoint(200, 100));
        QVERIFY(!MenuScene::windowOf(s.sub));

        s.click(s.main, u"View"_s);
        QQuickWindow* const sub = MenuScene::windowOf(s.sub);
        QVERIFY(sub);
        QCOMPARE(sub->transientParent(), main);
        const QRect opener = sub->property("_q_waylandPopupAnchorRect").toRect();
        const QQuickItem* const entry = MenuScene::row(s.main, u"View"_s);
        // The menu grows while it opens.
        QTRY_COMPARE(opener.top() + 6, qRound(entry->mapToScene({}).y()));
        QCOMPARE(opener.left() + opener.width(), main->width() - 4);
        const int viewHeight = sub->height();

        // Another submenu moves the same window.
        s.click(s.main, u"Sort by"_s);
        QCOMPARE(MenuScene::windowOf(s.sub), sub);
        QVERIFY(sub->height() < viewHeight);
        QTRY_COMPARE(sub->property("_q_waylandPopupAnchorRect").toRect().top() + 6,
                     qRound(MenuScene::row(s.main, u"Sort by"_s)->mapToScene({}).y()));
    }

    /// The anchor is inside the window at each edge. The compositor ends the program for one that is not.
    void theAnchorIsInsideTheWindow()
    {
        MenuScene s;
        for (const QPointF at : {QPointF(0, 0), QPointF(1000, 700), QPointF(-5, 900), QPointF(999.6, 0.4)}) {
            s.open(at);
            QVERIFY(s.main->isPopupVisible());
            const QRect spot = MenuScene::windowOf(s.main)->property("_q_waylandPopupAnchorRect").toRect();
            QVERIFY(QRect(0, 0, 1000, 700).contains(spot));
            QCOMPARE(spot.size(), QSize(1, 1));
        }
    }

    void theKeysWork()
    {
        MenuScene s;
        s.key(Qt::Key_Menu);
        QVERIFY(s.isShown());
        // To "View", into the submenu, to "Large".
        for (int i = 0; i < 5; ++i) {
            s.key(Qt::Key_Down);
        }
        s.key(Qt::Key_Right);
        QVERIFY(s.sub->isPopupVisible());
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"iconSizeRequested 2"_s});
        QTRY_VERIFY(s.isGone());

        // Left closes only the submenu, and the menu has the keys again.
        s.key(Qt::Key_F10, Qt::ShiftModifier);
        QVERIFY(s.isShown());
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Return);
        QVERIFY(s.sub->isPopupVisible());
        s.key(Qt::Key_Left);
        QTRY_VERIFY(!s.sub->isPopupVisible());
        QVERIFY(s.isShown());
        s.key(Qt::Key_End);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().last(), u"appearanceRequested"_s);
        QTRY_VERIFY(s.isGone());
        QCOMPARE(s.warnings, QStringList());
    }

    /// The keys go back to the icons.
    void escapeClosesTheMenu()
    {
        MenuScene s;
        for (const bool withSubmenu : {false, true}) {
            s.key(Qt::Key_Menu);
            s.key(Qt::Key_Down);
            if (withSubmenu) {
                s.key(Qt::Key_Right);
                QVERIFY(s.sub->isPopupVisible());
            }
            s.key(Qt::Key_Escape);
            QVERIFY(!s.isShown());
            QTRY_VERIFY(s.isGone());
            QCOMPARE(s.asked(), QStringList());
            s.key(Qt::Key_Home);
            s.key(Qt::Key_A, Qt::ControlModifier);
            const QQuickItem* const view = s.window->findChild<QQuickItem*>(u"view"_s);
            QCOMPARE(view->property("selection").value<QObject*>()->property("count").toInt(), 1);
            s.key(Qt::Key_Escape);
        }
        QCOMPARE(s.object->property("closedCount").toInt(), 2);
    }

    void aPressOutsideClosesTheMenu()
    {
        MenuScene s;
        const QPoint outside(900, 650);
        s.open();
        s.click(s.main, u"View"_s);
        QTest::mouseClick(s.window, Qt::LeftButton, {}, outside);
        QVERIFY(!s.isShown());
        QTRY_VERIFY(s.isGone());
        QCOMPARE(s.asked(), QStringList());

        // A right press opens it at the new place.
        s.open();
        QTest::mouseClick(s.window, Qt::RightButton, {}, outside);
        s.settle();
        QVERIFY(s.isShown());
        QCOMPARE(s.object->property("menuCount").toInt(), 1);
        QCOMPARE(s.object->property("closedCount").toInt(), 2);
        const QRect spot = MenuScene::windowOf(s.main)->property("_q_waylandPopupAnchorRect").toRect();
        QCOMPARE(spot.topLeft(), outside - QPoint(0, 1));
        // It stays after the time of the fade.
        QTest::qWait(250);
        QVERIFY(s.isShown());
        QVERIFY(s.main->isPopupVisible());
    }

    /// The window of the old submenu tells its end after the menu is open again.
    void theMenuOpensAgainWhileItsSubmenuGoesAway()
    {
        MenuScene s;
        s.open();
        s.click(s.main, u"View"_s);
        QVERIFY(s.sub->isPopupVisible());
        QTest::mouseClick(s.window, Qt::RightButton, {}, {900, 650});
        s.settle();
        QVERIFY(s.isShown());
        QCOMPARE(s.object->property("closedCount").toInt(), 1);
        QTest::qWait(250);
        QVERIFY(s.isShown());
        QVERIFY(s.main->isPopupVisible());
        QVERIFY(!s.sub->isPopupVisible());

        // The compositor closes the window, and the app opens the menu before it knows that.
        s.click(s.main, u"View"_s);
        QVERIFY(s.sub->isPopupVisible());
        MenuScene::windowOf(s.main)->close();
        s.open();
        QTest::qWait(250);
        QVERIFY(s.isShown());
        QVERIFY(s.main->isPopupVisible());
        QVERIFY(!s.sub->isPopupVisible());
    }

    /// The old submenu still fades when the menu is open again, and the next submenu needs its window all the same.
    void theNextSubmenuShowsWhileTheOldOneFades()
    {
        MenuScene s;
        s.open();
        s.click(s.main, u"View"_s);
        QQuickItem* const panel = s.panel(s.sub);
        QVERIFY(panel);
        QTRY_COMPARE(panel->opacity(), 1.0);
        QTest::mouseClick(s.window, Qt::RightButton, {}, {500, 100});
        // The end of the old window comes first. The fade of 110 ms goes on, except when the machine stops for longer.
        QCoreApplication::sendPostedEvents();
        QVERIFY(s.isShown());
        QVERIFY(!s.sub->isPopupVisible());
        QMetaObject::invokeMethod(s.panel(s.main)->parentItem(), "openSubmenu", Q_ARG(int, 0));
        s.settle();
        QVERIFY(s.isShown());
        QVERIFY(s.sub->isPopupVisible());
    }

    /// A tap with a finger opens no menu, and it closes an open one.
    void aFingerOutsideClosesTheMenu()
    {
        MenuScene s;
        const QPoint outside(900, 650);
        const std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        s.open();
        QTest::touchEvent(s.window, finger.get()).press(1, outside);
        QTest::touchEvent(s.window, finger.get()).release(1, outside);
        s.settle();
        QVERIFY(!s.isShown());
        QTRY_VERIFY(s.isGone());
        QTest::touchEvent(s.window, finger.get()).press(1, outside);
        QTest::touchEvent(s.window, finger.get()).release(1, outside);
        s.settle();
        QVERIFY(!s.isShown());
        QCOMPARE(s.object->property("menuCount").toInt(), 0);
    }

    /// The menu has its submenu above it. Qt gives each event to the submenu first, and the entry in the menu must get
    /// the whole press, also when the pointer moves.
    void aPressInTheMenuBelowASubmenu()
    {
        MenuScene s;
        const std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        for (const bool touch : {true, false}) {
            s.open();
            s.click(s.main, u"New"_s);
            QVERIFY(s.sub->isPopupVisible());
            const QQuickItem* const item = MenuScene::row(s.main, u"Wallpaper"_s);
            QQuickWindow* const window = item->window();
            // The menu grows while it opens.
            QList<QQuickItem*> panels;
            MenuScene::collect(window->contentItem(), u"menuPanel"_s, panels);
            QCOMPARE(panels.size(), 1);
            QTRY_COMPARE(panels.first()->scale(), 1.0);
            const QPoint at = MenuScene::centerOf(item);
            if (touch) {
                QTest::touchEvent(window, finger.get()).press(1, at);
                QTest::touchEvent(window, finger.get()).move(1, at + QPoint(1, 0));
                QTest::touchEvent(window, finger.get()).release(1, at + QPoint(1, 0));
            } else {
                QTest::mousePress(window, Qt::LeftButton, {}, at);
                QTest::mouseMove(window, at + QPoint(1, 0));
                QTest::mouseRelease(window, Qt::LeftButton, {}, at + QPoint(1, 0));
            }
            s.settle();
            QCOMPARE(s.asked(), QStringList(touch ? 1 : 2, u"wallpaperRequested"_s));
            QTRY_VERIFY(s.isGone());
        }
        // In the submenu too.
        s.open();
        s.click(s.main, u"New"_s);
        const QQuickItem* const item = MenuScene::row(s.sub, u"Text file"_s);
        const QPoint at = MenuScene::centerOf(item);
        QTest::touchEvent(item->window(), finger.get()).press(1, at);
        QTest::touchEvent(item->window(), finger.get()).move(1, at + QPoint(1, 0));
        QTest::touchEvent(item->window(), finger.get()).release(1, at + QPoint(1, 0));
        s.settle();
        QCOMPARE(s.asked().last(), u"newTextFileRequested"_s);
    }

    /// A low monitor. The entry of the open submenu scrolls out of the menu, and its popup must stay possible.
    void aMenuThatScrollsKeepsItsSubmenu()
    {
        MenuScene s;
        s.window->resize(1000, 200);
        s.open({200, 1});
        QQuickWindow* const window = MenuScene::windowOf(s.main);
        QVERIFY(window->height() <= 200);
        s.click(s.main, u"New"_s);
        QVERIFY(s.sub->isPopupVisible());
        QList<QQuickItem*> lists;
        MenuScene::collect(window->contentItem(), u"menuFlick"_s, lists);
        QCOMPARE(lists.size(), 1);
        lists.first()->setProperty("contentY", 100);
        s.settle();
        const QQuickItem* const opener = s.sub->anchor();
        QVERIFY(opener->y() < 0);
        QVERIFY(opener->y() + opener->height() >= 1);
        QVERIFY(s.isShown());
        QVERIFY(s.sub->isPopupVisible());
    }

    void theMenuClosesWithTheWindowOfItsSubmenu()
    {
        MenuScene s;
        s.open();
        s.click(s.main, u"New"_s);
        const QSize size = MenuScene::windowOf(s.sub)->size();
        MenuScene::windowOf(s.sub)->close();
        QTRY_VERIFY(!s.isShown());
        QTRY_VERIFY(s.isGone());
        s.open();
        s.click(s.main, u"New"_s);
        QVERIFY(s.sub->isPopupVisible());
        // The window keeps its size while it goes away.
        QSignalSpy resized(s.sub, &PhosphorShell::PopupWindow::popupWidthChanged);
        s.key(Qt::Key_Left);
        QTRY_VERIFY(!s.sub->isPopupVisible());
        QCOMPARE(resized.count(), 0);
        QCOMPARE(QSize(s.sub->popupWidth(), s.sub->popupHeight()), size);
    }

    /// The app closes the menu when the session locks. Qt closes it when another program gets the keyboard.
    void theMenuClosesForOtherReasons()
    {
        MenuScene s;
        s.open();
        s.click(s.main, u"Sort by"_s);
        QVERIFY(QMetaObject::invokeMethod(s.menu, "close"));
        QVERIFY(!s.isShown());
        QTRY_VERIFY(s.isGone());

        s.open();
        s.click(s.main, u"Sort by"_s);
        MenuScene::windowOf(s.main)->close();
        QTRY_VERIFY(s.isGone());
        s.open();
        QVERIFY(s.main->isPopupVisible());

        // The monitor goes away.
        s.window->hide();
        QTRY_VERIFY(s.isGone());
        QCOMPARE(s.object->property("closedCount").toInt(), 3);
        s.open();
        s.click(s.main, u"Sort by"_s);
        s.object.reset();
        QCOMPARE(s.warnings, QStringList());
    }

    void aChangeShowsInTheOpenMenu()
    {
        MenuScene s;
        s.open();
        const int height = MenuScene::windowOf(s.main)->height();
        s.menu->setProperty("canPaste", false);
        s.menu->setProperty("hasDisplays", false);
        s.settle();
        QCOMPARE(MenuScene::rows(s.main).at(1), u"~Paste"_s);
        QCOMPARE(MenuScene::windowOf(s.main)->height(), height - 36);
        QVERIFY(s.isShown());
    }

    void aScreenReaderReadsTheMenu()
    {
        MenuScene s;
        s.open();
        s.click(s.main, u"View"_s);
        for (const auto& [popup, name] : {std::pair(s.main, u"Desktop"_s), std::pair(s.sub, u"View"_s)}) {
            QAccessibleInterface* const window = QAccessible::queryAccessibleInterface(MenuScene::windowOf(popup));
            QVERIFY(window);
            QAccessibleInterface* panel = nullptr;
            for (int i = 0; i < window->childCount(); ++i) {
                if (window->child(i)->role() == QAccessible::PopupMenu) {
                    panel = window->child(i);
                }
            }
            QVERIFY2(panel, qPrintable(name));
            QCOMPARE(panel->text(QAccessible::Name), name);
        }
        QAccessibleInterface* const medium = QAccessible::queryAccessibleInterface(MenuScene::row(s.sub, u"Medium"_s));
        QCOMPARE(medium->role(), QAccessible::MenuItem);
        QCOMPARE(medium->text(QAccessible::Name), u"Medium"_s);
        QVERIFY(medium->state().checked);
    }
};

int main(int argc, char** argv)
{
    const TestHome home;
    QGuiApplication app(argc, argv);
    TestDesktopMenu test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_desktopmenu.moc"
