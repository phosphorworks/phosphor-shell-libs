// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A QML engine imports the module, makes the model and the actions, and reads
// their enums.

#include "filetestguard.h"

#include <PhosphorServiceFiles/PhosphorServiceFiles.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

#include <cstdio>
#include <memory>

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
            if (result.action === Files.ListTrash) {
                root.listCount = result.count;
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
        }
    }
    function make() { return actions.makeTextFile("New text file.txt"); }
    function rowOfLast() { return files.rowOf(last.fileName); }
    function renameRow(row, name) { return actions.rename(rows.objectAt(row).fileName, name); }
    function renameTo(old, name) { return actions.rename(old, name); }
    property TrashState trash: TrashState {}
    readonly property int trashCount: trash.count
    readonly property bool trashIsEmpty: trash.isEmpty
    function trashRowAndText(row, name) { return actions.moveToTrash([rows.objectAt(row).fileName, name]); }
    property int listCount: -1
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
        QTRY_VERIFY_WITH_TIMEOUT(root->property("trashIsEmpty").toBool(), 30000);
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
