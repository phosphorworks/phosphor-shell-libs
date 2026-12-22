// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShell/PopupWindow.h>
#include "popupwindow_p.h"

#include <QTest>
#include <private/qwayland-xdg-shell.h>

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
};

QTEST_MAIN(TestPopupWindow)
#include "test_popupwindow.moc"
