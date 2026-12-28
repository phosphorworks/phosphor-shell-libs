// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// A QML engine imports the module, makes the model and reads its enums.

#include "filetestguard.h"

#include <PhosphorServiceFiles/PhosphorServiceFiles.h>

#include <QCoreApplication>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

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
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    QCoreApplication app(argc, argv);
    QmlFacadeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_qmlfacade.moc"
