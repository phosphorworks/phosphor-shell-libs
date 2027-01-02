// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "menuscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QTest>

#include <algorithm>

namespace IconKind = PhosphorShellDesktop::IconKind;

namespace {

constexpr auto kQml = R"(
    import QtQuick
    import Phosphor.Desktop

    Window {
        id: root

        required property var files
        // What the menu asked, for example "pinRequested true".
        property list<string> asked: []
        property int closedCount: 0
        // The keys that the view leaves to the app.
        property var appKeys: []

        function select(count: int): void {
            chosen.select(["a", "b", "c", "d"].slice(0, count));
        }
        function openMenu(): void {
            menu.openFor(chosen, Qt.point(200, 1));
        }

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
            Keys.onPressed: event => root.appKeys = root.appKeys.concat([event.key])
            onMenuRequested: (position, onIcons) => {
                if (onIcons)
                    menu.openFor(chosen, position);
            }

            IconMenu {
                id: menu
                objectName: "menu"
                anchors.fill: parent
                apps: [{ id: "editor.desktop", name: "Text editor", isDefault: true },
                       { id: "browser.desktop", name: "Browser", isDefault: false }]
                appActions: [{ id: "new-window", name: "Neues Fenster" },
                             { id: "new-private-window", name: "Neues privates Fenster" }]
                canPaste: true
                trashIsEmpty: false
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

IconFile icon(const char* name, int kind, bool mayLaunch = false, bool isSymlink = false)
{
    return {.fileName = name, .kind = kind, .isSymlink = isSymlink, .mayLaunch = mayLaunch};
}

/// The menu of these icons, all of them selected.
class IconScene : public MenuScene
{
public:
    explicit IconScene(const std::vector<IconFile>& icons)
        : MenuScene(kQml, icons)
    {
        QMetaObject::invokeMethod(window, "select", Q_ARG(int, int(icons.size())));
    }

    void openMenu()
    {
        QMetaObject::invokeMethod(window, "openMenu");
        settle();
    }

    [[nodiscard]] bool isRenaming() const
    {
        return std::ranges::any_of(window->findChildren<QQuickItem*>(), [](const QQuickItem* item) {
            return item->property("isRenaming").toBool();
        });
    }

    /// The name of the icon of each entry.
    [[nodiscard]] QStringList pictures() const
    {
        QStringList names;
        const QVariantList entries = menu->property("entries").toList();
        for (const QVariant& entry : entries) {
            if (entry.toMap().contains(u"run"_s)) {
                names.append(entry.toMap().value(u"icon"_s).toString());
            }
        }
        return names;
    }
};

const IconFile kFile = icon("a", IconKind::File);
const IconFile kAllowed = icon("a", IconKind::AppLink, true);
const IconFile kBlocked = icon("a", IconKind::AppLink, false);
const QStringList kFileRows{u"Open"_s,
                            u"Open with"_s,
                            u"Show in Files"_s,
                            u"-"_s,
                            u"Cut"_s,
                            u"Copy"_s,
                            u"Copy the path"_s,
                            u"Duplicate"_s,
                            u"Make a link"_s,
                            u"-"_s,
                            u"Rename"_s,
                            u"Pack into an archive"_s,
                            u"Move to the trash"_s,
                            u"-"_s,
                            u"Properties"_s};

} // namespace

/// The menu of the selected icons.
class TestIconMenu : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // ShellEngine registers PopupWindow, and no engine is here.
        qmlRegisterType<PhosphorShell::PopupWindow>("Phosphor.Shell", 1, 0, "PopupWindow");
    }

    /// The texts, the order and the icons of the design.
    void theEntriesOfTheDesign_data()
    {
        QTest::addColumn<std::vector<IconFile>>("icons");
        QTest::addColumn<QStringList>("rows");
        QTest::addColumn<QStringList>("pictures");
        const QStringList filePictures{u"external"_s, u"grid"_s, u"folder"_s, u"cut"_s,     u"copy"_s,  u"text"_s,
                                       u"layers"_s,   u"link"_s, u"edit"_s,   u"package"_s, u"trash"_s, u"info"_s};
        QTest::newRow("file") << std::vector{kFile} << kFileRows << filePictures;
        QTest::newRow("unknown kind") << std::vector{icon("a", 57)} << kFileRows << filePictures;
        QTest::newRow("location") << std::vector{icon("a", IconKind::LocationLink, false, true)} << kFileRows
                                  << filePictures;
        QStringList rows = kFileRows;
        QStringList pictures = filePictures;
        rows.insert(2, u"Set as wallpaper"_s);
        pictures.insert(2, u"image"_s);
        QTest::newRow("picture") << std::vector{icon("a", IconKind::Picture)} << rows << pictures;
        rows = kFileRows;
        rows[2] = u"Show the original"_s;
        QTest::newRow("symbolic link") << std::vector{icon("a", IconKind::File, false, true)} << rows << filePictures;
        rows = kFileRows;
        pictures = filePictures;
        rows[1] = u"Open a terminal here"_s;
        pictures[1] = u"terminal"_s;
        rows.insert(6, u"Paste into the folder"_s);
        pictures.insert(5, u"paste"_s);
        QTest::newRow("folder") << std::vector{icon("a", IconKind::Folder)} << rows << pictures;
        const QStringList appPictures{u"external"_s, u"windowNew"_s, u"eyeOff"_s, u"pin"_s,
                                      u"shield"_s,   u"edit"_s,      u"close"_s,  u"info"_s};
        QTest::newRow("app") << std::vector{kAllowed}
                             << QStringList{u"Open"_s, u"Neues Fenster"_s,   u"Neues privates Fenster"_s,
                                            u"-"_s,    u"Pin to launcher"_s, u"Allow launching*"_s,
                                            u"-"_s,    u"Rename"_s,          u"Remove from desktop"_s,
                                            u"-"_s,    u"Properties"_s}
                             << appPictures;
        IconFile ofTheSystem = kAllowed;
        ofTheSystem.isSystemApp = true;
        QStringList systemPictures = appPictures;
        systemPictures.removeOne(u"shield"_s);
        QTest::newRow("app of the system")
            << std::vector{ofTheSystem}
            << QStringList{u"Open"_s, u"Neues Fenster"_s, u"Neues privates Fenster"_s, u"-"_s, u"Pin to launcher"_s,
                           u"-"_s,    u"Rename"_s,        u"Remove from desktop"_s,    u"-"_s, u"Properties"_s}
            << systemPictures;
        QTest::newRow("app that is not allowed")
            << std::vector{kBlocked} << QStringList{u"~Open"_s, u"~Neues Fenster"_s,  u"~Neues privates Fenster"_s,
                                                    u"-"_s,     u"Pin to launcher"_s, u"Allow launching"_s,
                                                    u"-"_s,     u"Rename"_s,          u"Remove from desktop"_s,
                                                    u"-"_s,     u"Properties"_s}
            << appPictures;
        QTest::newRow("trash") << std::vector{icon("a", IconKind::Trash)}
                               << QStringList{u"Open"_s, u"Empty the trash"_s, u"-"_s, u"Properties"_s}
                               << QStringList{u"external"_s, u"trash"_s, u"info"_s};
        QTest::newRow("three files") << std::vector{kFile, icon("b", IconKind::Folder), icon("c", IconKind::Picture)}
                                     << QStringList{u"# 3 selected"_s,
                                                    u"Open all"_s,
                                                    u"-"_s,
                                                    u"Cut"_s,
                                                    u"Copy"_s,
                                                    u"Copy the paths"_s,
                                                    u"Duplicate"_s,
                                                    u"-"_s,
                                                    u"Move to a new folder"_s,
                                                    u"Rename"_s,
                                                    u"Pack into an archive"_s,
                                                    u"Move to the trash"_s,
                                                    u"-"_s,
                                                    u"Properties"_s}
                                     << QStringList{u"external"_s, u"cut"_s,  u"copy"_s,    u"text"_s,  u"layers"_s,
                                                    u"folder"_s,   u"edit"_s, u"package"_s, u"trash"_s, u"info"_s};
        const auto few = [](const QString& open, const QString& remove) {
            return QStringList{u"# 2 selected"_s, open, u"-"_s, remove, u"-"_s, u"Properties"_s};
        };
        const QStringList trashPictures{u"external"_s, u"trash"_s, u"info"_s};
        const QStringList closePictures{u"external"_s, u"close"_s, u"info"_s};
        const IconFile other = icon("b", IconKind::AppLink, true);
        QTest::newRow("file and app") << std::vector{kFile, other} << few(u"Open all"_s, u"Move to the trash"_s)
                                      << trashPictures;
        QTest::newRow("file and app that is not allowed")
            << std::vector{kFile, icon("b", IconKind::AppLink)} << few(u"~Open all"_s, u"Move to the trash"_s)
            << trashPictures;
        QTest::newRow("two apps") << std::vector{kAllowed, other} << few(u"Open all"_s, u"Remove from desktop"_s)
                                  << closePictures;
        QTest::newRow("two apps, one not allowed")
            << std::vector{kBlocked, other} << few(u"~Open all"_s, u"Remove from desktop"_s) << closePictures;
        QTest::newRow("app and trash") << std::vector{kAllowed, icon("b", IconKind::Trash)}
                                       << QStringList{u"# 2 selected"_s, u"Open all"_s, u"-"_s, u"Properties"_s}
                                       << QStringList{u"external"_s, u"info"_s};
    }

    void theEntriesOfTheDesign()
    {
        QFETCH(const std::vector<IconFile>, icons);
        QFETCH(const QStringList, rows);
        QFETCH(const QStringList, pictures);
        IconScene s(icons);
        QVERIFY(s.isGone());
        s.openMenu();
        QCOMPARE(MenuScene::rows(s.main), rows);
        QCOMPARE(s.pictures(), pictures);
        QCOMPARE(s.warnings, QStringList());
    }

    void theAppsOfAFile()
    {
        IconScene s({kFile});
        s.openMenu();
        s.click(s.main, u"Open with"_s);
        QCOMPARE(MenuScene::rows(s.sub), (QStringList{u"Text editor*"_s, u"Browser"_s, u"-"_s, u"Other app"_s}));
        s.menu->setProperty("apps", QVariantList());
        s.settle();
        QCOMPARE(MenuScene::rows(s.sub), QStringList{u"Other app"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    /// The files can go away while the app looks for their apps.
    void noIconHasNoMenu()
    {
        IconScene s({kFile});
        QMetaObject::invokeMethod(s.window, "select", Q_ARG(int, 0));
        s.openMenu();
        QVERIFY(s.isGone());
        // It also closes the menu of the icons before.
        QMetaObject::invokeMethod(s.window, "select", Q_ARG(int, 1));
        s.openMenu();
        QVERIFY(s.isShown());
        QMetaObject::invokeMethod(s.window, "select", Q_ARG(int, 0));
        s.openMenu();
        QVERIFY(!s.isShown());
        QCOMPARE(s.warnings, QStringList());
    }

    void whatIsNotPossible()
    {
        IconScene s({icon("a", IconKind::Folder)});
        s.menu->setProperty("canPaste", false);
        s.openMenu();
        const QStringList rows = MenuScene::rows(s.main);
        QVERIFY(rows.contains(u"~Paste into the folder"_s));
        s.click(s.main, u"Paste into the folder"_s);
        QCOMPARE(s.asked(), QStringList());
        QVERIFY(s.isShown());

        IconScene trash({icon("a", IconKind::Trash)});
        trash.menu->setProperty("trashIsEmpty", true);
        trash.openMenu();
        QCOMPARE(MenuScene::rows(trash.main).at(1), u"~Empty the trash"_s);

        IconScene app({kAllowed});
        app.menu->setProperty("appActions", QVariantList());
        app.menu->setProperty("pinned", true);
        app.openMenu();
        QCOMPARE(MenuScene::rows(app.main).first(3), (QStringList{u"Open"_s, u"-"_s, u"Unpin from launcher"_s}));

        IconScene foreign({kAllowed});
        foreign.menu->setProperty("canPin", false);
        foreign.openMenu();
        QVERIFY(MenuScene::rows(foreign.main).contains(u"~Pin to launcher"_s));

        IconScene removed({kAllowed});
        removed.menu->setProperty("canPin", false);
        removed.menu->setProperty("pinned", true);
        removed.openMenu();
        QVERIFY(MenuScene::rows(removed.main).contains(u"Unpin from launcher"_s));
    }

    /// An app that is not allowed starts by no way from the menu.
    void aBlockedAppDoesNotStart()
    {
        for (const std::vector<IconFile>& icons : {std::vector{kBlocked}, {kFile, icon("b", IconKind::AppLink)}}) {
            IconScene s(icons);
            s.openMenu();
            const QStringList rows = MenuScene::rows(s.main);
            for (QString row : rows) {
                if (row.startsWith(u'~')) {
                    s.click(s.main, row.sliced(1));
                }
            }
            QVERIFY(s.isShown());
            // The first entry that is not dim.
            s.key(Qt::Key_Home);
            s.key(Qt::Key_Return);
            QCOMPARE(s.asked().size(), 1);
            QVERIFY(!s.asked().first().startsWith(u"open"_s));
            QVERIFY(!s.asked().first().startsWith(u"appAction"_s));
        }
    }

    void eachEntryAsksTheApp_data()
    {
        QTest::addColumn<std::vector<IconFile>>("icons");
        QTest::addColumn<QString>("opener");
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("asked");
        const auto row = [](const std::vector<IconFile>& icons, const char* entry, const char* asked,
                            const char* opener = "") {
            QTest::addRow("%s of %d to %d, %d icons", asked, icons.front().kind, icons.back().kind, int(icons.size()))
                << icons << QString::fromLatin1(opener) << QString::fromLatin1(entry) << QString::fromLatin1(asked);
        };
        const std::vector file{kFile};
        row(file, "Open", "openRequested");
        row(file, "Text editor", "openWithRequested editor.desktop", "Open with");
        row(file, "Browser", "openWithRequested browser.desktop", "Open with");
        row(file, "Other app", "otherAppRequested", "Open with");
        row(file, "Show in Files", "showInFilesRequested");
        row(file, "Cut", "cutRequested");
        row(file, "Copy", "copyRequested");
        row(file, "Copy the path", "copyPathRequested");
        row(file, "Duplicate", "duplicateRequested");
        row(file, "Make a link", "linkRequested");
        row(file, "Rename", "renameRequested");
        row(file, "Pack into an archive", "archiveRequested");
        row(file, "Move to the trash", "trashRequested");
        row(file, "Properties", "propertiesRequested");
        row({icon("a", IconKind::File, false, true)}, "Show the original", "showOriginalRequested");
        row({icon("a", IconKind::Picture)}, "Set as wallpaper", "wallpaperRequested");
        const std::vector folder{icon("a", IconKind::Folder)};
        row(folder, "Open a terminal here", "terminalRequested");
        row(folder, "Paste into the folder", "pasteRequested");
        const std::vector app{kAllowed};
        row(app, "Open", "openRequested");
        row(app, "Neues Fenster", "appActionRequested new-window");
        row(app, "Neues privates Fenster", "appActionRequested new-private-window");
        row(app, "Pin to launcher", "pinRequested true");
        row(app, "Allow launching", "launchingRequested false");
        row(app, "Rename", "renameRequested");
        row(app, "Remove from desktop", "removeRequested");
        row({kBlocked}, "Allow launching", "launchingRequested true");
        const std::vector trash{icon("a", IconKind::Trash)};
        row(trash, "Open", "openRequested");
        row(trash, "Empty the trash", "emptyTrashRequested");
        const std::vector files{kFile, icon("b", IconKind::Folder)};
        row(files, "Open all", "openRequested");
        row(files, "Copy the paths", "copyPathRequested");
        row(files, "Move to a new folder", "newFolderRequested");
        row(files, "Rename", "renameRequested");
        row(files, "Move to the trash", "trashRequested");
        row({kFile, icon("b", IconKind::AppLink, true)}, "Move to the trash", "trashRequested");
        row({kAllowed, icon("b", IconKind::AppLink, true)}, "Remove from desktop", "removeRequested");
    }

    void eachEntryAsksTheApp()
    {
        QFETCH(const std::vector<IconFile>, icons);
        QFETCH(const QString, opener);
        QFETCH(const QString, entry);
        QFETCH(const QString, asked);
        IconScene s(icons);
        s.openMenu();
        if (!opener.isEmpty()) {
            s.click(s.main, opener);
        }
        s.click(opener.isEmpty() ? s.main : s.sub, entry);
        QCOMPARE(s.asked(), QStringList{asked});
        QCOMPARE(s.window->property("closedCount").toInt(), 1);
        QTRY_VERIFY(s.isGone());
        QCOMPARE(s.warnings, QStringList());
    }

    void aRightClickOnAnIconOpensTheMenu()
    {
        IconScene s({kFile});
        QTest::mouseClick(s.window, Qt::RightButton, {}, {60, 60});
        s.settle();
        QCOMPARE(MenuScene::rows(s.main), kFileRows);
    }

    /// The view renames one icon and several.
    void theRenameKeyIsForTheView()
    {
        for (const int count : {1, 2}) {
            IconScene s({kFile, icon("b", IconKind::File)});
            QMetaObject::invokeMethod(s.window, "select", Q_ARG(int, count));
            s.key(Qt::Key_F2);
            QCOMPARE(s.window->property("appKeys").toList(), QVariantList());
            QVERIFY(s.isRenaming());
        }
    }

    void theKeysWork()
    {
        IconScene s({kFile});
        s.key(Qt::Key_Menu);
        QVERIFY(s.isShown());
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Right);
        QVERIFY(s.sub->isPopupVisible());
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"openWithRequested browser.desktop"_s});
        QTRY_VERIFY(s.isGone());
        s.key(Qt::Key_F10, Qt::ShiftModifier);
        s.key(Qt::Key_Escape);
        QTRY_VERIFY(s.isGone());
        QCOMPARE(s.asked().size(), 1);
        // The keys are at the icons again.
        s.key(Qt::Key_F10, Qt::ShiftModifier);
        QVERIFY(s.isShown());
    }

    /// The menu says what the icons are now, and not what they were the last time.
    void theNextMenuIsForTheNewState()
    {
        IconScene s({kBlocked});
        s.openMenu();
        QCOMPARE(MenuScene::rows(s.main).first(), u"~Open"_s);
        s.key(Qt::Key_Escape);
        s.files.change("a", kAllowed);
        s.openMenu();
        QCOMPARE(MenuScene::rows(s.main).first(), u"Open"_s);
        s.key(Qt::Key_Escape);
        s.files.change("a", icon("a", IconKind::File, false, true));
        s.openMenu();
        QCOMPARE(MenuScene::rows(s.main).at(2), u"Show the original"_s);
        s.key(Qt::Key_Escape);
        s.files.change("a", kFile);
        s.openMenu();
        QCOMPARE(MenuScene::rows(s.main), kFileRows);
    }

    void onlyTheTrashHasTheDangerColor()
    {
        for (const IconFile& file : {kFile, icon("a", IconKind::Folder), kAllowed, icon("a", IconKind::Trash)}) {
            IconScene s({file});
            s.openMenu();
            QStringList danger;
            const QVariantList entries = s.menu->property("entries").toList();
            for (const QVariant& entry : entries) {
                if (entry.toMap().value(u"danger"_s).toBool()) {
                    danger.append(entry.toMap().value(u"label"_s).toString());
                }
            }
            QCOMPARE(danger, file.kind == IconKind::Trash ? QStringList{u"Empty the trash"_s} : QStringList());
        }
    }

    /// The name of the menu is the safe text of the icon, and never the raw name.
    void aScreenReaderReadsTheMenu()
    {
        IconFile file = kFile;
        file.label = u"Safe label"_s;
        const auto nameOf = [](const IconScene& s) {
            QAccessibleInterface* const window = QAccessible::queryAccessibleInterface(MenuScene::windowOf(s.main));
            for (int i = 0; window && i < window->childCount(); ++i) {
                if (window->child(i)->role() == QAccessible::PopupMenu) {
                    return window->child(i)->text(QAccessible::Name);
                }
            }
            return QString();
        };
        IconScene one({file});
        one.openMenu();
        QCOMPARE(nameOf(one), u"Safe label"_s);
        QAccessibleInterface* const open = QAccessible::queryAccessibleInterface(MenuScene::row(one.main, u"Open"_s));
        QCOMPARE(open->role(), QAccessible::MenuItem);
        QCOMPARE(open->text(QAccessible::Name), u"Open"_s);
        IconScene two({file, icon("b", IconKind::File)});
        two.openMenu();
        QCOMPARE(nameOf(two), u"Selected icons"_s);
    }
};

int main(int argc, char** argv)
{
    const TestHome home;
    QGuiApplication app(argc, argv);
    TestIconMenu test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_iconmenu.moc"
