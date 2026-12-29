// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PopupWindow.h>
#include "popupwindow_p.h"

#include <QPointingDevice>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

#include <memory>
#include <private/qwayland-xdg-shell.h>
#include <private/qwindow_p.h>
#include <qpa/qwindowsysteminterface_p.h>
#include <qpa/qwindowsysteminterface.h>

using PhosphorShell::PopupWindow;

namespace {

/// A window that counts the presses it gets, with a popup beside its anchor.
class PressedWindow : public QQuickWindow
{
public:
    int presses = 0;
    int touchEnds = 0;
    int releases = 0;

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        ++presses;
        QQuickWindow::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        ++releases;
        QQuickWindow::mouseReleaseEvent(event);
    }
    void touchEvent(QTouchEvent* event) override
    {
        presses += event->isBeginEvent() ? 1 : 0;
        touchEnds += event->isEndEvent() ? 1 : 0;
        QQuickWindow::touchEvent(event);
    }
};

struct TouchItem : QQuickItem
{
    explicit TouchItem(QQuickItem* parent)
        : QQuickItem(parent)
    {
        setAcceptTouchEvents(true);
        setSize({100, 100});
    }
    int ends = 0;
    int cancels = 0;

    void touchEvent(QTouchEvent* event) override
    {
        ends += event->isEndEvent() ? 1 : 0;
        cancels += event->type() == QEvent::TouchCancel ? 1 : 0;
    }
};

struct Scene
{
    Scene()
        : anchor(new QQuickItem(window.contentItem()))
        , popup(new PopupWindow(window.contentItem()))
    {
        window.resize(400, 300);
        anchor->setSize({20, 10});
        anchor->setPosition({30, 40});
        popup->setAnchor(anchor);
        popup->setPopupWidth(100);
        popup->setPopupHeight(100);
        popup->setGap(0);
        window.show();
        window.requestActivate();
    }

    static QWindow* windowOver(const QWindow* parent)
    {
        for (QWindow* const window : QGuiApplication::allWindows()) {
            if (window->transientParent() == parent && window->isVisible()) {
                return window;
            }
        }
        return nullptr;
    }

    [[nodiscard]] QRect anchorRect() const
    {
        return windowOver(&window)->property("_q_waylandPopupAnchorRect").toRect();
    }

    PressedWindow window;
    QQuickItem* anchor;
    PopupWindow* popup;
};

} // namespace

class TestPopupWindow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void xdgWmBaseTargetVersionClampsToInterfaceAndMaxV7()
    {
        using PhosphorShell::detail::kMaxXdgWmBaseVersion;
        using PhosphorShell::detail::negotiatedXdgWmBaseVersion;

        QCOMPARE(kMaxXdgWmBaseVersion, 7);
        QCOMPARE(negotiatedXdgWmBaseVersion(3), 3);
        QCOMPARE(negotiatedXdgWmBaseVersion(6), 6);
        QCOMPARE(negotiatedXdgWmBaseVersion(7), 7);
        QCOMPARE(negotiatedXdgWmBaseVersion(9), 7);
        QCOMPARE(negotiatedXdgWmBaseVersion(0), 7);

        const wl_interface* iface = QtWayland::xdg_wm_base::interface();
        QVERIFY(iface != nullptr);
        QVERIFY(iface->version >= 6);
        const int target = negotiatedXdgWmBaseVersion(iface->version);
        QVERIFY(target >= 6);
        QVERIFY(target <= kMaxXdgWmBaseVersion);
        QVERIFY(target <= iface->version);
    }

    void popupWindowInertOnOffscreen()
    {
        PhosphorShell::PopupWindow popup;
        QCOMPARE(popup.isPopupVisible(), false);
        QCOMPARE(popup.popupWidth(), 200);
        QCOMPARE(popup.popupHeight(), 200);
        popup.setPopupWidth(0);
        QCOMPARE(popup.popupWidth(), 1);
        popup.setPopupHeight(-5);
        QCOMPARE(popup.popupHeight(), 1);
    }

    /// The values are the ones of the protocol.
    void eachSideHasItsProtocolValue()
    {
        using Positioner = QtWayland::xdg_positioner;
        using PhosphorShell::detail::xdgSide;
        QCOMPARE(xdgSide({}), std::uint32_t(Positioner::anchor_none));
        QCOMPARE(xdgSide(Qt::TopEdge), std::uint32_t(Positioner::anchor_top));
        QCOMPARE(xdgSide(Qt::BottomEdge), std::uint32_t(Positioner::anchor_bottom));
        QCOMPARE(xdgSide(Qt::LeftEdge), std::uint32_t(Positioner::anchor_left));
        QCOMPARE(xdgSide(Qt::RightEdge), std::uint32_t(Positioner::anchor_right));
        QCOMPARE(xdgSide(Qt::TopEdge | Qt::LeftEdge), std::uint32_t(Positioner::anchor_top_left));
        QCOMPARE(xdgSide(Qt::BottomEdge | Qt::LeftEdge), std::uint32_t(Positioner::anchor_bottom_left));
        QCOMPARE(xdgSide(Qt::TopEdge | Qt::RightEdge), std::uint32_t(Positioner::anchor_top_right));
        QCOMPARE(xdgSide(Qt::BottomEdge | Qt::RightEdge), std::uint32_t(Positioner::anchor_bottom_right));
        QCOMPARE(std::uint32_t(Positioner::gravity_bottom_right), std::uint32_t(Positioner::anchor_bottom_right));
        QCOMPARE(std::uint32_t(Positioner::gravity_top_left), std::uint32_t(Positioner::anchor_top_left));
    }

    void theAlignmentSelectsTheCorner_data()
    {
        QTest::addColumn<PopupWindow::PopupEdge>("edge");
        QTest::addColumn<PopupWindow::PopupAlignment>("alignment");
        QTest::addColumn<Qt::Edges>("side");
        QTest::addColumn<Qt::Edges>("growth");
        const auto center = PopupWindow::AlignCenter;
        const auto start = PopupWindow::AlignStart;
        const Qt::Edges top = Qt::TopEdge;
        const Qt::Edges bottom = Qt::BottomEdge;
        const Qt::Edges left = Qt::LeftEdge;
        const Qt::Edges right = Qt::RightEdge;
        QTest::newRow("below") << PopupWindow::Below << center << bottom << bottom;
        QTest::newRow("right") << PopupWindow::RightOf << center << right << right;
        QTest::newRow("below, start") << PopupWindow::Below << start << (bottom | left) << (bottom | right);
        QTest::newRow("above, start") << PopupWindow::Above << start << (top | left) << (top | right);
        QTest::newRow("left, start") << PopupWindow::LeftOf << start << (top | left) << (bottom | left);
        QTest::newRow("right, start") << PopupWindow::RightOf << start << (top | right) << (bottom | right);
    }

    void theAlignmentSelectsTheCorner()
    {
        QFETCH(PopupWindow::PopupEdge, edge);
        QFETCH(PopupWindow::PopupAlignment, alignment);
        QFETCH(Qt::Edges, side);
        QFETCH(Qt::Edges, growth);
        Scene s;
        s.popup->setPopupEdge(edge);
        s.popup->setPopupAlignment(alignment);
        s.popup->setPopupVisible(true);
        const QWindow* const window = Scene::windowOver(&s.window);
        QVERIFY(window);
        QCOMPARE(window->property("_q_waylandPopupAnchor").toUInt(), side.toInt());
        QCOMPARE(window->property("_q_waylandPopupGravity").toUInt(), growth.toInt());
    }

    /// Several changes move the popup once, and it stays open.
    void thePopupFollowsItsAnchor()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        QCOMPARE(s.anchorRect(), QRect(30, 40, 20, 10));
        const QSignalSpy visible(s.popup, &PopupWindow::popupVisibleChanged);
        const QSignalSpy shown(Scene::windowOver(&s.window), &QWindow::visibleChanged);
        s.anchor->setPosition({50, 60});
        s.anchor->setWidth(5);
        s.popup->setPopupHeight(120);
        QCoreApplication::processEvents();
        QCOMPARE(s.anchorRect(), QRect(50, 60, 5, 10));
        QCOMPARE(Scene::windowOver(&s.window)->size(), QSize(100, 120));
        // Offscreen, the window hides and shows again.
        QCOMPARE(shown.size(), 2);
        QVERIFY(s.popup->isPopupVisible());
        QCOMPARE(visible.size(), 0);
    }

    /// The compositor sends xdg_popup.popup_done, and Qt closes the window.
    void aWindowThatClosesByItselfIsTold()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        const QSignalSpy visible(s.popup, &PopupWindow::popupVisibleChanged);
        QVERIFY(Scene::windowOver(&s.window)->close());
        QVERIFY(!s.popup->isPopupVisible());
        QTRY_COMPARE(visible.size(), 1);
        s.popup->setPopupVisible(true);
        QVERIFY(Scene::windowOver(&s.window));

        // Before the signal came, the popup can open again.
        QVERIFY(Scene::windowOver(&s.window)->close());
        s.popup->setPopupVisible(true);
        QCoreApplication::processEvents();
        QVERIFY(s.popup->isPopupVisible());
        QCOMPARE(visible.size(), 3);
    }

    /// A handler of the signal opens the popup again.
    void aPopupOpensAgainAfterItClosedByItself()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        int closed = 0;
        connect(s.popup, &PopupWindow::popupVisibleChanged, s.anchor, [popup = s.popup, &closed] {
            if (!popup->isPopupVisible() && ++closed == 1) {
                popup->setPopupVisible(true);
            }
        });
        QVERIFY(window->close());
        QTRY_COMPARE(closed, 1);
        QVERIFY(s.popup->isPopupVisible());
        QVERIFY(window->isVisible());
        QVERIFY(window->handle());
    }

    /// A popup above another one goes with it, and its signal opens the lower one again.
    void theLowerPopupOpensAgainFromTheSignalOfTheUpperOne()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        auto* const below = qobject_cast<QQuickWindow*>(Scene::windowOver(&s.window));
        auto* const opener = new QQuickItem(below->contentItem());
        opener->setSize({10, 10});
        PopupWindow above;
        above.setAnchor(opener);
        above.setPopupVisible(true);
        const QSignalSpy told(&above, &PopupWindow::popupVisibleChanged);
        connect(&above, &PopupWindow::popupVisibleChanged, s.popup, [popup = s.popup] {
            popup->setPopupVisible(true);
        });
        QVERIFY(below->close());
        QVERIFY(!above.isPopupVisible());
        QVERIFY(!Scene::windowOver(below));
        QTRY_COMPARE(told.size(), 1);
        QVERIFY(s.popup->isPopupVisible());
        QVERIFY(below->isVisible());
        QVERIFY(below->handle());
    }

    /// A handler in the content closes the popup while its window shows. The window below keeps its presses.
    void aPopupThatClosesWhileItShowsIsGone()
    {
        Scene s;
        s.popup->setAutoDismiss(true);
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        s.popup->setPopupVisible(false);
        connect(window, &QWindow::visibleChanged, s.popup, [popup = s.popup](bool visible) {
            if (visible) {
                popup->close();
            }
        });
        s.popup->setPopupVisible(true);
        QVERIFY(!s.popup->isPopupVisible());
        QVERIFY(!window->isVisible());
        QVERIFY(!window->handle());
        QTest::mouseClick(&s.window, Qt::LeftButton, {}, {350, 250});
        QCOMPARE(s.window.presses, 1);
    }

    /// Offscreen, the popup moves when its window hides and shows again. A handler can close it meanwhile.
    void aPopupThatClosesWhileItMovesStaysClosed()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        const auto closing = connect(window, &QWindow::visibleChanged, s.popup, [popup = s.popup](bool visible) {
            if (!visible) {
                popup->close();
            }
        });
        const QSignalSpy told(s.popup, &PopupWindow::popupVisibleChanged);
        s.anchor->setX(60);
        QCoreApplication::processEvents();
        QVERIFY(!s.popup->isPopupVisible());
        QVERIFY(!window->isVisible());
        QCOMPARE(told.size(), 1);
        disconnect(closing);

        // The same while the window shows again.
        s.popup->setPopupVisible(true);
        const auto closingLater = connect(window, &QWindow::visibleChanged, s.popup, [popup = s.popup](bool visible) {
            if (visible) {
                popup->close();
            }
        });
        s.anchor->setX(70);
        QCoreApplication::processEvents();
        QVERIFY(!s.popup->isPopupVisible());
        QCOMPARE(told.size(), 3);
        disconnect(closingLater);

        // An anchor that leaves the window closes the popup too.
        s.popup->setPopupVisible(true);
        s.anchor->setX(5000);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("anchor item is off-surface")));
        QCoreApplication::processEvents();
        QVERIFY(!s.popup->isPopupVisible());
        QCOMPARE(told.size(), 5);
    }

    void anotherAnchorTakesThePlaceOfTheFirst()
    {
        Scene s;
        s.popup->setPopupVisible(true);
        auto* const second = new QQuickItem(s.window.contentItem());
        second->setSize({20, 10});
        second->setPosition({100, 100});
        s.popup->setAnchor(second);
        QCoreApplication::processEvents();
        QCOMPARE(s.anchorRect(), QRect(100, 100, 20, 10));
        const QSignalSpy shown(Scene::windowOver(&s.window), &QWindow::visibleChanged);
        s.anchor->setX(70);
        QCoreApplication::processEvents();
        QCOMPARE(shown.size(), 0);
        delete second;
        QVERIFY(!s.popup->isPopupVisible());

        // An anchor that goes away before the popup moved to it.
        s.popup->setAnchor(s.anchor);
        s.popup->setPopupVisible(true);
        auto* const third = new QQuickItem(s.window.contentItem());
        third->setSize({20, 10});
        s.popup->setAnchor(third);
        delete third;
        QVERIFY(!s.popup->isPopupVisible());
    }

    void thePopupStaysWithTheWindowOfItsAnchor()
    {
        Scene s;
        QQuickWindow other;
        other.resize(200, 200);
        other.show();
        auto* const there = new QQuickItem(other.contentItem());
        there->setSize({10, 10});
        s.popup->setPopupVisible(true);
        s.popup->setAnchor(there);
        QVERIFY(!s.popup->isPopupVisible());

        s.popup->setAnchor(s.anchor);
        s.popup->setPopupVisible(true);
        s.anchor->setParentItem(other.contentItem());
        QVERIFY(!s.popup->isPopupVisible());
    }

    void thePopupGoesWithItsAnchor()
    {
        {
            Scene s;
            s.popup->setPopupVisible(true);
            s.window.hide();
            QVERIFY(!s.popup->isPopupVisible());
        }
        {
            Scene s;
            s.popup->setPopupVisible(true);
            delete s.anchor;
            QVERIFY(!s.popup->isPopupVisible());
        }
        {
            // The popup outlives the window of a monitor that went away.
            auto monitor = std::make_unique<QQuickWindow>();
            monitor->resize(200, 200);
            auto* const anchor = new QQuickItem(monitor->contentItem());
            anchor->setSize({10, 10});
            PopupWindow popup;
            popup.setAnchor(anchor);
            monitor->show();
            popup.setPopupVisible(true);
            QVERIFY(popup.isPopupVisible());
            monitor.reset();
            QVERIFY(!popup.isPopupVisible());
        }
    }

    void aPressOutsideClosesOnlyWithAutoDismiss()
    {
        Scene s;
        const QPoint outside(350, 250);
        s.popup->setPopupVisible(true);
        QTest::mouseClick(&s.window, Qt::LeftButton, {}, outside);
        QVERIFY(s.popup->isPopupVisible());
        QCOMPARE(s.window.presses, 1);

        // A left press only closes the popup.
        s.popup->setAutoDismiss(true);
        QTest::mouseClick(&s.window, Qt::LeftButton, {}, outside);
        QVERIFY(!s.popup->isPopupVisible());
        QCOMPARE(s.window.presses, 1);
        QTest::mouseClick(&s.window, Qt::LeftButton, {}, outside);
        QCOMPARE(s.window.presses, 2);

        // A right press goes to the window too.
        s.popup->setPopupVisible(true);
        QTest::mouseClick(&s.window, Qt::RightButton, {}, outside);
        QVERIFY(!s.popup->isPopupVisible());
        QCOMPARE(s.window.presses, 3);

        // A finger.
        const std::unique_ptr<QPointingDevice> screen(QTest::createTouchDevice());
        s.popup->setPopupVisible(true);
        QTest::touchEvent(&s.window, screen.get()).press(1, outside);
        QVERIFY(!s.popup->isPopupVisible());
        QTest::touchEvent(&s.window, screen.get()).release(1, outside);
        QCOMPARE(s.window.presses, 3);
    }

    void aPopupOnThePopupIsInside()
    {
        Scene s;
        s.popup->setAutoDismiss(true);
        s.popup->setPopupVisible(true);
        QWindow* const below = Scene::windowOver(&s.window);
        auto* const holder = qobject_cast<QQuickWindow*>(below);
        QQuickItem opener(holder->contentItem());
        opener.setSize({10, 10});
        PopupWindow above;
        above.setAnchor(&opener);
        above.setPopupVisible(true);
        QWindow* const top = Scene::windowOver(below);
        QVERIFY(top);
        QTRY_VERIFY(below->isExposed() && top->isExposed());
        QTest::mouseClick(top, Qt::LeftButton, {}, {5, 5});
        QTest::mouseClick(below, Qt::LeftButton, {}, {90, 90});
        QVERIFY(s.popup->isPopupVisible());
        QVERIFY(above.isPopupVisible());
        QTest::mouseClick(&s.window, Qt::LeftButton, {}, {350, 250});
        QVERIFY(!s.popup->isPopupVisible());
        QVERIFY(!above.isPopupVisible());
    }

    /// The compositor does not have to give the popup the keyboard, so its root item has the focus before that.
    void theRootItemOfThePopupHasTheFocusBeforeItShows()
    {
        Scene s;
        auto* const content = s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent"));
        QObject context;
        bool hadFocus = false;
        connect(content, &QQuickItem::windowChanged, &context, [&context, &hadFocus](QQuickWindow* window) {
            connect(window, &QWindow::visibleChanged, &context, [window, &hadFocus] {
                hadFocus = window->contentItem()->hasFocus();
            });
        });
        s.popup->setPopupVisible(true);
        QVERIFY(hadFocus);
    }

    /// The window below keeps the keyboard, and the item in the popup gets the keys, also after it shows again.
    void thePopupGetsTheKeys()
    {
        struct KeyItem : QQuickItem
        {
            using QQuickItem::QQuickItem;
            int keys = 0;

            void keyPressEvent(QKeyEvent*) override
            {
                ++keys;
            }
        };
        Scene s;
        auto* const item = new KeyItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
        for (int keys = 1; keys <= 2; ++keys) {
            s.popup->setPopupVisible(true);
            item->forceActiveFocus();
            s.window.requestActivate();
            QCoreApplication::processEvents();
            QCOMPARE(QGuiApplication::focusWindow(), &s.window);
            QTest::keyClick(&s.window, Qt::Key_Down);
            QCOMPARE(item->keys, keys);
            s.popup->setPopupVisible(false);
        }
    }

    /// Qt gives the rest of a press to the popup first. An item in the window below has that press.
    void aPressFromBeforeThePopupStaysInItsWindow()
    {
        struct DragItem : QQuickItem
        {
            explicit DragItem(QQuickItem* parent)
                : QQuickItem(parent)
            {
                setAcceptedMouseButtons(Qt::LeftButton);
                setSize({400, 300});
            }
            QPointF at;

            void mousePressEvent(QMouseEvent*) override
            {
            }
            void mouseMoveEvent(QMouseEvent* event) override
            {
                at = event->position();
            }
        };
        Scene s;
        auto* const item = new DragItem(s.window.contentItem());
        s.popup->setAutoDismiss(true);
        QTest::mousePress(&s.window, Qt::LeftButton, {}, {200, 200});
        s.popup->setPopupVisible(true);
        Scene::windowOver(&s.window)->setPosition(s.window.position() + QPoint(30, 50));
        QTest::mouseMove(&s.window, {210, 220});
        QCOMPARE(item->at, QPointF(210, 220));
        QVERIFY(s.popup->isPopupVisible());
        QTest::mouseRelease(&s.window, Qt::LeftButton, {}, {210, 220});
    }

    /// A change of the anchor or of autoDismiss during a press does not take the release away.
    void aPressInThePopupKeepsItsRelease()
    {
        struct PressItem : QQuickItem
        {
            explicit PressItem(QQuickItem* parent)
                : QQuickItem(parent)
            {
                setAcceptedMouseButtons(Qt::LeftButton);
                setSize({100, 100});
            }
            int releases = 0;

            void mousePressEvent(QMouseEvent*) override
            {
            }
            void mouseReleaseEvent(QMouseEvent*) override
            {
                ++releases;
            }
        };
        Scene s;
        auto* const item = new PressItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        QTRY_VERIFY(window->isExposed());
        QTest::mousePress(window, Qt::LeftButton, {}, {50, 50});
        s.popup->setAutoDismiss(true);
        QTest::mouseRelease(window, Qt::LeftButton, {}, {50, 50});
        QCOMPARE(item->releases, 1);

        auto* const other = new QQuickItem(s.window.contentItem());
        other->setSize({20, 10});
        QTest::mousePress(window, Qt::LeftButton, {}, {50, 50});
        s.popup->setAnchor(other);
        QTest::mouseRelease(window, Qt::LeftButton, {}, {50, 50});
        QCOMPARE(item->releases, 2);
    }

    /// The window below got the start of the touch, so it also gets the end when the popup shows between them.
    void aTouchFromBeforeTheWindowShowsEndsInTheWindowBelow()
    {
        Scene s;
        auto* const inside = new TouchItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
        const std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        QVERIFY(!window->isExposed());
        QTest::touchEvent(&s.window, finger.get()).press(1, QPoint(50, 20));
        QTRY_VERIFY(window->isExposed());
        QTest::touchEvent(&s.window, finger.get()).release(1, QPoint(50, 20));
        QCOMPARE(s.window.touchEnds, 1);
        QCOMPARE(inside->ends, 0);
        QTest::touchEvent(window, finger.get()).press(1, QPoint(50, 50));
        QTest::touchEvent(window, finger.get()).release(1, QPoint(50, 50));
        QCOMPARE(s.window.touchEnds, 1);
        QCOMPARE(inside->ends, 1);
    }

    /// Qt makes a mouse event of each event of a pen that nothing takes, and gives it to the popup first too.
    void aPenFromBeforeTheWindowShowsEndsInTheWindowBelow()
    {
        using TabletEvent = QWindowSystemInterfacePrivate::TabletEvent;
        const auto restore = qScopeGuard([before = TabletEvent::platformSynthesizesMouse] {
            QWindowSystemInterface::setSynchronousWindowSystemEvents(false);
            TabletEvent::setPlatformSynthesizesMouse(before);
        });
        TabletEvent::setPlatformSynthesizesMouse(false);
        Scene s;
        const QPointingDevice pen(QStringLiteral("test pen"), 77, QInputDevice::DeviceType::Stylus,
                                  QPointingDevice::PointerType::Pen, QInputDevice::Capability::Position, 1, 1);
        QWindow* const below = &s.window;
        const auto send = [below, &pen](Qt::MouseButtons buttons) {
            const QPointF at(50, 20);
            QWindowSystemInterface::setSynchronousWindowSystemEvents(true);
            QWindowSystemInterface::handleTabletEvent(below, &pen, at, below->mapToGlobal(at), buttons, 0.5, 0, 0, 0, 0,
                                                      0);
            QWindowSystemInterface::setSynchronousWindowSystemEvents(false);
        };
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        QVERIFY(!window->isExposed());
        send(Qt::LeftButton);
        QCOMPARE(s.window.presses, 1);
        QTRY_VERIFY(window->isExposed());
        send(Qt::NoButton);
        QCOMPARE(s.window.releases, 1);
    }

    /// A cancel has no place, and the item that holds the finger waits for it.
    void aCancelBeforeTheWindowShowsEndsTheTouch()
    {
        Scene s;
        auto* const item = new TouchItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
        const std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        QTRY_VERIFY(window->isExposed());
        QTest::touchEvent(window, finger.get()).press(1, QPoint(50, 50));
        s.popup->setPopupVisible(false);
        QTRY_VERIFY(!window->isExposed());
        s.popup->setPopupVisible(true);
        QVERIFY(!window->isExposed());
        QCOMPARE(item->cancels, 0);
        QWindowSystemInterface::handleTouchCancelEvent<QWindowSystemInterface::SynchronousDelivery>(window,
                                                                                                    finger.get());
        QCOMPARE(item->cancels, 1);
    }

    /// A press of the mouse in one window does not take the finger away from the other one.
    void eachDeviceHasItsPress()
    {
        Scene s;
        s.popup->setAutoDismiss(true);
        s.popup->setPopupVisible(true);
        auto* const below = qobject_cast<QQuickWindow*>(Scene::windowOver(&s.window));
        auto* const opener = new QQuickItem(below->contentItem());
        opener->setSize({10, 10});
        PopupWindow above;
        above.setAnchor(opener);
        above.setPopupVisible(true);
        auto* const top = qobject_cast<QQuickWindow*>(Scene::windowOver(below));
        top->setPosition(below->position() + QPoint(100, 0));
        auto* const item = new TouchItem(top->contentItem());
        const std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
        QTRY_VERIFY(below->isExposed() && top->isExposed());
        QTest::touchEvent(top, finger.get()).press(1, QPoint(20, 20));
        QTest::mouseClick(below, Qt::LeftButton, {}, {50, 50});
        QTest::touchEvent(top, finger.get()).release(1, QPoint(20, 20));
        QCOMPARE(item->ends, 1);
    }

    /// The place of the press is the one from before, so the press belongs to the window below.
    void aPressBeforeTheWindowShowsIsNotInThePopup()
    {
        struct PressItem : QQuickItem
        {
            explicit PressItem(QQuickItem* parent)
                : QQuickItem(parent)
            {
                setAcceptedMouseButtons(Qt::LeftButton);
                setSize({100, 100});
            }
            int presses = 0;

            void mousePressEvent(QMouseEvent*) override
            {
                ++presses;
            }
        };
        for (const bool dismiss : {false, true}) {
            Scene s;
            auto* const item = new PressItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
            s.popup->setAutoDismiss(dismiss);
            s.popup->setPopupVisible(true);
            QWindow* const window = Scene::windowOver(&s.window);
            QVERIFY(!window->isExposed());
            const QPointF at(50, 50);
            for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                const Qt::MouseButtons held = type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton;
                QMouseEvent event(type, at, window->mapToGlobal(at), Qt::LeftButton, held, {});
                QCoreApplication::sendEvent(window, &event);
                QVERIFY(!event.isAccepted());
            }
            QCOMPARE(item->presses, 0);
            // Qt gives this press to the popup first too.
            QTest::mousePress(&s.window, Qt::LeftButton, {}, s.window.mapFromGlobal(window->mapToGlobal(at)).toPoint());
            QCOMPARE(item->presses, 0);
            QCOMPARE(s.popup->isPopupVisible(), !dismiss);
            QCOMPARE(s.window.presses, dismiss ? 0 : 1);
            QTest::mouseRelease(&s.window, Qt::LeftButton);
            if (dismiss) {
                continue;
            }
            QTRY_VERIFY(window->isExposed());
            QTest::mouseClick(window, Qt::LeftButton, {}, at.toPoint());
            QCOMPARE(item->presses, 1);
        }
    }

    /// Qt gives events with a wrong place to a window that it makes.
    void anEventFromBeforeTheWindowShowsIsNoHover()
    {
        struct HoverItem : QQuickItem
        {
            explicit HoverItem(QQuickItem* parent)
                : QQuickItem(parent)
            {
                setAcceptHoverEvents(true);
                setSize({100, 100});
            }
            int hovers = 0;

            void hoverEnterEvent(QHoverEvent*) override
            {
                ++hovers;
            }
        };
        Scene s;
        auto* const item = new HoverItem(s.popup->findChild<QQuickItem*>(QStringLiteral("PopupWindowContent")));
        s.popup->setPopupVisible(true);
        QWindow* const window = Scene::windowOver(&s.window);
        const auto enter = [window](QPointF global) {
            QEnterEvent event({50, 50}, {50, 50}, global);
            QCoreApplication::sendEvent(window, &event);
        };
        const auto leave = [window] {
            QEvent event(QEvent::Leave);
            QCoreApplication::sendEvent(window, &event);
        };
        QVERIFY(!window->isExposed());
        enter(window->mapToGlobal(QPointF(50, 50)));
        QCOMPARE(item->hovers, 0);
        // Qt gives a move of the pointer to the popup first, also with the place from before. The window below gets it.
        QMouseEvent move(QEvent::MouseMove, {50, 50}, window->mapToGlobal(QPointF(50, 50)), Qt::NoButton, {}, {});
        QCoreApplication::sendEvent(window, &move);
        QCOMPARE(item->hovers, 0);
        QVERIFY(!move.isAccepted());
        QTRY_VERIFY(window->isExposed());
        enter(window->mapToGlobal(QPointF(50, 50)));
        QCOMPARE(item->hovers, 1);

        // A window that the compositor hides for a time was open before. The offscreen platform has no such state.
        leave();
        QWindowPrivate::get(window)->exposed = false;
        QVERIFY(!window->isExposed());
        enter(window->mapToGlobal(QPointF(50, 50)));
        QCOMPARE(item->hovers, 2);

        // This Enter waited in the queue while the window went to its place.
        leave();
        enter(window->mapToGlobal(QPointF(50, 350)));
        QCOMPARE(item->hovers, 2);
    }

    void aWindowThatTakesTheKeyboardClosesThePopup()
    {
        Scene s;
        s.popup->setAutoDismiss(true);
        s.popup->setPopupVisible(true);
        // The keys of the window below go to the popup.
        s.window.requestActivate();
        QCoreApplication::processEvents();
        QVERIFY(s.popup->isPopupVisible());
        QQuickWindow other;
        other.show();
        other.requestActivate();
        QTRY_VERIFY(!s.popup->isPopupVisible());
    }
};

int main(int argc, char** argv)
{
    // A popup in a static object can outlive the application.
    std::unique_ptr<PopupWindow> last;
    QGuiApplication app(argc, argv);
    QTEST_SET_MAIN_SOURCE_PATH
    TestPopupWindow test;
    const int failures = QTest::qExec(&test, argc, argv);
    last = std::make_unique<PopupWindow>();
    return failures;
}

#include "test_popupwindow.moc"
