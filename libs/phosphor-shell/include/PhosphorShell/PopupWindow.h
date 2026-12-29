// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorShell/phosphorshell_export.h>

#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QPointer>
#include <QQmlListProperty>
#include <QQuickItem>
#include <QRect>

#include <memory>

QT_BEGIN_NAMESPACE
class QInputDevice;
class QQuickWindow;
class QWindow;
QT_END_NAMESPACE

namespace PhosphorShell {

class PHOSPHORSHELL_EXPORT PopupWindow : public QQuickItem
{
    Q_OBJECT

    // QML default property — children declared inside PopupWindow {}
    // land on the persistent m_contentItem rather than on PopupWindow
    // itself. This matters because m_contentItem is the only thing that
    // ever gets re-parented to the popup's QQuickWindow contentItem;
    // declared children stay rooted in m_contentItem from creation,
    // which keeps QML scope/binding-context paths stable across the
    // popup's first show. Without this, declared children become
    // direct children of the PopupWindow QQuickItem, get reparented to
    // the popup's window contentItem on first show, and bindings that
    // walk back through `root.<...>` lose their property-change
    // notifications post-reparent — manifests as content not updating
    // when the host swaps state while the popup stays mapped.
    Q_PROPERTY(QQmlListProperty<QObject> data READ data)
    Q_CLASSINFO("DefaultProperty", "data")

    Q_PROPERTY(QQuickItem* anchor READ anchor WRITE setAnchor NOTIFY anchorChanged)
    Q_PROPERTY(int popupWidth READ popupWidth WRITE setPopupWidth NOTIFY popupWidthChanged)
    Q_PROPERTY(int popupHeight READ popupHeight WRITE setPopupHeight NOTIFY popupHeightChanged)
    Q_PROPERTY(PopupEdge popupEdge READ popupEdge WRITE setPopupEdge NOTIFY popupEdgeChanged)
    /// Where the popup stands along that edge. Default AlignCenter.
    Q_PROPERTY(PopupAlignment popupAlignment READ popupAlignment WRITE setPopupAlignment NOTIFY popupAlignmentChanged)
    Q_PROPERTY(int gap READ gap WRITE setGap NOTIFY gapChanged)
    /// Whether the popup closes when the user goes to another window of this program. Default false.
    ///
    /// A press outside the popup closes it, and so does a different window that takes the keyboard. A press goes no
    /// further, except one of the right button, so that a menu can open at the new place. A popup that this one is
    /// the parent of counts as inside. The compositor sends no press on the window of another program, but Qt closes
    /// each popup when the program loses the keyboard.
    Q_PROPERTY(bool autoDismiss READ autoDismiss WRITE setAutoDismiss NOTIFY autoDismissChanged)
    /// False again when the popup closes by itself: the compositor or Qt dismissed it, or the window of the anchor
    /// went away.
    Q_PROPERTY(bool popupVisible READ isPopupVisible WRITE setPopupVisible NOTIFY popupVisibleChanged)

public:
    enum PopupEdge {
        Below,
        Above,
        LeftOf,
        RightOf,
    };
    Q_ENUM(PopupEdge)

    enum PopupAlignment {
        AlignCenter,
        AlignStart, ///< The left edges align, or for LeftOf and RightOf the top edges.
    };
    Q_ENUM(PopupAlignment)

    explicit PopupWindow(QQuickItem* parent = nullptr);
    ~PopupWindow() override;

    /// QML default-property accessor. Forwards to m_contentItem's
    /// `data` property so QML children land on the persistent content
    /// holder rather than on PopupWindow itself.
    [[nodiscard]] QQmlListProperty<QObject> data();

    [[nodiscard]] QQuickItem* anchor() const;
    void setAnchor(QQuickItem* anchor);

    [[nodiscard]] int popupWidth() const;
    void setPopupWidth(int width);

    [[nodiscard]] int popupHeight() const;
    void setPopupHeight(int height);

    [[nodiscard]] PopupEdge popupEdge() const;
    void setPopupEdge(PopupEdge edge);

    [[nodiscard]] PopupAlignment popupAlignment() const;
    void setPopupAlignment(PopupAlignment alignment);

    [[nodiscard]] int gap() const;
    void setGap(int gap);

    [[nodiscard]] bool autoDismiss() const;
    void setAutoDismiss(bool dismiss);

    [[nodiscard]] bool isPopupVisible() const;
    void setPopupVisible(bool visible);

    Q_INVOKABLE void close();

Q_SIGNALS:
    void anchorChanged();
    void popupWidthChanged();
    void popupHeightChanged();
    void popupEdgeChanged();
    void popupAlignmentChanged();
    void gapChanged();
    void autoDismissChanged();
    void popupVisibleChanged();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void createWindow();
    /// False when the anchor has no place for the popup. The caller then tells that it is not visible.
    bool showPopup();
    void hidePopup();
    /// Closes the popup for a reason outside it. The signal comes in the next pass of the event loop, because Qt is
    /// still closing a window here, and a handler can open the popup again.
    void closeByItself();
    [[nodiscard]] QRect computeAnchorRect() const;
    /// Anchor rect with the gap baked in (per popupEdge) and clamped to
    /// the parent surface bounds, ready to hand to an xdg-positioner.
    /// Returns an empty QRect when the anchor is off-surface — callers
    /// must abort rather than send an empty/out-of-bounds positioner,
    /// which is a protocol error that drops the wl_display connection.
    [[nodiscard]] QRect resolvedAnchorRect() const;
    /// The edge or the corner of the anchor that the popup touches.
    [[nodiscard]] Qt::Edges side() const;
    /// The direction in which the popup goes from there.
    [[nodiscard]] Qt::Edges growth() const;
    /// Gives the place to Qt, which reads it when it makes or moves the xdg_popup.
    void setPlacement(const QRect& anchorRect);
    /// Closes the popup with the window of the anchor, and with autoDismiss at a press outside.
    void watchOutside();
    void stopWatching();
    /// True for the window of this popup, and for each popup above it.
    [[nodiscard]] bool isInside(const QWindow* window) const;
    /// Several changes in one pass of the event loop move the popup once.
    void scheduleReapply();
    /// Re-apply the xdg-positioner / size when a live property change
    /// requires re-showing the popup. With xdg-shell >= v3 (supported by
    /// modern Wayland compositors) we issue xdg_popup.reposition on the
    /// existing popup proxy instead of destroying and recreating it,
    /// which preserves the grab and avoids the popup-switching race.
    /// Falls back to hide+show on older compositors.
    void reapplyIfVisible();
    /// Issue xdg_popup.reposition with a freshly-built positioner that
    /// reflects current anchor/edge/gap/size. Returns true if the
    /// reposition request was sent; false if no live xdg_popup exists
    /// (e.g. popup hidden) or xdg-shell version < 3.
    bool repositionInPlace();

    // Externally owned anchor item — QPointer lets us detect destruction
    // (the QML author may delete the anchor while the popup is alive).
    QPointer<QQuickItem> m_anchor;
    int m_popupWidth = 200;
    int m_popupHeight = 200;
    PopupEdge m_popupEdge = Below;
    PopupAlignment m_popupAlignment = AlignCenter;
    int m_gap = 4;
    bool m_autoDismiss = false;
    bool m_popupVisible = false;
    bool m_reapplyScheduled = false;
    /// popupVisibleChanged() is still to come.
    bool m_closeUntold = false;
    /// From show() until the window is on the screen.
    bool m_opening = false;
    /// The window hides and shows again, for a compositor that cannot move it.
    bool m_remapping = false;
    /// The window, of this popup or of one above it, that got the last press of each device. Only compared.
    /// Null after a press that the popup refused because its window did not show yet.
    QHash<const QInputDevice*, const QWindow*> m_pressedWindows;
    QList<QMetaObject::Connection> m_outside;
    QList<QMetaObject::Connection> m_anchorMoves;
    std::unique_ptr<QQuickWindow> m_popupWindow;
    /// Persistent host for QML-declared children. Created in the
    /// constructor and re-parented to m_popupWindow->contentItem() once
    /// on first show. Children added via the QML default property never
    /// move from m_contentItem after that, so their binding contexts
    /// remain stable across state changes that previously triggered a
    /// hide+show cycle.
    QQuickItem* m_contentItem = nullptr;
};

} // namespace PhosphorShell
