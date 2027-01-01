// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A QML engine imports the module, makes the model, the actions and the app
// links, and reads their enums.

#include "fileids.h"
#include "filetestguard.h"
#include "systemcalls.h"

#include <PhosphorServiceFiles/PhosphorServiceFiles.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScopeGuard>
#include <QTest>

#include <cstdio>
#include <memory>

#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {
constexpr auto kQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property DesktopFolderModel files: DesktopFolderModel { sortKey: Files.Manual }
    readonly property bool isReady: files.state === Files.Ready
    readonly property int count: files.count
    property Instantiator rows: Instantiator {
        model: root.files
        delegate: QtObject {
            required property string label
            required property int kind
            readonly property bool isPicture: kind === Files.Picture
        }
    }
    function describe(row) {
        const item = rows.objectAt(row);
        return item.label + (item.isPicture ? " picture" : " other");
    }
}
)";

constexpr auto kActionsQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property DesktopFolderModel files: DesktopFolderModel {}
    property FileActions actions: FileActions {
        folder: root.files.folder
        onFinished: result => {
            root.last = result;
            root.ended++;
            root.refused += result.error === Files.ChangedSince ? 1 : 0;
            if (result.action === Files.ListTrash) {
                root.listCount = result.count;
                root.listSize = result.isSizeKnown ? result.size : -1;
                root.actions.emptyTrash(result.id);
            }
        }
    }
    property var last: null
    property int ended: 0
    readonly property int count: files.count
    readonly property bool undoesRename: actions.canUndo && actions.undoAction === Files.Rename
    property Instantiator rows: Instantiator {
        model: root.files
        delegate: QtObject {
            required property var fileName
            required property string fileId
        }
    }
    function make() { return actions.makeTextFile("New text file.txt"); }
    function rowOfLast() { return files.rowOf(last.fileName); }
    function renameRow(row, name) {
        const item = rows.objectAt(row);
        return actions.rename(item.fileName, item.fileId, name);
    }
    function renameTo(old, name) { return actions.rename(old, rows.objectAt(files.rowOf(old)).fileId, name); }
    // Each of these is no id of the file. The first ones are what a mistake in QML gives.
    function renameWrongly(name) {
        const id = rows.objectAt(files.rowOf(name)).fileId;
        const parts = id.split(":");
        const wrong = [undefined, null, "", 0, NaN, Number(parts[2]), true, {}, [], new ArrayBuffer(8), parts,
            id.toUpperCase() + " ", id.slice(1), id + "0", [parts[0], parts[1], Number(parts[2]) + 1, parts[3]].join(":")];
        let started = 0;
        for (const value of wrong) {
            for (const act of [() => actions.rename(name, value, "wrong"), () => actions.moveToTrash([name], [value]),
                    () => actions.moveToTrash([name], value), () => actions.moveTo([name], [value], files.folder + "/.."),
                    () => actions.renameAll([name], [value], "wrong"), () => actions.renameAll([name], value, "wrong"),
                    () => actions.rename(name, "wrong"), () => actions.moveToTrash([name]),
                    () => actions.renameAll([name], "wrong"),
                    () => actions.moveTo([name], files.folder + "/..")]) {
                try {
                    act();
                    started++;
                } catch (error) {
                    threw++;
                }
            }
        }
        return started;
    }
    property int threw: 0
    property int refused: 0
    property TrashState trash: TrashState {}
    readonly property int trashCount: trash.count
    readonly property bool trashIsEmpty: trash.isEmpty
    function trashRowAndText(row, name) {
        const item = rows.objectAt(row);
        return actions.moveToTrash([item.fileName, name], [item.fileId, ""]);
    }
    readonly property string appIds: files.appIds.join()
    function takeApp(id) { return actions.moveAppLinksToTrash(files.fileNamesOfApp(id), id); }
    property int listCount: -1
    property double listSize: -1
    function askAndEmptyTrash() { actions.listTrash(); }
    function trashResult() {
        return last.action === Files.MoveToTrash && last.error === Files.SourceMissing && last.fileNames.length === 1
            && files.rowOf(last.fileNames[0]) === -1 && last.failures.length === 1
            && last.failures[0].error === Files.SourceMissing && last.failures[0].reason.length > 0;
    }
    function lastExists() { return last.error === Files.Exists; }
    function lastHasSlash() { return last.error === Files.InvalidName && last.nameError === Files.HasSlash; }
}
)";

constexpr auto kAppLinksQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property DesktopFolderModel files: DesktopFolderModel { approvalStore: links.approvalStore }
    property AppLinks links: AppLinks {
        folder: root.files.folder
        terminalCommand: ["term", "-e"]
        removedVariables: ["QT_X"]
        onFinished: result => {
            root.last = result;
            root.ended++;
        }
    }
    property var last: null
    property int ended: 0
    readonly property int count: files.count
    function ask(name) { return links.inspect(name); }
    function answer() { return links.allow(last.fileName, last.info.token); }
    function describe() {
        const info = last.info;
        return [last.error === AppLinks.NoError, last.operation === AppLinks.Inspect, last.isAllowed,
            info.displayName, info.command.length, info.actions.length, info.actions[0].id,
            info.actions[0].name, info.actions[0].error === AppLinks.NoError].join("|");
    }
    function isAllowed() { return last.isAllowed; }
    function start(name) { return links.launch(name, "none"); }
    function hasUnknownAction() { return last.error === AppLinks.UnknownAction; }
}
)";

constexpr auto kOpenerQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property FileOpener opener: FileOpener {
        approvalStore: ""
        onFinished: result => {
            root.last = result;
            root.ended++;
        }
    }
    property var last: null
    property int ended: 0
    function list(name) { opener.listApps([name]); }
    function setDefault() { opener.setDefaultApp(last.mimeType, last.otherApps[0].id); }
    function open(name) { opener.open([name]); }
    function describe() {
        const app = last.otherApps[0];
        return [last.error === FileOpener.NoError, last.operation === FileOpener.ListApps, last.mimeType,
            last.apps.length, app.id, app.name, app.isDefault].join("|");
    }
    function isSet() { return last.operation === FileOpener.SetDefaultApp && last.error === FileOpener.NoError; }
    function isNotStarted() {
        return last.startCount === 0 && last.failures[0].error === FileOpener.StartFailed
            && last.failures[0].reason.length > 0;
    }
}
)";

constexpr auto kCopyQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property FileActions actions: FileActions {
        onConflict: conflict => {
            root.asked = [conflict.label, conflict.others, conflict.existing.place, conflict.existing.size,
                conflict.existing.kind === Files.File, conflict.incoming.isNewer].join("|");
            for (const wrong of [100, 257, 258, 0, -1, 1e300, "text", "KeepBoth", {}, Files.NoSuchAnswer]) {
                try {
                    root.actions.answer(conflict.question, wrong, true);
                } catch (error) {
                    root.refused++;
                }
            }
            root.actions.answer(conflict.question, Files.KeepBoth, true);
        }
        onTransferProgress: progress => { root.bytes = progress.isTotalKnown ? progress.bytesDone : -1; }
        onFinished: result => {
            root.ended = [result.action === Files.Copy, result.error === Files.NoError, result.fileNames.length,
                result.skipped.length].join("|");
        }
    }
    property int refused: 0
    property string asked
    property string ended
    property real bytes: -1
    function copy(folder, path) { actions.folder = folder; return actions.copyHere([path]); }
}
)";

constexpr auto kMoveQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property FileActions actions: FileActions {
        onConflict: conflict => {
            root.asked = [conflict.label, conflict.existing.size, conflict.canReplace].join("|");
            root.actions.answer(conflict.question, conflict.canReplace ? Files.Replace : Files.Skip, true);
        }
        onFinished: result => {
            root.ended = [result.action === Files.Move, result.error === Files.NoError, result.fileNames.length,
                result.skipped.length].join("|");
        }
    }
    property string asked
    property string ended
    function move(folder, path) { actions.folder = folder; return actions.moveHere([path]); }
}
)";

constexpr auto kClipboardQml = R"(
import QtQml
import Phosphor.Service.Files 1.0

QtObject {
    id: root
    property FileActions actions: FileActions {
        onFinished: result => {
            root.ended = [result.action === Files.Move, result.error === Files.NoError, result.fileNames.length].join("|");
        }
    }
    property int number: 0
    property FileClipboard clipboard: FileClipboard {
        actions: root.actions
        onOffered: contents => {
            root.formats = Object.keys(contents).filter(name => clipboard.formats().includes(name)).length;
            clipboard.setContents(++root.number, contents);
        }
    }
    property int formats: 0
    property string ended
    function cut(name, id) { return clipboard.cut([name], [id]); }
    function state() {
        return [clipboard.canPaste, clipboard.cutNames.length, clipboard.cutIds.length].join("|");
    }
    function paste(folder, id) {
        const paste = clipboard.pasteInto(folder, id);
        return [paste.id > 0, paste.error === Files.NoError, clipboard.paste().error === Files.CutIsUsed].join("|");
    }
}
)";
} // namespace

class QmlFacadeTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void moduleLoads()
    {
        registerQmlTypes();
        registerQmlTypes(); // a second call does nothing
        QFile file(QDir::homePath() + QLatin1String("/Desktop/photo.png"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();

        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kQml, QUrl(QStringLiteral("qrc:/test_files.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_VERIFY_WITH_TIMEOUT(root->property("isReady").toBool(), 30000);
        QTRY_COMPARE(root->property("count").toInt(), 1);
        QVariant text;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "describe", Q_RETURN_ARG(QVariant, text),
                                          Q_ARG(QVariant, QVariant(0))));
        QCOMPARE(text.toString(), QStringLiteral("photo.png picture"));
        QCOMPARE(root->property("files").value<DesktopFolderModel*>()->sortKey(), SortKey::Manual);
    }

    void actionsFromQml()
    {
        registerQmlTypes();
        const QString desktop = QDir::homePath() + QLatin1String("/Desktop/");
        QVERIFY(QFile::remove(desktop + QLatin1String("photo.png")));
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kActionsQml, QUrl(QStringLiteral("qrc:/test_actions.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        const auto call = [&root](const char* function, const QVariantList& arguments = {}) {
            QVariant result;
            bool ok = false;
            if (arguments.isEmpty()) {
                ok = QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result));
            } else {
                ok = QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result),
                                               Q_ARG(QVariant, arguments[0]), Q_ARG(QVariant, arguments[1]));
            }
            return ok ? result : QVariant(QStringLiteral("no call"));
        };

        QCOMPARE(call("make").toInt(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 1, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("count").toInt(), 1, 30000);
        QCOMPARE(call("rowOfLast").toInt(), 0);

        // The key of the row has each byte, also when it is no text.
        QCOMPARE(call("renameRow", {0, QStringLiteral("Notes.txt")}).toInt(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 2, 30000);
        QVERIFY(QFile::exists(desktop + QLatin1String("Notes.txt")));
        QVERIFY(root->property("undoesRename").toBool());

        // A text works as a name too.
        QFile other(desktop + QStringLiteral("\u00E9t\u00E9"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.close();
        QTRY_COMPARE_WITH_TIMEOUT(root->property("count").toInt(), 2, 30000);
        call("renameTo", {QStringLiteral("\u00E9t\u00E9"), QStringLiteral("Notes.txt")});
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 3, 30000);
        QVERIFY(call("lastExists").toBool());
        call("renameTo", {QStringLiteral("Notes.txt"), QStringLiteral("a/b")});
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 4, 30000);
        QVERIFY(call("lastHasSlash").toBool());

        QVERIFY(QMetaObject::invokeMethod(root->property("actions").value<FileActions*>(), "undo"));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 5, 30000);
        QVERIFY(QFile::exists(desktop + QLatin1String("New text file.txt")));

        const QByteArray bytes = QFile::encodeName(desktop) + "caf\xE9";
        QCOMPARE(
            ::rename(QFile::encodeName(desktop + QLatin1String("New text file.txt")).constData(), bytes.constData()),
            0);
        QVERIFY(other.remove());
        QTRY_VERIFY_WITH_TIMEOUT(root->property("files").value<DesktopFolderModel*>()->rowOf("caf\xE9") == 0
                                     && root->property("count").toInt() == 1,
                                 30000);
        call("renameRow", {0, QStringLiteral("coffee")});
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 6, 30000);
        QVERIFY(QFile::exists(desktop + QLatin1String("coffee")));

        // One name from the row, and one text that names no file.
        QCOMPARE(::rename(QFile::encodeName(desktop + QLatin1String("coffee")).constData(), bytes.constData()), 0);
        QTRY_VERIFY_WITH_TIMEOUT(root->property("files").value<DesktopFolderModel*>()->rowOf("caf\xE9") == 0
                                     && root->property("count").toInt() == 1,
                                 30000);
        call("trashRowAndText", {0, QStringLiteral("gone")});
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 7, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("trashCount").toInt(), 1, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("count").toInt(), 0, 30000);
        QVERIFY(call("trashResult").toBool());
        QVERIFY(!root->property("trashIsEmpty").toBool());
        call("askAndEmptyTrash");
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 9, 30000);
        QCOMPARE(root->property("listCount").toInt(), 1);
        QVERIFY(root->property("listSize").toDouble() >= 0);
        QTRY_VERIFY_WITH_TIMEOUT(root->property("trashIsEmpty").toBool(), 30000);
    }

    void sameDiskFoldersFromQml()
    {
        registerQmlTypes();
        const QByteArray name = QFile::encodeName(QDir::homePath()) + "/Desktop/near\xE9";
        QVERIFY(::mkdir(name.constData(), 0700) == 0);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQml
import Phosphor.Service.Files
QtObject {
    id: root
    property DesktopFolderModel files: DesktopFolderModel {}
    property SameDiskFolders same: SameDiskFolders { folder: root.files.folder }
    property Instantiator rows: Instantiator {
        model: root.files
        delegate: QtObject {
            required property var fileName
            required property string fileId
        }
        onObjectAdded: (index, row) => root.same.look([row.fileName], [row.fileId])
    }
    // As in the view of the desktop.
    property list<var> names: same.names
    readonly property bool hasRow: names.length === 1 && rows.count === 1
        && files.rowOf(names[0]) === 0
}
)",
                          QUrl(QStringLiteral("qrc:/test_samedisk.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_VERIFY_WITH_TIMEOUT(root->property("hasRow").toBool(), 30000);
        QVERIFY(::rmdir(name.constData()) == 0);
    }

    void propertiesFromQml()
    {
        registerQmlTypes();
        const QByteArray name = QFile::encodeName(QDir::homePath()) + "/Desktop/seen\xE9";
        std::FILE* const file = std::fopen(name.constData(), "w");
        QVERIFY(file);
        std::fputs("text", file);
        QCOMPARE(std::fclose(file), 0);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQml
import Phosphor.Service.Files
QtObject {
    id: root
    property int lastId
    property string seen
    property DesktopFolderModel files: DesktopFolderModel {}
    property FileProperties properties: FileProperties {
        folder: root.files.folder
        onFound: result => root.seen += [result.id === root.lastId, result.error === Files.NoError,
            result.typeText !== "", result.isAccessKnown, result.canRead, result.canChange].join("|")
        onSized: (id, size) => root.seen += "|" + (id === root.lastId) + "|" + size
    }
    property Instantiator rows: Instantiator {
        model: root.files
        delegate: QtObject {
            required property var fileName
            required property string fileId
        }
        onObjectAdded: (index, row) => root.lastId = root.properties.read([row.fileName], [row.fileId])
    }
}
)",
                          QUrl(QStringLiteral("qrc:/test_properties.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("seen").toString(),
                                  QStringLiteral("true|true|true|true|true|true|true|4"), 30000);
        QVERIFY(::unlink(name.constData()) == 0);
    }

    void templatesFromQml()
    {
        registerQmlTypes();
        const QByteArray home = QFile::encodeName(QDir::homePath());
        const QByteArray name = home + "/Templates/seen\xE9.txt";
        QVERIFY(QDir::home().mkpath(QStringLiteral("Templates")));
        std::FILE* const file = std::fopen(name.constData(), "w");
        QVERIFY(file);
        std::fputs("text", file);
        QCOMPARE(std::fclose(file), 0);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
import QtQml
import Phosphor.Service.Files
QtObject {
    id: root
    property string seen
    property DesktopFolderModel files: DesktopFolderModel {}
    property FileActions actions: FileActions {
        folder: root.files.folder
        onFinished: result => root.seen = [result.error === Files.NoError, result.action === Files.NewTextFile,
            result.fileName.byteLength].join("|")
    }
    property TemplateList templates: TemplateList {
        onChanged: {
            if (labels.length === 1)
                root.actions.makeFromTemplate(paths[0], fileIds[0]);
        }
    }
}
)",
                          QUrl(QStringLiteral("qrc:/test_templates.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("seen").toString(), QStringLiteral("true|true|9"), 30000);
        QCOMPARE(::unlink(QByteArray(home + "/Desktop/seen\xE9.txt").constData()), 0);
        QCOMPARE(::unlink(name.constData()), 0);
        QVERIFY(QDir::home().rmdir(QStringLiteral("Templates")));
    }

    void installedAppsFromQml()
    {
        registerQmlTypes();
        const QString home = QDir::homePath();
        const auto restore =
            qScopeGuard([data = qgetenv("XDG_DATA_DIRS"), hasData = qEnvironmentVariableIsSet("XDG_DATA_DIRS")] {
                hasData ? qputenv("XDG_DATA_DIRS", data) : qunsetenv("XDG_DATA_DIRS");
            });
        qputenv("XDG_DATA_DIRS", QFile::encodeName(home + QLatin1String("/installed")));
        QVERIFY(QDir().mkpath(home + QLatin1String("/installed/applications")));
        const QByteArray name = "caf\xE9.desktop";
        for (const QByteArray& path : {QByteArray(QFile::encodeName(home) + "/installed/applications/cafe.desktop"),
                                       QByteArray(QFile::encodeName(home) + "/Desktop/" + name)}) {
            std::FILE* const file = std::fopen(path.constData(), "w");
            QVERIFY(file);
            std::fputs("[Desktop Entry]\nType=Application\nName=Cafe\nExec=no-such-cafe\n", file);
            QCOMPARE(std::fclose(file), 0);
        }
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kActionsQml, QUrl(QStringLiteral("qrc:/test_apps.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("appIds").toString(), QStringLiteral("cafe.desktop"), 30000);
        QVariant id;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "takeApp", Q_RETURN_ARG(QVariant, id),
                                          Q_ARG(QVariant, QStringLiteral("cafe.desktop"))));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 1, 30000);
        const auto last = root->property("last").value<FileActionResult>();
        QVERIFY2(last.error == FileActionError::NoError, qPrintable(last.reason));
        QCOMPARE(last.fileNames, QByteArrayList{name});
        QTRY_COMPARE_WITH_TIMEOUT(root->property("appIds").toString(), QString(), 30000);
    }

    void wrongIdFromQml()
    {
        registerQmlTypes();
        QFile file(QDir::homePath() + QLatin1String("/Desktop/seen"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("text") == 4);
        file.close();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kActionsQml, QUrl(QStringLiteral("qrc:/test_ids.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto* const files = root->property("files").value<DesktopFolderModel*>();
        QTRY_VERIFY_WITH_TIMEOUT(files->rowOf("seen") >= 0, 30000);
        QVariant started;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "renameWrongly", Q_RETURN_ARG(QVariant, started),
                                          Q_ARG(QVariant, QStringLiteral("seen"))));
        QVERIFY(started.toInt() > 0);
        // The four calls with no id at all never start.
        QVERIFY(root->property("threw").toInt() >= 4 * 15);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), started.toInt(), 30000);
        QCOMPARE(root->property("refused").toInt(), started.toInt());
        QVERIFY(file.remove());
    }

    /// It starts no program: "none" is no action of the app. SystemCalls also
    /// refuses the start of each program.
    void copyFromQml()
    {
        registerQmlTypes();
        const QString desktop = QDir::homePath() + QLatin1String("/Desktop");
        const QString other = QDir::homePath() + QLatin1String("/other");
        QVERIFY(QDir().mkpath(other));
        for (const QString& folder : {desktop, other}) {
            QFile file(folder + QLatin1String("/copied"));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write("text") == 4);
        }
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kCopyQml, QUrl(QStringLiteral("qrc:/test_copy.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QVariant id;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "copy", Q_RETURN_ARG(QVariant, id), Q_ARG(QVariant, desktop),
                                          Q_ARG(QVariant, QString(other + QLatin1String("/copied")))));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toString(), QStringLiteral("true|true|1|0"), 30000);
        QVERIFY2(root->property("asked").toString().startsWith(QLatin1String("copied|0|Desktop|4|true|")),
                 qPrintable(root->property("asked").toString()));
        QCOMPARE(root->property("bytes").toInt(), 4);
        QVERIFY(QFile::remove(desktop + QLatin1String("/copied"))
                && QFile::remove(desktop + QLatin1String("/copied 2")));
    }

    void moveFromQml()
    {
        registerQmlTypes();
        const QString desktop = QDir::homePath() + QLatin1String("/Desktop");
        const QString other = QDir::homePath() + QLatin1String("/other");
        const QString trash = QFile::decodeName(qgetenv("XDG_DATA_HOME")) + QLatin1String("/Trash");
        QVERIFY(trash.startsWith(QDir::homePath()));
        // No trash can be there at first.
        const QString aside = trash + QLatin1String(".aside");
        const bool hadTrash = QFile::rename(trash, aside);
        const auto restore = qScopeGuard([&] {
            QDir(trash).removeRecursively();
            QFile::remove(trash);
            if (hadTrash) {
                QFile::rename(aside, trash);
            }
        });
        const auto write = [](const QString& path, const QByteArray& text) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
        };
        const auto read = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        QVERIFY(QDir().mkpath(other) && QDir().mkpath(QFileInfo(trash).path()) && write(trash, "no folder"));
        QVERIFY(write(desktop + QLatin1String("/moved"), "old") && write(other + QLatin1String("/moved"), "new one"));
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kMoveQml, QUrl(QStringLiteral("qrc:/test_move.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        const auto move = [&] {
            QVariant id;
            return root->setProperty("ended", QString())
                && QMetaObject::invokeMethod(root.get(), "move", Q_RETURN_ARG(QVariant, id), Q_ARG(QVariant, desktop),
                                             Q_ARG(QVariant, QString(other + QLatin1String("/moved"))));
        };
        QVERIFY(move());
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toString(), QStringLiteral("true|true|0|1"), 30000);
        QCOMPARE(root->property("asked").toString(), QStringLiteral("moved|3|false"));
        QCOMPARE(read(desktop + QLatin1String("/moved")), QByteArray("old"));
        QCOMPARE(read(other + QLatin1String("/moved")), QByteArray("new one"));
        QVERIFY(QFile::remove(trash));
        QVERIFY(move());
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toString(), QStringLiteral("true|true|1|0"), 30000);
        QCOMPARE(root->property("asked").toString(), QStringLiteral("moved|3|true"));
        QCOMPARE(read(trash + QLatin1String("/files/moved")), QByteArray("old"));
        QCOMPARE(read(desktop + QLatin1String("/moved")), QByteArray("new one"));
        QVERIFY(!QFile::exists(other + QLatin1String("/moved")));
        QVERIFY(QFile::remove(desktop + QLatin1String("/moved")));
    }

    void clipboardFromQml()
    {
        registerQmlTypes();
        const QString desktop = QDir::homePath() + QLatin1String("/Desktop");
        QVERIFY(QDir(desktop).mkdir(QStringLiteral("folder")));
        QFile file(desktop + QLatin1String("/cut"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kClipboardQml, QUrl(QStringLiteral("qrc:/test_clipboard.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->property("actions").value<FileActions*>()->setFolder(desktop);
        QVariant value;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "state", Q_RETURN_ARG(QVariant, value)));
        QCOMPARE(value.toString(), QStringLiteral("false|0|0"));
        QVERIFY(QMetaObject::invokeMethod(root.get(), "cut", Q_RETURN_ARG(QVariant, value),
                                          Q_ARG(QVariant, QStringLiteral("cut")),
                                          Q_ARG(QVariant, FileIds::idAt(QFile::encodeName(file.fileName())))));
        QVERIFY(value.toBool());
        // The bytes went through JavaScript.
        QCOMPARE(root->property("formats").toInt(), 4);
        QVERIFY(QMetaObject::invokeMethod(root.get(), "state", Q_RETURN_ARG(QVariant, value)));
        QCOMPARE(value.toString(), QStringLiteral("true|1|1"));
        QVERIFY(QMetaObject::invokeMethod(root.get(), "paste", Q_RETURN_ARG(QVariant, value),
                                          Q_ARG(QVariant, QStringLiteral("folder")),
                                          Q_ARG(QVariant, FileIds::idAt(QFile::encodeName(desktop) + "/folder"))));
        QCOMPARE(value.toString(), QStringLiteral("true|true|true"));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toString(), QStringLiteral("true|true|1"), 30000);
        QVERIFY(QFile::exists(desktop + QLatin1String("/folder/cut")) && !file.exists());
        QVERIFY(QDir(desktop + QLatin1String("/folder")).removeRecursively());
    }

    void appLinksFromQml()
    {
        registerQmlTypes();
        // Only here, because the other tests need the MIME types of the system.
        const auto restore =
            qScopeGuard([path = qgetenv("PATH"), terminal = qgetenv("TERMINAL"), data = qgetenv("XDG_DATA_DIRS"),
                         hasData = qEnvironmentVariableIsSet("XDG_DATA_DIRS")] {
                qputenv("PATH", path);
                qputenv("TERMINAL", terminal);
                hasData ? qputenv("XDG_DATA_DIRS", data) : qunsetenv("XDG_DATA_DIRS");
            });
        const QByteArray home = QFile::encodeName(QDir::homePath());
        qputenv("PATH", QByteArray(home + "/bin"));
        qputenv("TERMINAL", "");
        qputenv("XDG_DATA_DIRS", QByteArray(home + "/system"));
        QFile file(QDir::homePath() + QLatin1String("/Desktop/app.desktop"));
        const QByteArray program = QFile::encodeName(QCoreApplication::applicationFilePath());
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[Desktop Entry]\nType=Application\nName=App\nExec=\"" + program
                   + "\" -help\nActions=new;\n[Desktop Action new]\nName=New\nExec=\"" + program + "\" -help\n");
        file.close();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kAppLinksQml, QUrl(QStringLiteral("qrc:/test_applinks.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->property("links").value<AppLinks*>()->setApprovalStore(QDir::homePath() + QLatin1String("/allowed.json"));
        const auto call = [&root](const char* function, const QVariant& argument = {}) {
            QVariant result;
            const bool ok = argument.isValid()
                ? QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result),
                                            Q_ARG(QVariant, argument))
                : QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result));
            return ok ? result : QVariant(QStringLiteral("no call"));
        };
        const QString name = QStringLiteral("app.desktop");
        QCOMPARE(call("ask", name).toInt(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 1, 30000);
        QCOMPARE(call("describe").toString(), QStringLiteral("true|true|false|App|2|1|new|New|true"));
        call("answer");
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 2, 30000);
        QVERIFY(call("isAllowed").toBool());
        call("start", name);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 3, 30000);
        QVERIFY(call("hasUnknownAction").toBool());
    }

    /// SystemCalls refuses the start of the program.
    void openerFromQml()
    {
        registerQmlTypes();
        const QString desktop = QDir::homePath() + QLatin1String("/Desktop/");
        const QString apps = QDir::homePath() + QLatin1String("/.local/share/applications/");
        QVERIFY(QDir().mkpath(apps));
        QFile file(apps + QLatin1String("viewer.desktop"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[Desktop Entry]\nType=Application\nName=A viewer\nExec=\""
                   + QFile::encodeName(QCoreApplication::applicationFilePath()) + "\" -help %f\n");
        file.close();
        QFile picture(desktop + QLatin1String("picture.x-no-such-type"));
        QVERIFY(picture.open(QIODevice::WriteOnly));
        picture.write(QByteArray(16, '\0'));
        picture.close();
        // No other app of this computer is in the list.
        const auto restore =
            qScopeGuard([data = qgetenv("XDG_DATA_DIRS"), hasData = qEnvironmentVariableIsSet("XDG_DATA_DIRS")] {
                hasData ? qputenv("XDG_DATA_DIRS", data) : qunsetenv("XDG_DATA_DIRS");
            });
        qputenv("XDG_DATA_DIRS", QFile::encodeName(QDir::homePath() + QLatin1String("/system")));

        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(kOpenerQml, QUrl(QStringLiteral("qrc:/test_opener.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        root->property("opener").value<FileOpener*>()->setFolder(QDir::homePath() + QLatin1String("/Desktop"));
        const auto call = [&root](const char* function, const QVariant& argument = {}) {
            QVariant result;
            const bool ok = argument.isValid()
                ? QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result),
                                            Q_ARG(QVariant, argument))
                : QMetaObject::invokeMethod(root.get(), function, Q_RETURN_ARG(QVariant, result));
            return ok ? result : QVariant(QStringLiteral("no call"));
        };
        const QString name = QStringLiteral("picture.x-no-such-type");
        call("list", name);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 1, 30000);
        QCOMPARE(call("describe").toString(),
                 QStringLiteral("true|true|application/octet-stream|0|viewer.desktop|A viewer|false"));
        call("setDefault");
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 2, 30000);
        QVERIFY(call("isSet").toBool());
        call("open", name);
        QTRY_COMPARE_WITH_TIMEOUT(root->property("ended").toInt(), 3, 30000);
        QVERIFY(call("isNotStarted").toBool());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    QCoreApplication app(argc, argv);
    QmlFacadeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_qmlfacade.moc"
