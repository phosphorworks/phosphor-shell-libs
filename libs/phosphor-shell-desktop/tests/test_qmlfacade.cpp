// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "testhome.h"

#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>

/// The module as QML uses it, with names as text and as bytes.
class TestQmlFacade : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aViewShowsTheIcons()
    {
        const TestHome home;
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import QtQml.Models
            import Phosphor.Desktop

            QtObject {
                id: root
                property string file
                property var seen: ({})
                readonly property MonitorIconsModel icons: places.iconsOn("DP-1")
                property ListModel files: ListModel {
                    ListElement { name: "a"; label: "File A" }
                    ListElement { name: "b"; label: "File B" }
                }
                property DesktopPlaces places: DesktopPlaces {
                    source: root.files
                    stateFile: root.file
                    monitors: [{ identity: "ACME", name: "DP-1", columns: 9, rows: 6, primary: true }]
                }
                property Instantiator view: Instantiator {
                    model: root.icons
                    delegate: QtObject {
                        required property var placeName
                        required property real column
                        required property real row
                        required property string label
                        readonly property string text: label + " " + column + "," + row
                        onTextChanged: root.seen[label] = text
                        Component.onCompleted: root.seen[label] = text
                    }
                }
                function moveSecond() : bool {
                    return places.move([view.objectAt(1).placeName], "DP-1", 7, 5);
                }
                function moveFirst() : bool {
                    return places.move(["a"], "DP-1", 6, 5);
                }
            }
        )",
                          QUrl());
        const std::unique_ptr<QObject> root(
            component.createWithInitialProperties({{QStringLiteral("file"), home.path(QStringLiteral("p.json"))}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        const auto seen = [&root](const char* label) {
            return root->property("seen").toMap().value(QLatin1String(label)).toString();
        };
        QTRY_COMPARE(seen("File A"), QStringLiteral("File A 0,0"));
        QCOMPARE(seen("File B"), QStringLiteral("File B 0,1"));
        bool isMoved = false;
        QVERIFY(QMetaObject::invokeMethod(root.get(), "moveSecond", Q_RETURN_ARG(bool, isMoved)));
        QVERIFY(isMoved);
        QCOMPARE(seen("File B"), QStringLiteral("File B 7,5"));
        QVERIFY(QMetaObject::invokeMethod(root.get(), "moveFirst", Q_RETURN_ARG(bool, isMoved)));
        QVERIFY(isMoved);
        QCOMPARE(seen("File A"), QStringLiteral("File A 6,5"));
    }

    void theSizeOfAPicture()
    {
        const TestHome home;
        QImage image(31, 17, QImage::Format_RGB32);
        image.fill(Qt::red);
        const QString path = home.path(QStringLiteral("a.png"));
        QVERIFY(image.save(path));
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import Phosphor.Desktop

            PictureSize {
                required property string path
                property int lastId
                property string seen
                onSized: (id, width, height) => seen += (id === lastId) + " " + width + "x" + height
                Component.onCompleted: lastId = read(path)
            }
        )",
                          QUrl());
        const std::unique_ptr<QObject> root(component.createWithInitialProperties({{QStringLiteral("path"), path}}));
        QVERIFY2(root, qPrintable(component.errorString()));
        QTRY_COMPARE_WITH_TIMEOUT(root->property("seen").toString(), QStringLiteral("true 31x17"), 30000);
    }
};

QTEST_MAIN(TestQmlFacade)
#include "test_qmlfacade.moc"
