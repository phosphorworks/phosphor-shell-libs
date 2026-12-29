// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PopupWindow.h>
#include "popupwindow_p.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QtMath>

#include <utility>

// Qt private headers for direct xdg_popup.reposition support — same
// pattern quickshell uses (src/wayland/popupanchor.cpp). The public
// _q_waylandPopup* properties are read once at xdg_popup creation
// time; changing them later doesn't trigger reposition. To switch a
// mapped popup's anchor/size without destroying and recreating the
// xdg_popup (which races the grab handoff and gets the new popup
// dismissed by the compositor), we have to call xdg_popup.reposition
// on the same proxy directly.
#include <qwaylandclientextension.h>
#include <private/qwayland-xdg-shell.h>
#include <private/qwaylandwindow_p.h>
#include <private/wayland-xdg-shell-client-protocol.h>

Q_LOGGING_CATEGORY(lcPopup, "phosphorshell.popup")

namespace {

// xdg_positioner constraint adjustment: SlideX|SlideY|FlipX|FlipY — lets
// the compositor reposition the popup if it would run off-screen.
constexpr uint kConstraintAdjustAll = 0xF;

// Singleton wrapper that binds xdg_wm_base from the Wayland registry
// via Qt's QWaylandClientExtensionTemplate. Quickshell uses the same
// "bind it ourselves rather than reach into Qt's private state"
// approach because Qt's xdg-shell module headers aren't exported.
//
// Targets xdg_wm_base v7 (wayland-protocols 1.46+ / 1.50), clamped to the
// version compiled into Qt's xdg_wm_base interface table so builds against
// Qt with an older bundled xdg-shell.xml never warn at runtime. Reposition
// needs >= 3.
class XdgWmBaseExt : public QWaylandClientExtensionTemplate<XdgWmBaseExt>, public QtWayland::xdg_wm_base
{
public:
    static XdgWmBaseExt* instance()
    {
        static auto* inst = new XdgWmBaseExt();
        return inst;
    }

private:
    XdgWmBaseExt()
        : QWaylandClientExtensionTemplate(PhosphorShell::detail::negotiatedXdgWmBaseVersion(
              QtWayland::xdg_wm_base::interface() ? QtWayland::xdg_wm_base::interface()->version : 0))
    {
        initialize();
    }
};

/// True for each event of the pointer that comes after a press and belongs to it.
bool isRestOfPress(const QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TabletRelease:
        return true;
    case QEvent::MouseMove:
    case QEvent::TabletMove:
        return static_cast<const QSinglePointEvent*>(event)->buttons() != Qt::NoButton;
    default:
        return false;
    }
}

/// False for an Enter from before `window` went to its place. Its position is still the one in the old place.
bool isAtItsPlace(const QEnterEvent* event, const QWindow* window)
{
    return (window->mapFromGlobal(event->globalPosition()) - event->position()).manhattanLength() <= 2;
}

} // namespace

namespace PhosphorShell {

PopupWindow::PopupWindow(QQuickItem* parent)
    : QQuickItem(parent)
    , m_contentItem(new QQuickItem(this))
{
    // m_contentItem is the persistent QML default-property host.
    // QQuickItem(this) installs `this` as BOTH the QObject parent
    // (lifetime) and the visual parent (rendering). We KEEP the QObject
    // parent (via setParent below) so destruction is automatic, but we
    // CLEAR the visual parent: when a PopupWindow is declared inside a
    // PanelWindow that becomes a live QQuickWindow surface, leaving the
    // visual parent pointed at `this` causes m_contentItem and every
    // QML default-property child to render in the panel's surface at
    // (0,0) regardless of popupVisible — manifesting as a giant
    // popup-content-shaped overlay on top of the panel covering the
    // panel widgets. With no visual parent, m_contentItem has no scene
    // to paint into until showPopup() re-parents it to the popup
    // window's contentItem.
    //
    // QML children's binding contexts are established at parse time
    // and are independent of the visual-parent state, so root.<...>
    // bindings inside default-property children resolve correctly
    // regardless of whether m_contentItem currently has a visual
    // parent.
    m_contentItem->setParentItem(nullptr);
    m_contentItem->setParent(this);
    m_contentItem->setObjectName(QStringLiteral("PopupWindowContent"));
}

PopupWindow::~PopupWindow()
{
    // Hide first so the compositor sees a clean unmap before the wl_surface
    // is destroyed by ~QQuickWindow. Nothing is told from here on.
    m_popupVisible = false;
    hidePopup();
    // unique_ptr destructor reclaims m_popupWindow.
}

// QQmlListProperty static dispatch functions for our `data` override.
// Forwarding via `m_contentItem->property("data").value<QQmlListProperty<QObject>>()`
// doesn't survive — QQmlListProperty's function-pointer table captures
// internal QQuickItem state that doesn't round-trip through QVariant
// copies, so QML's default-property installer ends up with a list
// whose append() is a no-op. Children land nowhere visible and the
// QML hierarchy fails to construct (manifesting as missing widgets).
//
// Instead we expose our OWN list property whose dispatch functions
// reach into m_contentItem and call its real `data` property at the
// QQuickItem level. The four functions (append/count/at/clear) are
// the standard QQmlListProperty contract.
static QQuickItem* contentItemFromData(QQmlListProperty<QObject>* prop)
{
    return static_cast<QQuickItem*>(prop->data);
}

static QQmlListProperty<QObject> contentDataList(QQuickItem* item)
{
    QVariant v = item->property("data");
    Q_ASSERT(v.canConvert<QQmlListProperty<QObject>>());
    return v.value<QQmlListProperty<QObject>>();
}

static void popupDataAppend(QQmlListProperty<QObject>* prop, QObject* obj)
{
    auto list = contentDataList(contentItemFromData(prop));
    if (list.append)
        list.append(&list, obj);
}

static qsizetype popupDataCount(QQmlListProperty<QObject>* prop)
{
    auto list = contentDataList(contentItemFromData(prop));
    return list.count ? list.count(&list) : 0;
}

static QObject* popupDataAt(QQmlListProperty<QObject>* prop, qsizetype i)
{
    auto list = contentDataList(contentItemFromData(prop));
    return list.at ? list.at(&list, i) : nullptr;
}

static void popupDataClear(QQmlListProperty<QObject>* prop)
{
    auto list = contentDataList(contentItemFromData(prop));
    if (list.clear)
        list.clear(&list);
}

QQmlListProperty<QObject> PopupWindow::data()
{
    // `data` property pointer is m_contentItem; the dispatch functions
    // above forward each operation to m_contentItem's real `data`
    // QQmlListProperty in-place. This avoids the QVariant round-trip
    // that loses the list's function-pointer table.
    return QQmlListProperty<QObject>(this, m_contentItem, &popupDataAppend, &popupDataCount, &popupDataAt,
                                     &popupDataClear);
}

QQuickItem* PopupWindow::anchor() const
{
    return m_anchor;
}

void PopupWindow::setAnchor(QQuickItem* anchor)
{
    if (m_anchor == anchor) {
        return;
    }
    for (const QMetaObject::Connection& connection : std::as_const(m_anchorMoves)) {
        disconnect(connection);
    }
    m_anchorMoves.clear();
    m_anchor = anchor;
    if (m_anchor) {
        // The item itself. A move of an item around it is not seen.
        for (const auto change :
             {&QQuickItem::xChanged, &QQuickItem::yChanged, &QQuickItem::widthChanged, &QQuickItem::heightChanged}) {
            m_anchorMoves.append(connect(m_anchor, change, this, &PopupWindow::scheduleReapply));
        }
    }
    Q_EMIT anchorChanged();
    if (m_popupVisible) {
        if (!m_anchor || m_anchor->window() != m_popupWindow->transientParent()) {
            // An xdg_popup cannot go to another parent.
            close();
            return;
        }
        watchOutside();
    }
    scheduleReapply();
}

int PopupWindow::popupWidth() const
{
    return m_popupWidth;
}

void PopupWindow::setPopupWidth(int width)
{
    // Clamp to >= 1 — Wayland surface protocols reject 0-dim surfaces,
    // and a negative width has no meaning.
    const int clamped = qMax(1, width);
    if (m_popupWidth == clamped) {
        return;
    }
    m_popupWidth = clamped;
    Q_EMIT popupWidthChanged();
    m_contentItem->setWidth(m_popupWidth);
    // The xdg-positioner's set_size is part of the popup's initial
    // configuration; live size changes need a reposition (or hide+show
    // fallback). Without this, calling popupWidth = 300 on an already-
    // mapped popup just resizes the QML/RHI surface but leaves the
    // compositor positioning the popup with the original size.
    scheduleReapply();
}

int PopupWindow::popupHeight() const
{
    return m_popupHeight;
}

void PopupWindow::setPopupHeight(int height)
{
    const int clamped = qMax(1, height);
    if (m_popupHeight == clamped) {
        return;
    }
    m_popupHeight = clamped;
    Q_EMIT popupHeightChanged();
    m_contentItem->setHeight(m_popupHeight);
    scheduleReapply();
}

PopupWindow::PopupEdge PopupWindow::popupEdge() const
{
    return m_popupEdge;
}

void PopupWindow::setPopupEdge(PopupEdge edge)
{
    if (m_popupEdge == edge) {
        return;
    }
    m_popupEdge = edge;
    Q_EMIT popupEdgeChanged();
    scheduleReapply();
}

PopupWindow::PopupAlignment PopupWindow::popupAlignment() const
{
    return m_popupAlignment;
}

void PopupWindow::setPopupAlignment(PopupAlignment alignment)
{
    if (m_popupAlignment == alignment) {
        return;
    }
    m_popupAlignment = alignment;
    Q_EMIT popupAlignmentChanged();
    scheduleReapply();
}

int PopupWindow::gap() const
{
    return m_gap;
}

void PopupWindow::setGap(int gap)
{
    if (m_gap == gap) {
        return;
    }
    m_gap = gap;
    Q_EMIT gapChanged();
    scheduleReapply();
}

bool PopupWindow::autoDismiss() const
{
    return m_autoDismiss;
}

void PopupWindow::setAutoDismiss(bool dismiss)
{
    if (m_autoDismiss == dismiss) {
        return;
    }
    m_autoDismiss = dismiss;
    Q_EMIT autoDismissChanged();
    if (m_popupVisible) {
        watchOutside();
    }
}

bool PopupWindow::isPopupVisible() const
{
    return m_popupVisible;
}

void PopupWindow::setPopupVisible(bool visible)
{
    if (m_popupVisible == visible) {
        return;
    }
    const bool previous = m_popupVisible;
    m_popupVisible = visible;

    if (visible) {
        showPopup();
    } else {
        hidePopup();
    }

    // showPopup() rolls m_popupVisible back to false when the anchor is
    // off-surface — only notify if the value actually changed, so an
    // aborted show doesn't emit a no-op popupVisibleChanged.
    if (m_popupVisible != previous) {
        m_closeUntold = false;
        Q_EMIT popupVisibleChanged();
    }
}

void PopupWindow::close()
{
    setPopupVisible(false);
}

void PopupWindow::closeByItself()
{
    if (!m_popupVisible) {
        return;
    }
    m_popupVisible = false;
    hidePopup();
    m_closeUntold = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            if (std::exchange(m_closeUntold, false)) {
                Q_EMIT popupVisibleChanged();
            }
        },
        Qt::QueuedConnection);
}

Qt::Edges PopupWindow::side() const
{
    const bool start = m_popupAlignment == AlignStart;
    switch (m_popupEdge) {
    case Above:
        return start ? Qt::TopEdge | Qt::LeftEdge : Qt::Edges(Qt::TopEdge);
    case Below:
        return start ? Qt::BottomEdge | Qt::LeftEdge : Qt::Edges(Qt::BottomEdge);
    case LeftOf:
        return start ? Qt::TopEdge | Qt::LeftEdge : Qt::Edges(Qt::LeftEdge);
    case RightOf:
        return start ? Qt::TopEdge | Qt::RightEdge : Qt::Edges(Qt::RightEdge);
    }
    return {};
}

Qt::Edges PopupWindow::growth() const
{
    if (m_popupAlignment == AlignCenter) {
        return side();
    }
    switch (m_popupEdge) {
    case Above:
        return Qt::TopEdge | Qt::RightEdge;
    case LeftOf:
        return Qt::BottomEdge | Qt::LeftEdge;
    case Below:
    case RightOf:
        break;
    }
    return Qt::BottomEdge | Qt::RightEdge;
}

QRect PopupWindow::computeAnchorRect() const
{
    if (!m_anchor) {
        return {};
    }

    const QPointF scenePos = m_anchor->mapToScene(QPointF(0, 0));
    // qCeil instead of static_cast<int> — truncation can produce a sub-
    // pixel anchor rect that misses the actual anchor's right/bottom edge,
    // which makes the xdg-positioner snap the popup against the wrong
    // edge for fractional-DPI items.
    return QRect(scenePos.toPoint(), QSize(qCeil(m_anchor->width()), qCeil(m_anchor->height())));
}

QRect PopupWindow::resolvedAnchorRect() const
{
    if (!m_anchor || !m_anchor->window()) {
        return {};
    }
    // Bake the gap into the anchor rect — Qt's xdg-shell client honors
    // no offset property, so we extend the rect past the anchor item's
    // edge by m_gap pixels in the direction the popup attaches to.
    QRect anchorRect = computeAnchorRect();
    switch (m_popupEdge) {
    case Above:
        anchorRect.adjust(0, -m_gap, 0, 0); // grow upward
        break;
    case Below:
        anchorRect.adjust(0, 0, 0, m_gap); // grow downward
        break;
    case LeftOf:
        anchorRect.adjust(-m_gap, 0, 0, 0); // grow leftward
        break;
    case RightOf:
        anchorRect.adjust(0, 0, m_gap, 0); // grow rightward
        break;
    }

    // xdg_positioner.set_anchor_rect requires the rect to lie within the
    // parent surface's logical bounds AND be non-empty; an out-of-bounds
    // or zero-area rect is a protocol error that drops the wl_display
    // connection. Clamp the gap-extended rect to the parent surface; if
    // that collapses to empty, fall back to the un-extended anchor rect
    // (better to lose the gap than send an invalid positioner). An empty
    // result here means the anchor is fully off-surface — callers abort.
    const QRect surfaceBounds(0, 0, m_anchor->window()->width(), m_anchor->window()->height());
    anchorRect = anchorRect.intersected(surfaceBounds);
    if (anchorRect.isEmpty()) {
        anchorRect = computeAnchorRect().intersected(surfaceBounds);
    }
    return anchorRect;
}

void PopupWindow::createWindow()
{
    m_popupWindow = std::make_unique<QQuickWindow>();
    m_popupWindow->setFlag(Qt::Popup);
    m_popupWindow->setColor(Qt::transparent);

    // Move the persistent content host into the popup window. This
    // is the only re-parent ever performed — children declared in
    // QML are children of m_contentItem, never of `this`, so they
    // don't get touched.
    m_contentItem->setParentItem(m_popupWindow->contentItem());

    // Qt gives the keys of the focused window to the topmost popup, although that popup does not have the keyboard.
    // A Quick window passes keys on only while its root item has the focus, so the popup keeps it.
    m_popupWindow->contentItem()->setFocus(true);
    m_popupWindow->installEventFilter(this);

    // The compositor or Qt can close the window too.
    connect(m_popupWindow.get(), &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible && !m_remapping) {
            closeByItself();
        }
    });
}

bool PopupWindow::showPopup()
{
    if (!m_anchor || !m_anchor->window()) {
        qCWarning(lcPopup) << "Cannot show popup: no anchor or anchor has no window";
        m_popupVisible = false;
        return false;
    }

    if (!m_popupWindow) {
        createWindow();
    }

    m_popupWindow->setTransientParent(m_anchor->window());
    m_popupWindow->resize(m_popupWidth, m_popupHeight);
    // Keep the content host sized to the popup so anchors.fill on QML
    // children resolves to the popup's full client area.
    m_contentItem->setWidth(m_popupWidth);
    m_contentItem->setHeight(m_popupHeight);

    // Translate popupEdge → Wayland xdg-popup positioner anchor + gravity.
    //
    // Without these, Qt's QtWayland defaults to "no anchor / no gravity"
    // → popup ends up centered ON the anchor rect (overlapping it). The
    // bug was hidden for menus anchored to a small top-left button — the
    // default placement happened to land roughly below+right — but became
    // obvious when the anchor lived at the center of a wider panel.
    //
    // The set of properties Qt's xdg-shell client plugin actually reads
    // (verified by `strings libxdg-shell.so`):
    //   _q_waylandPopupAnchorRect          (QRect)
    //   _q_waylandPopupAnchor              (Qt::Edges → xdg anchor)
    //   _q_waylandPopupGravity             (Qt::Edges → xdg gravity)
    //   _q_waylandPopupConstraintAdjustment (uint, bitmask)
    // There is NO _q_waylandPopupAnchorOffset — Qt does not honor an
    // offset property. We bake the gap into the anchor rect itself by
    // extending the rect past the anchor item's edge by m_gap pixels in
    // the direction we want the popup to attach to.
    // Resolve the gap-extended, surface-clamped anchor rect. An empty
    // result means the anchor is fully off-surface — abort rather than
    // send an empty positioner, which would kill the wl_display connection.
    const QRect anchorRect = resolvedAnchorRect();
    if (anchorRect.isEmpty()) {
        qCWarning(lcPopup) << "Cannot show popup: anchor item is off-surface (computed rect empty); "
                              "skipping show to avoid xdg-positioner protocol error";
        // Roll the visibility flag back so a subsequent
        // setPopupVisible(true) re-attempts cleanly. We don't emit
        // popupVisibleChanged again — caller already saw `true`.
        m_popupVisible = false;
        return false;
    }

    setPlacement(anchorRect);

    qCDebug(lcPopup) << "Showing popup: anchorRect=" << anchorRect << "size=" << m_popupWidth << "x" << m_popupHeight
                     << "edge=" << m_popupEdge << "side=" << side()
                     << "anchorItem.scenePos=" << (m_anchor ? m_anchor->mapToScene(QPointF(0, 0)) : QPointF())
                     << "anchorItem.size=" << (m_anchor ? QSizeF(m_anchor->width(), m_anchor->height()) : QSizeF());
    m_opening = true;
    m_pressedWindows.clear();
    m_popupWindow->show();
    if (!m_popupVisible) {
        // A handler of the content closed the popup while Qt was showing the window. Qt then shows it all the same.
        m_popupWindow->destroy();
        return true;
    }
    watchOutside();
    return true;
}

void PopupWindow::setPlacement(const QRect& anchorRect)
{
    m_popupWindow->setProperty("_q_waylandPopupAnchorRect", anchorRect);
    // As uint: QVariant::fromValue(Qt::Edges) can fail to convert in Qt's
    // xdg-shell client, and the popup then goes to its default place.
    m_popupWindow->setProperty("_q_waylandPopupAnchor", static_cast<uint>(side()));
    m_popupWindow->setProperty("_q_waylandPopupGravity", static_cast<uint>(growth()));
    m_popupWindow->setProperty("_q_waylandPopupConstraintAdjustment", kConstraintAdjustAll);
}

void PopupWindow::watchOutside()
{
    stopWatching();
    // The popup cannot stay without the window of its anchor, for example when a monitor goes away.
    QWindow* const parent = m_popupWindow->transientParent();
    m_outside = {
        connect(parent, &QWindow::visibleChanged, this,
                [this](bool visible) {
                    if (!visible) {
                        closeByItself();
                    }
                }),
        connect(parent, &QObject::destroyed, this, &PopupWindow::closeByItself),
        connect(m_anchor, &QObject::destroyed, this, &PopupWindow::closeByItself),
        connect(m_anchor, &QQuickItem::windowChanged, this, &PopupWindow::closeByItself),
    };
    if (!m_autoDismiss) {
        return;
    }
    qApp->installEventFilter(this);
    m_outside.append(connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* focused) {
        if (!focused || isInside(focused)) {
            return;
        }
        // The keys of the windows below the popup go to it.
        for (const QWindow* window = m_popupWindow.get(); window; window = window->transientParent()) {
            if (window == focused) {
                return;
            }
        }
        close();
    }));
}

void PopupWindow::stopWatching()
{
    // A popup in a static object can outlive the application.
    if (qApp) {
        qApp->removeEventFilter(this);
    }
    for (const QMetaObject::Connection& connection : std::as_const(m_outside)) {
        disconnect(connection);
    }
    m_outside.clear();
}

bool PopupWindow::isInside(const QWindow* window) const
{
    for (; window; window = window->transientParent()) {
        if (window == m_popupWindow.get()) {
            return true;
        }
    }
    return false;
}

bool PopupWindow::eventFilter(QObject* watched, QEvent* event)
{
    const bool pressed = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin
        || event->type() == QEvent::TabletPress;
    if (watched == m_popupWindow.get()) {
        // Qt gives events of the pointer to a window that is not yet at its place. Their position is the one in the
        // place before, so an entry there would get the hover or the press. Qt offers a move or a press that the popup
        // ignores to the window below, and that window also needs the rest of the press.
        m_opening = m_opening && !m_popupWindow->isExposed();
        if (event->isPointerEvent() && event->type() != QEvent::TouchCancel) {
            const QInputDevice* const device = static_cast<QPointerEvent*>(event)->device();
            if (m_opening || (isRestOfPress(event) && !m_pressedWindows.value(device, m_popupWindow.get()))) {
                if (pressed) {
                    m_pressedWindows.insert(device, nullptr);
                }
                event->ignore();
                return true;
            }
            // The next press ends the refused one. Its release does not, because Qt can make a mouse release of that.
            if (pressed && !m_pressedWindows.value(device, m_popupWindow.get())) {
                m_pressedWindows.remove(device);
            }
        }
        // An Enter from before the window shows can also come after that.
        if (event->type() == QEvent::FocusOut
            || (event->type() == QEvent::Enter
                && !isAtItsPlace(static_cast<QEnterEvent*>(event), m_popupWindow.get()))) {
            return true;
        }
    }
    if (!watched->isWindowType()) {
        return QQuickItem::eventFilter(watched, event);
    }
    auto* const window = static_cast<QWindow*>(watched);
    const bool pressedInside = pressed && isInside(window)
        && QRectF({}, window->size()).contains(static_cast<QPointerEvent*>(event)->point(0).position());
    if (pressedInside) {
        // Also without autoDismiss, which can change during the press.
        m_pressedWindows.insert(static_cast<QPointerEvent*>(event)->device(), window);
    }
    if (!m_autoDismiss || pressedInside) {
        return QQuickItem::eventFilter(watched, event);
    }
    if (isInside(window)) {
        // Qt gives each event of the pointer to the topmost popup first, and to the window under the pointer when the
        // popup does not take it. A Quick window takes the touch of a finger outside it, and also the rest of a press
        // that an item of another Quick window has. That press can be older than the popup.
        if (!pressed
            && (!isRestOfPress(event)
                || m_pressedWindows.value(static_cast<QPointerEvent*>(event)->device()) == window)) {
            return QQuickItem::eventFilter(watched, event);
        }
        event->ignore();
        return true;
    }
    if (!pressed) {
        return QQuickItem::eventFilter(watched, event);
    }
    close();
    if (event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(event)->button() == Qt::RightButton) {
        return false;
    }
    // Qt makes a mouse press of a touch that nothing accepts.
    event->accept();
    return true;
}

void PopupWindow::hidePopup()
{
    stopWatching();
    if (m_popupWindow && m_popupWindow->isVisible()) {
        m_popupWindow->hide();
        qCDebug(lcPopup) << "Popup hidden";
    }
}

bool PopupWindow::repositionInPlace()
{
    if (!m_popupVisible || !m_popupWindow || !m_anchor || !m_anchor->window()) {
        return false;
    }
    // Walk Qt's xdg-shell client to get the live xdg_popup proxy. Pattern
    // lifted from quickshell/src/wayland/popupanchor.cpp:20.
    auto* waylandWindow = dynamic_cast<QtWaylandClient::QWaylandWindow*>(m_popupWindow->handle());
    if (!waylandWindow)
        return false;
    auto* popupRole = waylandWindow->surfaceRole<::xdg_popup>();
    if (!popupRole)
        return false;

    auto* xdgWmBase = XdgWmBaseExt::instance();
    if (!xdgWmBase->isInitialized()) {
        qCDebug(lcPopup) << "xdg_wm_base not bound — cannot reposition; falling back to hide+show";
        return false;
    }
    if (xdgWmBase->QtWayland::xdg_wm_base::version() < XDG_POPUP_REPOSITION_SINCE_VERSION) {
        qCDebug(lcPopup) << "xdg_wm_base version < 3 — reposition unsupported, falling back to hide+show";
        return false;
    }

    // Gap-extended, surface-clamped anchor rect — the same resolution
    // path showPopup uses. Empty means the anchor is off-surface; abort.
    const QRect anchorRect = resolvedAnchorRect();
    if (anchorRect.isEmpty()) {
        qCWarning(lcPopup) << "repositionInPlace: anchor rect empty after clamp — skipping";
        return false;
    }

    // Qt makes a positioner of its own when the size changes, so it needs the new place too.
    setPlacement(anchorRect);

    // Build a fresh positioner. xdg_positioner is a one-shot resource:
    // create, configure, hand to reposition, destroy.
    auto positioner = QtWayland::xdg_positioner(xdgWmBase->create_positioner());
    positioner.set_anchor_rect(anchorRect.x(), anchorRect.y(), anchorRect.width(), anchorRect.height());
    positioner.set_anchor(detail::xdgSide(side()));
    positioner.set_gravity(detail::xdgSide(growth()));
    positioner.set_size(m_popupWidth, m_popupHeight);
    positioner.set_constraint_adjustment(kConstraintAdjustAll);

    // The token is echoed back via xdg_popup.repositioned for clients that
    // want to correlate request-with-configure. We don't, so 0 is fine.
    xdg_popup_reposition(popupRole, positioner.object(), 0);
    positioner.destroy();

    // Resize the QQuickWindow so Qt's RHI surface matches the new popup
    // size — the compositor will issue xdg_popup.configure with the
    // constrained size eventually, but locally we want geometry to be
    // right for the initial paint.
    m_popupWindow->resize(m_popupWidth, m_popupHeight);

    qCDebug(lcPopup) << "Repositioned popup in-place: rect=" << anchorRect << "size=" << m_popupWidth << "x"
                     << m_popupHeight << "edge=" << m_popupEdge;
    return true;
}

void PopupWindow::scheduleReapply()
{
    if (!m_popupVisible || m_reapplyScheduled) {
        return;
    }
    m_reapplyScheduled = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_reapplyScheduled = false;
            reapplyIfVisible();
        },
        Qt::QueuedConnection);
}

void PopupWindow::reapplyIfVisible()
{
    if (!m_popupVisible || !m_popupWindow) {
        return;
    }
    // Try the in-place reposition path first — preserves the xdg_popup
    // grab so the popup stays mapped across the transition. This is the
    // path that makes anchor/size switching between sibling popups work
    // without flashing or chaining (the xdg-shell grab handoff between
    // sibling popups under the same parent is forbidden by the spec).
    if (repositionInPlace())
        return;

    // Fallback for compositors that don't support xdg_popup.reposition
    // (xdg_wm_base < v3): hide+show cycle re-creates the xdg-popup with
    // a fresh positioner. The QQuickWindow itself is reused (children
    // stay parented to its contentItem); only the wl_surface role is
    // replayed.
    //
    // Capture the focused item before hiding so we can restore focus
    // after the show — without this a TextField / SpinBox / Button that
    // had keyboard focus would lose it whenever the popup re-applies
    // its positioner (e.g. anchor moves while the popup is open).
    QPointer<QQuickItem> focusedBefore(m_popupWindow->activeFocusItem());
    m_remapping = true;
    hidePopup();
    if (!m_popupVisible) {
        // A handler closed the popup meanwhile.
        m_remapping = false;
        return;
    }
    const bool hasPlace = showPopup();
    m_remapping = false;
    if (!hasPlace) {
        Q_EMIT popupVisibleChanged();
    }
    // Only restore focus if showPopup actually succeeded — the off-
    // surface guard in showPopup rolls m_popupVisible back to false
    // and returns without making the popup visible. forceActiveFocus
    // on an item under a hidden window would just queue focus on a
    // surface the user can't see.
    if (m_popupVisible && focusedBefore) {
        focusedBefore->forceActiveFocus();
    }
}

} // namespace PhosphorShell
