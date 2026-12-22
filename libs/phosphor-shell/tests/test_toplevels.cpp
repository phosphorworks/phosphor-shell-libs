// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Contract tests for the Toplevels singleton facade, focused on
// `activeToplevel`.
//
// These run under the offscreen QPA with no Wayland display, so
// `zwlr_foreign_toplevel_manager_v1` is never advertised and the shared
// ForeignToplevelManager is inert by construction (it warns and returns
// early). That is not a degenerate case to work around — it is exactly
// the state the shell's own test environment and any non-wlroots
// compositor present, and the bar's FocusedApp widget binds straight to
// `activeToplevel`. What must hold is that the accessor reads null and
// stays quiet rather than crashing or churning bindings.

#include <PhosphorShell/Toplevels.h>

#include <QAbstractListModel>
#include <QSignalSpy>
#include <QtTest/QtTest>

using PhosphorShell::Toplevels;

class TestToplevels : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// With no compositor support the accessor must read null. A widget
    /// binding `Toplevels.activeToplevel.title` would otherwise
    /// dereference whatever the scan left behind.
    void activeToplevelIsNullWithoutCompositorSupport()
    {
        Toplevels toplevels;
        QCOMPARE(toplevels.isSupported(), false);
        QCOMPARE(toplevels.toplevels().size(), 0);
        QCOMPARE(toplevels.activeToplevel(), nullptr);
    }

    /// Construction is silent when there is no compositor to report.
    ///
    /// This does NOT pin the change-gate inside recomputeActive, and the
    /// distinction matters: with no manager, watchToplevel is never called
    /// and the toplevelRemoved wire is never connected, so recomputeActive
    /// is unreachable and the gate is not executed at all. What is pinned
    /// is narrower and still worth having — a shell on a compositor without
    /// the protocol must not emit a property change during startup, which
    /// would wake every binding on `activeToplevel` for no reason.
    /// Exercising the gate itself needs an injectable toplevel source,
    /// which ForeignToplevelManager does not offer.
    void constructionIsSilentWithoutCompositorSupport()
    {
        Toplevels toplevels;
        QSignalSpy activeSpy(&toplevels, &Toplevels::activeToplevelChanged);
        QVERIFY(activeSpy.isValid());

        // Drain anything the constructor might have posted.
        QTest::qWait(50);

        QCOMPARE(activeSpy.count(), 0);
        QCOMPARE(toplevels.activeToplevel(), nullptr);
    }

    /// The wrapper is per-engine while the ForeignToplevelManager is
    /// process-wide, so a hot reload builds a fresh Toplevels against the
    /// same manager. Each generation subscribes to the manager's signals
    /// and to every existing toplevel; a subscription that outlived its
    /// wrapper would fire into a destroyed object on the next event.
    void repeatedConstructionIsSafe()
    {
        for (int generation = 0; generation < 3; ++generation) {
            Toplevels toplevels;
            QCOMPARE(toplevels.activeToplevel(), nullptr);
            QVERIFY(toplevels.model() != nullptr);
        }
        // Give any connection that survived its wrapper a chance to fire
        // into freed memory before the test ends.
        QTest::qWait(50);
    }

    /// The model is always constructed, even with no manager, so QML can
    /// bind `Repeater { model: Toplevels.model }` unconditionally.
    void modelExistsAndIsEmpty()
    {
        Toplevels toplevels;
        auto* model = toplevels.model();
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 0);
        QCOMPARE(toplevels.fullscreenOutputs(), QStringList{});
    }

    /// Which outputs show a fullscreen window, from the state of the windows.
    void outputsWithFullscreen_data()
    {
        using Windows = QList<Toplevels::WindowPlace>;
        const QString a = QStringLiteral("DP-1");
        const QString b = QStringLiteral("DP-2");
        QTest::addColumn<Windows>("windows");
        QTest::addColumn<QStringList>("expected");

        QTest::newRow("no window") << Windows{} << QStringList{};
        QTest::newRow("an active window that is not fullscreen") << Windows{{{a}, false, true, false}} << QStringList{};
        QTest::newRow("the active window") << Windows{{{a}, true, true, false}} << QStringList{a};
        QTest::newRow("a video on the other output")
            << Windows{{{a}, false, true, false}, {{b}, true, false, false}} << QStringList{b};
        QTest::newRow("another window is active on the output")
            << Windows{{{a}, true, false, false}, {{a}, false, true, false}} << QStringList{};
        QTest::newRow("no window is active") << Windows{{{a}, true, false, false}} << QStringList{a};
        QTest::newRow("minimized") << Windows{{{a}, true, false, true}} << QStringList{};
        QTest::newRow("its dialog is active")
            << Windows{{{a}, true, false, false}, {{a}, false, true, false, 0}} << QStringList{a};
        QTest::newRow("a loop of parents")
            << Windows{{{a}, true, false, false, 1}, {{a}, false, true, false, 0}} << QStringList{a};
        QTest::newRow("on both outputs, sorted, each one time")
            << Windows{{{b, a}, true, true, false}, {{a}, true, true, false}} << QStringList{a, b};
    }

    void outputsWithFullscreen()
    {
        QFETCH(const QList<Toplevels::WindowPlace>, windows);
        QFETCH(const QStringList, expected);
        QCOMPARE(Toplevels::outputsWithFullscreen(windows), expected);
    }
};

QTEST_MAIN(TestToplevels)

#include "test_toplevels.moc"
