// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// LookImage shows its picture with each renderer, and cuts it to the full
// radius with a smooth edge. The software renderer has no effects, so the check
// of the edge runs with a GPU API only, for example OpenGL in Xvfb.

#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <memory>

namespace {
constexpr int Margin = 20;
constexpr int Radius = 20;

const QByteArray scene = R"QML(
import QtQuick
import Phosphor.Picker

Window {
    property alias path: look.path

    width: 200
    height: 120
    color: "white"

    LookImage {
        id: look

        x: 20
        y: 20
        width: 160
        height: 80
        radius: 20
        color: "white"
        fallback: Rectangle {
            color: "red"
        }
    }
}
)QML";

// The part of the pixel at (x, y) from the top left corner that is inside the
// rounded corner.
qreal coverage(int x, int y)
{
    constexpr int Steps = 8;
    int inside = 0;
    for (int i = 0; i < Steps; ++i) {
        for (int j = 0; j < Steps; ++j) {
            const qreal dx = Radius - (x + (i + 0.5) / Steps);
            const qreal dy = Radius - (y + (j + 0.5) / Steps);
            inside += std::hypot(dx, dy) <= Radius ? 1 : 0;
        }
    }
    return qreal(inside) / (Steps * Steps);
}

// How much of the red picture a pixel has, on the white ground.
qreal ink(const QImage& shot, int x, int y)
{
    return 1 - shot.pixelColor(x, y).greenF();
}
} // namespace

class TestLookImage : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void cornersHaveTheFullRadiusAndASmoothEdge_data()
    {
        QTest::addColumn<bool>("file");
        QTest::newRow("picture") << true;
        QTest::newRow("fallback") << false;
    }

    void cornersHaveTheFullRadiusAndASmoothEdge()
    {
        QFETCH(bool, file);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("red.png"));
        QImage red(320, 160, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(path));

        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(scene, QUrl(QStringLiteral("scene.qml")));
        const std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        QVERIFY(window);
        if (file) {
            window->setProperty("path", path);
        }
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QImage shot;
        QTRY_VERIFY((shot = window->grabWindow(), !shot.isNull() && ink(shot, 100, 60) > 0.9));
        if (window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
            QSKIP("The software renderer has no effects.");
        }
        if (shot.width() != window->width()) {
            QSKIP("The check reads the pixels at a scale of 1.");
        }

        // Each pixel of the edge has the part of the picture that the corner
        // covers. The outline of LookImage adds a little.
        int count = 0;
        qreal error = 0;
        for (int y = 0; y < Radius; ++y) {
            for (int x = 0; x < Radius; ++x) {
                const qreal inside = coverage(x, y);
                if (inside > 0 && inside < 1) {
                    ++count;
                    error += std::abs(ink(shot, Margin + x, Margin + y) - inside);
                }
            }
        }
        QVERIFY(count > 0);
        qInfo("mean error of an edge pixel: %.3f", error / count);
        QVERIFY2(error / count < 0.1, "the edge of the corner is not smooth or not at the radius");
    }
};

QTEST_MAIN(TestLookImage)
#include "test_lookimage.moc"
