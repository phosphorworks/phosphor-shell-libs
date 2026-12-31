// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Behavioral cover for PowerMenu's grid and its default focus.
//
// tst_power.cpp can only assert that the module publishes the type names,
// because PowerMenu imports Phosphor.Service.Session and a unit test has no
// shell process to register it. This binary closes that gap by registering a
// FAKE SessionHost under the same URI: same type name, same `Availability`
// enum, same `Can*` property names and `capabilitiesChanged` notify. PowerMenu
// binds to names, so it cannot tell the difference.
//
// The three properties pinned here are the ones that broke in review and would
// otherwise break again silently, because every one of them still LOOKS right
// on screen at a glance:
//
//   * six tiles, not twelve. An earlier revision ran the six-entry model
//     inside both row delegates and hid the off-row half, so half the tiles
//     existed only to be invisible.
//   * the focused tile is the VISIBLE Lock. With twelve tiles the row-1 copy
//     completed last, won the default-focus assignment, and the menu opened
//     focused on something nobody could see. Space still worked, which is
//     exactly why it survived a review pass.
//   * a tile appears when logind changes its mind. The action table folds
//     availability into a closure per entry, and a fold that broke binding
//     capture would leave the grid frozen at whatever was true on open.

#include <QColor>
#include <QHash>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <memory>

// Stands in for PhosphorServiceSession::SessionHost. Deliberately NOT in an
// anonymous namespace: TestPowerMenu holds one by value in a unique_ptr, and an
// internal-linkage member type in an external-linkage class is
// -Wsubobject-linkage. Only the surface
// PowerMenu actually touches, and deliberately not a subclass of the real
// thing: linking the real service into this test would drag in logind.
class FakeSessionHost : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SessionHost)

public:
    // Mirrors SessionHost::Availability, including the ordering, because
    // PowerMenu compares against SessionHost.Yes and SessionHost.Challenge by
    // name and those resolve through this metaobject.
    enum class Availability {
        Unknown,
        Yes,
        No,
        NotApplicable,
        Challenge,
        Blocked,
    };
    Q_ENUM(Availability)

    Q_PROPERTY(Availability canPowerOff MEMBER m_canPowerOff NOTIFY capabilitiesChanged)
    Q_PROPERTY(Availability canReboot MEMBER m_canReboot NOTIFY capabilitiesChanged)
    Q_PROPERTY(Availability canSuspend MEMBER m_canSuspend NOTIFY capabilitiesChanged)
    Q_PROPERTY(Availability canHibernate MEMBER m_canHibernate NOTIFY capabilitiesChanged)

    using QObject::QObject;

    Q_INVOKABLE void refreshCapabilities()
    {
        ++refreshCount;
    }
    // Counted, not empty: without per-action counters a transposed
    // label-to-action table (Lock tile wired to powerOff) would pass every
    // test in this binary. activatingATileRunsItsOwnAction drives each tile
    // and asserts exactly its own counter moved.
    Q_INVOKABLE void suspend()
    {
        ++suspendCount;
    }
    Q_INVOKABLE void hibernate()
    {
        ++hibernateCount;
    }
    Q_INVOKABLE void lock()
    {
        ++lockCount;
    }
    Q_INVOKABLE void logout()
    {
        ++logoutCount;
    }
    Q_INVOKABLE void reboot()
    {
        ++rebootCount;
    }
    Q_INVOKABLE void powerOff()
    {
        ++powerOffCount;
    }

    void setAll(Availability value)
    {
        m_canPowerOff = value;
        m_canReboot = value;
        m_canSuspend = value;
        m_canHibernate = value;
        Q_EMIT capabilitiesChanged();
    }

    void setCapabilities(Availability suspend, Availability hibernate, Availability reboot, Availability powerOff)
    {
        m_canSuspend = suspend;
        m_canHibernate = hibernate;
        m_canReboot = reboot;
        m_canPowerOff = powerOff;
        Q_EMIT capabilitiesChanged();
    }

    int refreshCount = 0;
    int suspendCount = 0;
    int hibernateCount = 0;
    int lockCount = 0;
    int logoutCount = 0;
    int rebootCount = 0;
    int powerOffCount = 0;

    int totalActionCount() const
    {
        return suspendCount + hibernateCount + lockCount + logoutCount + rebootCount + powerOffCount;
    }

Q_SIGNALS:
    void capabilitiesChanged();

private:
    Availability m_canPowerOff = Availability::Unknown;
    Availability m_canReboot = Availability::Unknown;
    Availability m_canSuspend = Availability::Unknown;
    Availability m_canHibernate = Availability::Unknown;
};

namespace {

// Every PowerRow in the menu. Identified by type name rather than by a C++
// type, since PowerRow is QML-defined.
//
// Walks the VISUAL tree, not findChildren: a Repeater's delegates are not
// QObject children of anything in the document, so findChildren stops at the
// Repeater itself and reports zero tiles.
void collectPowerTiles(QQuickItem* item, QList<QQuickItem*>& out)
{
    const auto children = item->childItems();
    for (QQuickItem* child : children) {
        // Rows are inline components, so their class name is the menu's;
        // the row names itself instead.
        if (child->objectName() == QLatin1String("powerRow")) {
            out.append(child);
        }
        collectPowerTiles(child, out);
    }
}

QList<QQuickItem*> powerTiles(QQuickItem* root)
{
    QList<QQuickItem*> tiles;
    collectPowerTiles(root, tiles);
    return tiles;
}

} // namespace

class TestPowerMenu : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // Same URI the real service registers, so PowerMenu's import resolves
        // to this fake without the file knowing.
        qmlRegisterTypesAndRevisions<FakeSessionHost>("Phosphor.Service.Session", 1);
    }

    void init()
    {
        m_engine = std::make_unique<QQmlEngine>();
        m_session = std::make_unique<FakeSessionHost>();
    }

    void cleanup()
    {
        m_menu.reset();
        // The window too: leaving the previous case's exposed QQuickWindow
        // alive across cases is order-dependence waiting to happen (the
        // root-context case would otherwise run under a stale window).
        m_window.reset();
        m_session.reset();
        m_engine.reset();
    }

    void compactDrawerGeometryFitsColumn()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();
        auto* column = m_menu->findChild<QQuickItem*>(QStringLiteral("powerColumn"));
        QVERIFY(column);
        QCOMPARE(m_menu->implicitWidth(), 200.0);
        QVERIFY(m_menu->implicitHeight() > 0.0);
        QCOMPARE(m_menu->implicitHeight(), column->implicitHeight());
    }

    void buildsOneTilePerAction()
    {
        buildMenu();
        // Six actions, six tiles. Twelve means the row delegates are each
        // instantiating the whole model again.
        QCOMPARE(powerTiles(m_menu.get()).size(), 6);
    }

    void focusesTheVisibleLockTile()
    {
        buildMenu();

        QQuickItem* focused = nullptr;
        const auto tiles = powerTiles(m_menu.get());
        for (QQuickItem* tile : tiles) {
            if (tile->hasActiveFocus()) {
                QVERIFY2(focused == nullptr, "more than one tile holds active focus");
                focused = tile;
            }
        }

        QVERIFY2(focused != nullptr, "no tile holds active focus; the menu opens with nothing selected");
        QCOMPARE(focused->property("label").toString(), QStringLiteral("Lock"));
        // The point of the test. A hidden tile can hold focus and still run
        // its action on Space, so asserting the label alone would not have
        // caught the bug this exists for.
        QVERIFY2(focused->isVisible(), "the focused tile is not visible");
        QVERIFY2(focused->property("primary").toBool(), "the focused tile is not the primary (filled) one");
    }

    // A pointer opens the menu with no row lit. The first key shows the selection and runs nothing.
    void aPointerLightsNoRow()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(false);
        const auto tiles = powerTiles(m_menu.get());
        const auto lit = [&tiles] {
            QStringList labels;
            for (QQuickItem* tile : tiles) {
                const auto* background = tile->property("background").value<QQuickItem*>();
                if (tile->hasActiveFocus() || background->property("color").value<QColor>().alpha() > 0) {
                    labels.append(tile->property("label").toString());
                }
            }
            return labels;
        };
        QVERIFY(m_menu->hasActiveFocus());
        // Longer than the fade of the fill.
        QTest::qWait(300);
        QCOMPARE(lit(), QStringList());

        QTest::keyClick(m_window.get(), Qt::Key_Space);
        QCOMPARE(m_session->totalActionCount(), 0);
        QTRY_COMPARE(lit(), QStringList{QStringLiteral("Lock")});
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QTRY_COMPARE(lit(), QStringList{QStringLiteral("Sleep")});
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(m_session->suspendCount, 1);
        QCOMPARE(m_session->totalActionCount(), 1);
    }

    // Enter runs the row that Tab reached, and not the row that was selected before.
    void enterRunsTheRowOfTab_data()
    {
        QTest::addColumn<bool>("keyboard");
        QTest::newRow("shortcut") << true;
        QTest::newRow("pointer") << false;
    }
    void enterRunsTheRowOfTab()
    {
        QFETCH(const bool, keyboard);
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(keyboard);
        QQuickItem* sleep = powerTiles(m_menu.get()).at(1);
        for (int press = 0; press < 3 && !sleep->hasActiveFocus(); ++press) {
            QTest::keyClick(m_window.get(), Qt::Key_Tab);
        }
        QVERIFY(sleep->hasActiveFocus());
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(m_session->suspendCount, 1);
        QCOMPARE(m_session->totalActionCount(), 1);
    }

    // The compositor sends a release and a press for each repeat of a held key.
    void aHeldSpaceIsOnePress_data()
    {
        QTest::addColumn<bool>("keyboard");
        QTest::addColumn<QString>("armed");
        QTest::newRow("pointer, Lock") << false << QString();
        QTest::newRow("shortcut, Restart") << true << QStringLiteral("reboot");
    }
    void aHeldSpaceIsOnePress()
    {
        QFETCH(const bool, keyboard);
        QFETCH(const QString, armed);
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(keyboard);
        const auto selected = [this] {
            return m_menu->property("selectedId").toString();
        };
        for (int step = 0; step < 8 && !armed.isEmpty() && selected() != armed; ++step) {
            QTest::keyClick(m_window.get(), Qt::Key_Down);
        }
        const auto send = [this](QEvent::Type type, bool repeat) {
            QKeyEvent event(type, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "), repeat);
            QCoreApplication::sendEvent(m_window.get(), &event);
        };
        send(QEvent::KeyPress, false);
        for (int repeat = 0; repeat < 4; ++repeat) {
            send(QEvent::KeyRelease, true);
            send(QEvent::KeyPress, true);
        }
        send(QEvent::KeyRelease, false);
        QCOMPARE(m_session->totalActionCount(), 0);
        QCOMPARE(m_menu->property("armed").toString(), armed);
    }

    // A press that leaves the row is not a click, and Space does not run that row after it.
    void aPressThatLeavesARowDoesNotChooseIt_data()
    {
        QTest::addColumn<bool>("keyboard");
        QTest::newRow("shortcut") << true;
        QTest::newRow("pointer") << false;
    }
    void aPressThatLeavesARowDoesNotChooseIt()
    {
        QFETCH(const bool, keyboard);
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(keyboard);
        const QQuickItem* sleep = powerTiles(m_menu.get()).at(1);
        const QPoint middle = sleep->mapToScene(QPointF(sleep->width() / 2, sleep->height() / 2)).toPoint();
        const QPoint away = middle + QPoint(0, 3 * qRound(sleep->height()));
        QTest::mousePress(m_window.get(), Qt::LeftButton, {}, middle);
        QTest::mouseMove(m_window.get(), away);
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, {}, away);
        QCOMPARE(m_session->totalActionCount(), 0);
        QTest::keyClick(m_window.get(), Qt::Key_Space);
        QCOMPARE(m_session->suspendCount, 0);
        QCOMPARE(m_session->totalActionCount(), keyboard ? 1 : 0);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("lock"));
    }

    void aMenuThatLosesTheKeyboardIsNotArmed()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();
        QTest::keyClick(m_window.get(), Qt::Key_R);
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("reboot"));
        QQuickItem other(m_window->contentItem());
        other.forceActiveFocus();
        QVERIFY(!m_menu->hasActiveFocus());
        QCOMPARE(m_menu->property("armed").toString(), QString());
    }

    void theRowOfBacktabHasItsRing()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(false);
        QTest::keyClick(m_window.get(), Qt::Key_Backtab, Qt::ShiftModifier);
        int rings = 0;
        for (const QQuickItem* tile : powerTiles(m_menu.get())) {
            if (tile->hasActiveFocus()) {
                QVERIFY(tile->property("visualFocus").toBool());
                ++rings;
            }
        }
        QCOMPARE(rings, 1);
    }

    void aShortcutLightsTheFirstRow()
    {
        buildMenu();
        QQuickItem* lock = powerTiles(m_menu.get()).first();
        QVERIFY(lock->hasActiveFocus());
        QTRY_VERIFY(lock->property("background").value<QQuickItem*>()->property("color").value<QColor>().alpha() > 0);
    }

    void tilesFollowLogindCapabilities()
    {
        // Nothing permitted: only the two actions that never consult logind.
        m_session->setAll(FakeSessionHost::Availability::No);
        buildMenu();

        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(visibleLabels(tiles), (QStringList{QStringLiteral("Lock"), QStringLiteral("Log out")}));

        // logind changes its mind while the menu is already up. The grid must
        // follow, which is what proves the per-action `available` closures
        // still register a binding dependency on the Can* properties.
        m_session->setAll(FakeSessionHost::Availability::Yes);
        QCOMPARE(visibleLabels(tiles).size(), 6);

        // And back. Challenge counts as offered, because SessionHost's own
        // gate accepts it.
        m_session->setAll(FakeSessionHost::Availability::NotApplicable);
        QCOMPARE(visibleLabels(tiles).size(), 2);
        m_session->setAll(FakeSessionHost::Availability::Challenge);
        QCOMPARE(visibleLabels(tiles).size(), 6);
    }

    // A press on a row that does nothing helps nobody, so a blocked action needs a host that tells who blocks it.
    void aBlockedActionShowsWhenTheHostCanTellWhy()
    {
        m_session->setAll(FakeSessionHost::Availability::Blocked);
        buildMenu();
        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(visibleLabels(tiles), (QStringList{QStringLiteral("Lock"), QStringLiteral("Log out")}));
        m_menu->setProperty("hostEnds", true);
        QCOMPARE(visibleLabels(tiles).size(), 6);

        QSignalSpy ends(m_menu.get(), SIGNAL(endRequested(QString)));
        QSignalSpy sleeps(m_menu.get(), SIGNAL(sleepRequested(QString)));
        for (QQuickItem* tile : tiles) {
            const QString label = tile->property("label").toString();
            if (label != QLatin1String("Sleep") && label != QLatin1String("Restart")) {
                continue;
            }
            QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            if (tile->property("isArmed").toBool()) {
                QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            }
        }
        QCOMPARE(ends.size(), 1);
        QCOMPARE(ends.first().first().toString(), QStringLiteral("reboot"));
        QCOMPARE(sleeps.size(), 1);
        QCOMPARE(sleeps.first().first().toString(), QStringLiteral("suspend"));
        QCOMPARE(m_session->totalActionCount(), 0);
    }

    // The transport does NOT create the menu the way the cases above do: it
    // calls beginCreate against the ENGINE ROOT context, not the component's
    // own creation context. A `pragma ComponentBehavior: Bound` anywhere in
    // the chain makes exactly that fail, with "Cannot instantiate bound
    // component outside its creation context" — and it fails SILENTLY, as a
    // null return the shell logs and skips, so the menu simply never appears.
    // That shipped once in shell.qml and cost every bar on the screen.
    void buildsFromTheEngineRootContextTheWayTheTransportDoes()
    {
        QQmlComponent component(m_engine.get(), QStringLiteral("Phosphor.Power"), QStringLiteral("PowerMenu"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        std::unique_ptr<QObject> object(component.beginCreate(m_engine->rootContext()));
        QVERIFY2(object != nullptr,
                 qPrintable(QStringLiteral("PowerMenu cannot be built against the engine root context, "
                                           "which is how the transport builds it: %1")
                                .arg(component.errorString())));
        object->setProperty("session", QVariant::fromValue(m_session.get()));
        component.completeCreate();
        QVERIFY(qobject_cast<QQuickItem*>(object.get()) != nullptr);
    }

    // The label-to-action mapping itself. Labels and visibility are pinned
    // elsewhere; without this a transposed action table (Lock tile wired to
    // powerOff) would pass every other case in the binary.
    void activatingATileRunsItsOwnAction()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();
        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(tiles.size(), 6);

        const QHash<QString, int FakeSessionHost::*> counters{
            {QStringLiteral("Sleep"), &FakeSessionHost::suspendCount},
            {QStringLiteral("Hibernate"), &FakeSessionHost::hibernateCount},
            {QStringLiteral("Lock"), &FakeSessionHost::lockCount},
            {QStringLiteral("Log out"), &FakeSessionHost::logoutCount},
            {QStringLiteral("Restart"), &FakeSessionHost::rebootCount},
            {QStringLiteral("Shut down"), &FakeSessionHost::powerOffCount},
        };

        int expectedTotal = 0;
        for (QQuickItem* tile : tiles) {
            const QString label = tile->property("label").toString();
            QVERIFY2(counters.contains(label), qPrintable(QStringLiteral("unmapped tile label '%1'").arg(label)));
            const int before = m_session.get()->*counters.value(label);
            // Drive the row's own activation signal — the seam pointer,
            // keyboard, and assistive tech all route through.
            QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            // Log out, Restart and Shut down arm on the first activation
            // and run on the second; the rest run at once.
            const bool destructive = label == QStringLiteral("Log out") || label == QStringLiteral("Restart")
                || label == QStringLiteral("Shut down");
            if (destructive) {
                QCOMPARE(m_session.get()->*counters.value(label), before);
                QVERIFY(tile->property("isArmed").toBool());
                QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            }
            ++expectedTotal;
            QCOMPARE(m_session.get()->*counters.value(label), before + 1);
            QCOMPARE(m_session->totalActionCount(), expectedTotal);
        }
    }

    // A host that asks the apps first gets the ID, and the session stays.
    void aHostCanEndTheSession()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();
        m_menu->setProperty("hostEnds", true);
        QSignalSpy ends(m_menu.get(), SIGNAL(endRequested(QString)));
        QSignalSpy sleeps(m_menu.get(), SIGNAL(sleepRequested(QString)));
        const QSignalSpy closes(m_menu.get(), SIGNAL(closeRequested()));
        const auto tiles = powerTiles(m_menu.get());
        for (QQuickItem* tile : tiles) {
            QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            if (tile->property("isArmed").toBool()) {
                QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
            }
        }
        QStringList ids;
        for (const QVariantList& end : ends) {
            ids.append(end.first().toString());
        }
        QCOMPARE(ids, (QStringList{QStringLiteral("logout"), QStringLiteral("reboot"), QStringLiteral("poweroff")}));
        QCOMPARE(closes.size(), 6);
        ids.clear();
        for (const QVariantList& sleep : sleeps) {
            ids.append(sleep.first().toString());
        }
        QCOMPARE(ids, (QStringList{QStringLiteral("suspend"), QStringLiteral("hibernate")}));
        // Lock has nobody to ask.
        QCOMPARE(m_session->totalActionCount(), 1);
        QCOMPARE(m_session->lockCount, 1);
    }

    void refreshesCapabilitiesOnConstruction()
    {
        buildMenu();
        // Exactly one: at construction. The menu refreshes again when a popout
        // host reports itself open, and there is no host here, so a second
        // refresh would mean something fires it unconditionally.
        QCOMPARE(m_session->refreshCount, 1);
    }

    void defaultExcludedActionsLeavesLockVisibleAndSelected()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();

        QVERIFY(m_menu->property("excludedActions").toStringList().isEmpty());
        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(visibleLabels(tiles),
                 (QStringList{QStringLiteral("Lock"), QStringLiteral("Sleep"), QStringLiteral("Hibernate"),
                              QStringLiteral("Log out"), QStringLiteral("Restart"), QStringLiteral("Shut down")}));
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("lock"));
        const auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Lock"));
        QVERIFY(focused.first()->isVisible());
    }

    void excludedActionsHidesSessionRowsAndKeepsTwoPressConfirmation()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(true, {QStringLiteral("lock"), QStringLiteral("logout")});

        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(visibleLabels(tiles),
                 (QStringList{QStringLiteral("Sleep"), QStringLiteral("Hibernate"), QStringLiteral("Restart"),
                              QStringLiteral("Shut down")}));
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));

        const auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());

        // Excluded shortcut keys do nothing and leave selection intact.
        QTest::keyClick(m_window.get(), Qt::Key_L);
        QTest::keyClick(m_window.get(), Qt::Key_O);
        QCOMPARE(m_session->lockCount, 0);
        QCOMPARE(m_session->logoutCount, 0);
        QCOMPARE(m_session->totalActionCount(), 0);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));

        // Arrow traversal walks only the remaining visible actions.
        QTest::keyClick(m_window.get(), Qt::Key_Up);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("hibernate"));
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("reboot"));
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));

        // Destructive actions keep two-press confirmation.
        QTest::keyClick(m_window.get(), Qt::Key_R);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("reboot"));
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("reboot"));
        QCOMPARE(m_session->rebootCount, 0);
        QTest::keyClick(m_window.get(), Qt::Key_R);
        QCOMPARE(m_session->rebootCount, 1);
        QCOMPARE(m_menu->property("armed").toString(), QString());

        QTest::keyClick(m_window.get(), Qt::Key_P);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("poweroff"));
        QCOMPARE(m_session->powerOffCount, 0);
        QTest::keyClick(m_window.get(), Qt::Key_P);
        QCOMPARE(m_session->powerOffCount, 1);
        QCOMPARE(m_menu->property("armed").toString(), QString());

        // Direct activation of excluded tiles neither selects nor runs them.
        int excludedChecked = 0;
        for (QQuickItem* tile : tiles) {
            const QString label = tile->property("label").toString();
            if (label == QLatin1String("Lock") || label == QLatin1String("Log out")) {
                QVERIFY(!tile->isVisible());
                QVERIFY(QMetaObject::invokeMethod(tile, "activated"));
                ++excludedChecked;
            }
        }
        QCOMPARE(excludedChecked, 2);
        QCOMPARE(m_session->lockCount, 0);
        QCOMPARE(m_session->logoutCount, 0);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));

        // Escape resets selection to the first visible action, not Lock.
        QTest::keyClick(m_window.get(), Qt::Key_Escape);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        QCOMPARE(m_menu->property("armed").toString(), QString());
    }

    void excludedActionsSelectsRebootWhenSleepUnavailable()
    {
        m_session->setCapabilities(FakeSessionHost::Availability::No, FakeSessionHost::Availability::No,
                                   FakeSessionHost::Availability::Yes, FakeSessionHost::Availability::Yes);
        buildMenu(true, {QStringLiteral("lock"), QStringLiteral("logout")});

        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(visibleLabels(tiles), (QStringList{QStringLiteral("Restart"), QStringLiteral("Shut down")}));
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("reboot"));

        const auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Restart"));
        QVERIFY(focused.first()->isVisible());

        // Enter on the initially selected destructive row arms first and runs on the second press.
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("reboot"));
        QCOMPARE(m_session->rebootCount, 0);
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QCOMPARE(m_session->rebootCount, 1);
        QCOMPARE(m_menu->property("armed").toString(), QString());
    }

    void dynamicallyExcludingArmedOrSelectedActionDisarmsAndUpdatesSelection()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu();
        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("lock"));

        // Excluding the currently selected action moves selection to the first remaining visible action.
        m_menu->setProperty("excludedActions", QStringList{QStringLiteral("lock"), QStringLiteral("logout")});
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        QCOMPARE(visibleLabels(tiles),
                 (QStringList{QStringLiteral("Sleep"), QStringLiteral("Hibernate"), QStringLiteral("Restart"),
                              QStringLiteral("Shut down")}));
        auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());

        // Arm Restart, then exclude it dynamically.
        QTest::keyClick(m_window.get(), Qt::Key_R);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("reboot"));
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("reboot"));

        m_menu->setProperty("excludedActions",
                            QStringList{QStringLiteral("lock"), QStringLiteral("logout"), QStringLiteral("reboot")});
        QCOMPARE(m_menu->property("armed").toString(), QString());
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        QCOMPARE(m_session->rebootCount, 0);
        focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());

        // Excluding every action clears selection and ignores keyboard input cleanly.
        m_menu->setProperty("excludedActions",
                            QStringList{QStringLiteral("lock"), QStringLiteral("suspend"), QStringLiteral("hibernate"),
                                        QStringLiteral("logout"), QStringLiteral("reboot"),
                                        QStringLiteral("poweroff")});
        QVERIFY(visibleLabels(tiles).isEmpty());
        QCOMPARE(m_menu->property("selectedId").toString(), QString());
        QCOMPARE(m_menu->property("armed").toString(), QString());
        QVERIFY(focusedTiles(tiles).isEmpty());
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QTest::keyClick(m_window.get(), Qt::Key_Return);
        QTest::keyClick(m_window.get(), Qt::Key_Space);
        QCOMPARE(m_session->totalActionCount(), 0);

        // Restoring an action selects and focuses it again.
        m_menu->setProperty("excludedActions",
                            QStringList{QStringLiteral("lock"), QStringLiteral("suspend"), QStringLiteral("hibernate"),
                                        QStringLiteral("logout"), QStringLiteral("reboot")});
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));
        focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Shut down"));
        QVERIFY(focused.first()->isVisible());
    }

    // An answer of logind can come while the user has the keyboard in the menu.
    void aNewCapabilityLeavesTheFocusInTheMenu()
    {
        using enum FakeSessionHost::Availability;
        m_session->setAll(Yes);
        buildMenu();
        const auto tiles = powerTiles(m_menu.get());
        const auto focusedLabel = [&tiles] {
            const auto focused = focusedTiles(tiles);
            return focused.size() == 1 && focused.first()->isVisible() ? focused.first()->property("label").toString()
                                                                       : QString();
        };
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QTest::keyClick(m_window.get(), Qt::Key_Down);
        QCOMPARE(focusedLabel(), QStringLiteral("Hibernate"));
        m_session->setCapabilities(No, Yes, Yes, No);
        QCOMPARE(focusedLabel(), QStringLiteral("Hibernate"));
        m_session->setCapabilities(No, No, Yes, No);
        QCOMPARE(focusedLabel(), QStringLiteral("Lock"));
        QCOMPARE(m_session->totalActionCount(), 0);
    }

    void pointerModeWithExcludedActionsLightsFirstRemainingRowOnFirstKey()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(false, {QStringLiteral("lock"), QStringLiteral("logout")});
        const auto tiles = powerTiles(m_menu.get());
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        QVERIFY(focusedTiles(tiles).isEmpty());

        // Excluded shortcut keys do nothing and do not turn on keyboard mode.
        QTest::keyClick(m_window.get(), Qt::Key_L);
        QTest::keyClick(m_window.get(), Qt::Key_O);
        QCOMPARE(m_session->totalActionCount(), 0);
        QVERIFY(!m_menu->property("keyboard").toBool());
        QVERIFY(focusedTiles(tiles).isEmpty());

        // First navigation key lights Sleep without invoking it.
        QTest::keyClick(m_window.get(), Qt::Key_Space);
        QCOMPARE(m_session->totalActionCount(), 0);
        const auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());
    }

    void asyncCapabilitiesSelectFirstVisibleWhenLockExcluded()
    {
        buildMenu(true, {QStringLiteral("lock"), QStringLiteral("logout")});
        const auto tiles = powerTiles(m_menu.get());
        QVERIFY(visibleLabels(tiles).isEmpty());
        QCOMPARE(m_menu->property("selectedId").toString(), QString());

        m_session->setAll(FakeSessionHost::Availability::Yes);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        const auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());
    }

    void sessionReassignmentReconcilesSelectionAndArming()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(true, {QStringLiteral("lock"), QStringLiteral("logout")});
        const auto tiles = powerTiles(m_menu.get());

        // Arm Restart on the initial session host.
        QTest::keyClick(m_window.get(), Qt::Key_R);
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("reboot"));
        QCOMPARE(m_menu->property("armed").toString(), QStringLiteral("reboot"));

        // Switch to a host where only Shut down is available.
        FakeSessionHost replacement;
        replacement.setCapabilities(FakeSessionHost::Availability::No, FakeSessionHost::Availability::No,
                                    FakeSessionHost::Availability::No, FakeSessionHost::Availability::Yes);
        const auto restoreSession = qScopeGuard([this] {
            m_menu->setProperty("session", QVariant::fromValue(m_session.get()));
        });
        m_menu->setProperty("session", QVariant::fromValue(&replacement));
        QCOMPARE(m_menu->property("armed").toString(), QString());
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("poweroff"));
        auto focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Shut down"));
        QVERIFY(focused.first()->isVisible());
        QCOMPARE(replacement.refreshCount, 0);

        // Clear session to null, then restore the original populated host.
        m_menu->setProperty("session", QVariant::fromValue<FakeSessionHost*>(nullptr));
        QVERIFY(visibleLabels(tiles).isEmpty());
        QCOMPARE(m_menu->property("selectedId").toString(), QString());
        QCOMPARE(m_menu->property("armed").toString(), QString());
        QVERIFY(focusedTiles(tiles).isEmpty());

        m_menu->setProperty("session", QVariant::fromValue(m_session.get()));
        QCOMPARE(m_menu->property("selectedId").toString(), QStringLiteral("suspend"));
        focused = focusedTiles(tiles);
        QCOMPARE(focused.size(), 1);
        QCOMPARE(focused.first()->property("label").toString(), QStringLiteral("Sleep"));
        QVERIFY(focused.first()->isVisible());
        QCOMPARE(m_session->refreshCount, 1);
    }

    void tabAndBacktabSkipExcludedRows()
    {
        m_session->setAll(FakeSessionHost::Availability::Yes);
        buildMenu(true, {QStringLiteral("lock"), QStringLiteral("logout")});
        const auto tiles = powerTiles(m_menu.get());

        struct Step
        {
            Qt::Key key = Qt::Key_unknown;
            Qt::KeyboardModifiers modifiers = Qt::NoModifier;
            QString expectedId;
            QString expectedLabel;
        };
        const QList<Step> steps{
            {Qt::Key_unknown, Qt::NoModifier, QStringLiteral("suspend"), QStringLiteral("Sleep")},
            {Qt::Key_Tab, Qt::NoModifier, QStringLiteral("hibernate"), QStringLiteral("Hibernate")},
            // Tab jumps over the excluded Log out row straight to Restart.
            {Qt::Key_Tab, Qt::NoModifier, QStringLiteral("reboot"), QStringLiteral("Restart")},
            {Qt::Key_Tab, Qt::NoModifier, QStringLiteral("poweroff"), QStringLiteral("Shut down")},
            {Qt::Key_Backtab, Qt::ShiftModifier, QStringLiteral("reboot"), QStringLiteral("Restart")},
            // Backtab jumps over the excluded Log out row straight to Hibernate.
            {Qt::Key_Backtab, Qt::ShiftModifier, QStringLiteral("hibernate"), QStringLiteral("Hibernate")},
            {Qt::Key_Backtab, Qt::ShiftModifier, QStringLiteral("suspend"), QStringLiteral("Sleep")},
        };

        for (const Step& step : steps) {
            if (step.key != Qt::Key_unknown) {
                QTest::keyClick(m_window.get(), step.key, step.modifiers);
            }
            QCOMPARE(m_menu->property("selectedId").toString(), step.expectedId);
            const auto focused = focusedTiles(tiles);
            QCOMPARE(focused.size(), 1);
            QCOMPARE(focused.first()->property("label").toString(), step.expectedLabel);
            QVERIFY(focused.first()->isVisible());
        }
    }

private:
    static QList<QQuickItem*> focusedTiles(const QList<QQuickItem*>& tiles)
    {
        QList<QQuickItem*> focused;
        for (QQuickItem* tile : tiles) {
            if (tile->hasActiveFocus()) {
                focused.append(tile);
            }
        }
        return focused;
    }

    static QStringList visibleLabels(const QList<QQuickItem*>& tiles)
    {
        QStringList labels;
        for (QQuickItem* tile : tiles) {
            if (tile->isVisible()) {
                labels.append(tile->property("label").toString());
            }
        }
        return labels;
    }

    // A real window so activeFocus resolves. Focus is window state, and
    // hasActiveFocus() is false for every item in a window-less tree, which
    // would make focusesTheVisibleLockTile fail for the wrong reason.
    void buildMenu(bool keyboard = true, const QStringList& excludedActions = {})
    {
        QQmlComponent component(m_engine.get(), QStringLiteral("Phosphor.Power"), QStringLiteral("PowerMenu"));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));

        QVariantMap initialProperties{
            {QStringLiteral("session"), QVariant::fromValue(m_session.get())},
            {QStringLiteral("keyboard"), keyboard},
        };
        if (!excludedActions.isEmpty()) {
            initialProperties.insert(QStringLiteral("excludedActions"), excludedActions);
        }

        std::unique_ptr<QObject> object(component.createWithInitialProperties(initialProperties));
        QVERIFY2(object != nullptr, qPrintable(component.errorString()));

        auto* item = qobject_cast<QQuickItem*>(object.get());
        QVERIFY(item != nullptr);
        object.release();
        m_menu.reset(item);

        m_window = std::make_unique<QQuickWindow>();
        m_menu->setParentItem(m_window->contentItem());
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }

    std::unique_ptr<QQmlEngine> m_engine;
    std::unique_ptr<FakeSessionHost> m_session;
    std::unique_ptr<QQuickItem> m_menu;
    std::unique_ptr<QQuickWindow> m_window;
};

QTEST_MAIN(TestPowerMenu)
#include "tst_powermenu.moc"
