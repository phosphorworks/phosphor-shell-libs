// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// SessionHold: its text for each kind of holder, and the keys. "Anyway" can lose the work of the user, so it runs only
// from its own button.

#include <QFont>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

#include <memory>

namespace {

QVariantMap holder(const QString& name, const QString& reason = {}, bool system = false)
{
    return {{QStringLiteral("name"), name}, {QStringLiteral("reason"), reason}, {QStringLiteral("system"), system}};
}

QQuickItem* itemNamed(QQuickItem* top, const QString& name)
{
    const auto children = top->childItems();
    for (QQuickItem* child : children) {
        if (child->objectName() == name) {
            return child;
        }
        if (QQuickItem* found = itemNamed(child, name)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

class TestSessionHold : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // In the titles here, "<" and ">" are the characters that keep the direction of a name inside it.
    void theTitleNamesTheHolders_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QVariantList>("holders");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("reason");

        const QString logout = QStringLiteral("logout");
        const QString reboot = QStringLiteral("reboot");
        const QVariantMap notes = holder(QStringLiteral("Notes"));
        const QVariantMap mail = holder(QStringLiteral("Mail"));
        const QVariantMap updater = holder(QStringLiteral("Updater"), QStringLiteral("Installs updates"), true);
        const QVariantMap backup = holder(QStringLiteral("Backup"), {}, true);
        const QString installs = QStringLiteral("Installs updates");
        const QString none;
        QTest::newRow("an app") << logout << QVariantList{notes} << QStringLiteral("<Notes> has unsaved work") << none;
        QTest::newRow("two apps") << logout << QVariantList{notes, mail}
                                  << QStringLiteral("<Notes> and 1 more app have unsaved work") << none;
        QTest::newRow("three apps") << logout << QVariantList{notes, mail, mail}
                                    << QStringLiteral("<Notes> and 2 more apps have unsaved work") << none;
        QTest::newRow("a reason") << logout
                                  << QVariantList{holder(QStringLiteral("Burner"), QStringLiteral("Writes a disc"))}
                                  << QStringLiteral("<Burner> is blocking the logout")
                                  << QStringLiteral("Writes a disc");
        QTest::newRow("a program without a reason") << QStringLiteral("poweroff") << QVariantList{backup}
                                                    << QStringLiteral("<Backup> is blocking the shutdown") << none;
        QTest::newRow("a program and an app")
            << reboot << QVariantList{updater, notes}
            << QStringLiteral("<Updater> and 1 more app are blocking the restart") << installs;
        QTest::newRow("two programs") << reboot << QVariantList{updater, backup}
                                      << QStringLiteral("<Updater> and 1 other are blocking the restart") << installs;
        QTest::newRow("two programs and an app")
            << reboot << QVariantList{updater, backup, notes}
            << QStringLiteral("<Updater> and 2 others are blocking the restart") << installs;
        QTest::newRow("an app without a name")
            << logout << QVariantList{holder(QStringLiteral("  "), QStringLiteral(" "))}
            << QStringLiteral("An app has unsaved work") << none;
        QTest::newRow("a program without a name") << reboot << QVariantList{holder({}, {}, true)}
                                                  << QStringLiteral("A program is blocking the restart") << none;
        QTest::newRow("a name like a place in the text")
            << logout << QVariantList{holder(QStringLiteral("%1 %n")), mail, mail}
            << QStringLiteral("<%1 %n> and 2 more apps have unsaved work") << none;
        QTest::newRow("line breaks") << reboot
                                     << QVariantList{holder(QStringLiteral("A\n\nB"), QStringLiteral("C\n\n\nD"))}
                                     << QStringLiteral("<A B> is blocking the restart") << QStringLiteral("C D");
        QTest::newRow("letters that do not show")
            << reboot
            << QVariantList{holder(QStringLiteral("No\u202Etes\u200B"), QStringLiteral("\u2066C") + QChar(0x07))}
            << QStringLiteral("<Notes> is blocking the restart") << QStringLiteral("C");
        QTest::newRow("a name that does not show")
            << logout << QVariantList{holder(QStringLiteral("\u200B\u200D\u202E\u3164"))}
            << QStringLiteral("An app has unsaved work") << none;
        // A letter that needs two units of the text stays whole at the limit.
        const QString face = QStringLiteral("\U0001F600");
        QTest::newRow("long texts") << reboot
                                    << QVariantList{holder(face.repeated(80), QString(2000, QLatin1Char('r')))}
                                    << QString(QLatin1Char('<') + face.repeated(59)
                                               + QStringLiteral("…> is blocking the restart"))
                                    << QString(QString(199, QLatin1Char('r')) + QStringLiteral("…"));
    }
    void theTitleNamesTheHolders()
    {
        QFETCH(const QString, action);
        QFETCH(const QVariantList, holders);
        QFETCH(QString, title);
        title.replace(u'<', QChar(0x2068)).replace(u'>', QChar(0x2069));
        QFETCH(const QString, reason);
        const auto card = make(QStringLiteral("SessionHold"), action, holders);
        QVERIFY(card);
        QCOMPARE(card->property("title").toString(), title);
        QCOMPARE(card->property("text").toString(), reason);
    }

    void theButtonNamesTheAction_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("logout") << QStringLiteral("Log out anyway");
        QTest::newRow("reboot") << QStringLiteral("Restart anyway");
        QTest::newRow("poweroff") << QStringLiteral("Shut down anyway");
    }
    void theButtonNamesTheAction()
    {
        QFETCH(const QString, text);
        const auto card = make(QStringLiteral("SessionHold"), QString::fromLatin1(QTest::currentDataTag()), {});
        QVERIFY(card);
        QCOMPARE(card->property("acceptText").toString(), text);
    }

    // The accessible description has the reason, and then what Return does.
    void theDescriptionTellsWhatReturnDoes_data()
    {
        QTest::addColumn<QString>("reason");
        QTest::addColumn<QString>("description");
        const QString cancel = QStringLiteral("Press Return to cancel.");
        QTest::newRow("no reason") << QString() << cancel;
        QTest::newRow("a reason") << QStringLiteral("Writes a disc")
                                  << QString(QStringLiteral("Writes a disc. ") + cancel);
        QTest::newRow("a sentence") << QStringLiteral("Writes a disc.")
                                    << QString(QStringLiteral("Writes a disc. ") + cancel);
    }
    void theDescriptionTellsWhatReturnDoes()
    {
        QFETCH(const QString, reason);
        QFETCH(const QString, description);
        const auto card =
            make(QStringLiteral("SessionHold"), QStringLiteral("logout"), {holder(QStringLiteral("Notes"), reason)});
        QVERIFY(card);
        const QObject* accessible = nullptr;
        const auto children = card->children();
        for (const QObject* child : children) {
            if (child->inherits("QQuickAccessibleAttached")) {
                accessible = child;
            }
        }
        QVERIFY(accessible);
        QCOMPARE(accessible->property("description").toString(), description);
    }

    void onlyItsOwnButtonGoesOn()
    {
        const auto surface =
            make(QStringLiteral("SessionHoldSurface"), QStringLiteral("logout"), {holder(QStringLiteral("Notes"))});
        QVERIFY(surface);
        QQuickWindow window;
        window.resize(900, 600);
        surface->setParentItem(window.contentItem());
        surface->setSize(QSizeF(900, 600));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QSignalSpy anyway(surface.get(), SIGNAL(accepted()));
        const QSignalSpy cancel(surface.get(), SIGNAL(rejected()));
        QQuickItem* const card = itemNamed(surface.get(), QStringLiteral("sessionHold"));
        QVERIFY(card);
        QTRY_VERIFY(card->hasActiveFocus());
        // The buttons, by the name that DialogCard gives them, and only with the ring.
        const auto focused = [&window] {
            const QQuickItem* item = window.activeFocusItem();
            return item && item->property("visualFocus").toBool() ? item->objectName() : QString();
        };

        QTest::keyClick(&window, Qt::Key_Space);
        QCOMPARE(anyway.size() + cancel.size(), 0);
        QTest::keyClick(&window, Qt::Key_Return);
        QTest::keyClick(&window, Qt::Key_Enter);
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(cancel.size(), 3);

        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(focused(), QStringLiteral("accept"));
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(cancel.size(), 4);
        QCOMPARE(anyway.size(), 0);
        QTest::keyClick(&window, Qt::Key_Return);
        QTest::keyClick(&window, Qt::Key_Space);
        QCOMPARE(anyway.size(), 2);

        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(focused(), QStringLiteral("reject"));
        QTest::keyClick(&window, Qt::Key_Return);
        QTest::keyClick(&window, Qt::Key_Space);
        QCOMPARE(cancel.size(), 6);
        QCOMPARE(anyway.size(), 2);

        // The holders change while "anyway" has the keyboard: it stays there, and nothing runs.
        QTest::keyClick(&window, Qt::Key_Tab, Qt::ShiftModifier);
        QCOMPARE(focused(), QStringLiteral("accept"));
        surface->setProperty("holders", QVariantList{holder(QStringLiteral("Mail")), holder(QStringLiteral("Notes"))});
        QCOMPARE(focused(), QStringLiteral("accept"));
        QCOMPARE(anyway.size(), 2);

        // The shade cancels, and the card does not let a click through.
        QTest::mouseClick(&window, Qt::LeftButton, {}, QPoint(10, 10));
        QCOMPARE(cancel.size(), 7);
        QTest::mouseClick(&window, Qt::LeftButton, {}, card->mapToScene(QPointF(8, 8)).toPoint());
        QCOMPARE(cancel.size(), 7);
        QCOMPARE(anyway.size(), 2);
    }

    // The card stays inside a window that is narrower than it is.
    void theCardFitsANarrowScreen()
    {
        const auto surface =
            make(QStringLiteral("SessionHoldSurface"), QStringLiteral("poweroff"), {holder(QStringLiteral("Notes"))});
        QVERIFY(surface);
        surface->setSize(QSizeF(300, 600));
        const QQuickItem* const card = itemNamed(surface.get(), QStringLiteral("sessionHold"));
        QVERIFY(card);
        QVERIFY(card->x() > 0);
        QVERIFY(card->x() + card->width() < 300);
        for (const QString& name : {QStringLiteral("accept"), QStringLiteral("reject")}) {
            const QQuickItem* const button = itemNamed(surface.get(), name);
            QVERIFY(button);
            const qreal left = button->mapToItem(card, QPointF()).x();
            QVERIFY(left >= 0);
            QVERIFY(left + button->width() <= card->width());
        }
    }

    // With the largest text, each button stays inside the card and does not cover the other one.
    void theTextSizeOfTheUser()
    {
        const auto surface =
            make(QStringLiteral("SessionHoldSurface"), QStringLiteral("poweroff"), {holder(QStringLiteral("Notes"))});
        QVERIFY(surface);
        // Without a window, Qt does not lay out the card again.
        QQuickWindow window;
        window.resize(900, 900);
        surface->setParentItem(window.contentItem());
        surface->setSize(QSizeF(900, 900));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QQuickItem* const card = itemNamed(surface.get(), QStringLiteral("sessionHold"));
        QVERIFY(card);
        const QQuickItem* const title = itemNamed(surface.get(), QStringLiteral("title"));
        QVERIFY(title);
        const auto titleSize = [title] {
            return title->property("font").value<QFont>().pixelSize();
        };
        const int normal = titleSize();
        surface->setProperty("textScale", 3);
        QCOMPARE(titleSize(), 3 * normal);
        const QQuickItem* const accept = itemNamed(surface.get(), QStringLiteral("accept"));
        const QQuickItem* const reject = itemNamed(surface.get(), QStringLiteral("reject"));
        QVERIFY(accept && reject);
        const auto placeOf = [card](const QQuickItem* button) {
            return button->mapRectToItem(card, button->boundingRect());
        };
        const auto fits = [&] {
            const QRectF inside(0, 0, card->width(), card->height());
            return inside.contains(placeOf(accept)) && inside.contains(placeOf(reject))
                && !placeOf(accept).intersects(placeOf(reject));
        };
        QTRY_VERIFY(fits());
    }

private:
    std::unique_ptr<QQuickItem> make(const QString& type, const QString& action, const QVariantList& holders)
    {
        QQmlComponent component(&m_engine, QStringLiteral("Phosphor.Power"), type);
        std::unique_ptr<QObject> object(component.createWithInitialProperties(
            {{QStringLiteral("action"), action}, {QStringLiteral("holders"), holders}}));
        if (!object) {
            qWarning().noquote() << component.errorString();
        }
        auto* const item = qobject_cast<QQuickItem*>(object.get());
        if (item) {
            (void)object.release();
        }
        return std::unique_ptr<QQuickItem>(item);
    }

    QQmlEngine m_engine;
};

QTEST_MAIN(TestSessionHold)
#include "tst_sessionhold.moc"
