// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QTest>

#include <algorithm>

namespace {

constexpr auto kOpenWith = R"(
    OpenWithDialog {
        objectName: "dialog"
        label: "Notes.txt"
        mimeType: "text/plain"
        typeText: "plain text document"
        _calmTime: 0
        apps: [
            { id: "t", name: "Text editor", icon: "" },
            { id: "c", name: "Camera", icon: "file:example.com/a.png" },
            { id: "b", name: "Browser", icon: "" },
            { id: "f", name: "Files", icon: "" },
            { id: "me", name: "messages", icon: "" },
            { id: "mu", name: "Music", icon: "" }
        ]
        onPicked: (id, always) => root.note("open", id, always)
        onRejected: root.note("rejected")
    }
)";

QVariantMap app(const char* id, const char* name)
{
    return {{u"id"_s, QLatin1String(id)}, {u"name"_s, QLatin1String(name)}, {u"icon"_s, QString()}};
}

} // namespace

class TestOpenWith : public QObject
{
    Q_OBJECT

    const TestHome m_home;

    /// The rows from the top. The list can also have one below its edge.
    static QStringList apps(const DialogScene& s)
    {
        QStringList names = s.buttons();
        for (const QString& other : {u"Clear"_s, u"Cancel"_s, u"Open"_s}) {
            names.removeAll(other);
        }
        std::ranges::sort(names, {}, [&s](const QString& name) {
            return DialogScene::centerOf(s.button(name)).y();
        });
        return names.first(std::min<qsizetype>(names.size(), 5));
    }

private Q_SLOTS:
    void thePickerOfTheDesign()
    {
        DialogScene s(kOpenWith);
        QCOMPARE(s.texts().first(), u"Open Notes.txt with"_s);
        QCOMPARE(s.texts().last(), u"Always use this app for text files"_s);
        QCOMPARE(s.dialog->width(), 440);
        QCOMPARE(apps(s), (QStringList{u"Browser"_s, u"Camera"_s, u"Files"_s, u"messages"_s, u"Music"_s}));
        QCOMPARE(s.warnings, QStringList());
    }

    void severalFilesOfOneType()
    {
        DialogScene s(kOpenWith);
        s.set("count", 3);
        QCOMPARE(s.texts().first(), u"Open 3 items with"_s);
        QCOMPARE(s.texts().last(), u"Always use this app for text files"_s);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The order is the same with each start, with a locale and with none, also for a name that two apps have.
    void theOrderOfTheApps()
    {
        DialogScene s(kOpenWith);
        s.set("apps",
              QVariantList{app("z", "beta"), app("n", "Notes"), app("y", "beta"), app("m", "notes"), app("x", "Beta"),
                           app("k", "Zoom"), app("a", "alpha"), app("t", "Tool 10"), app("s", "Tool 2"),
                           QVariantMap{{u"id"_s, u"e"_s}, {u"name"_s, u"Écran"_s}, {u"icon"_s, QString()}}});
        s.focus();
        for (int i = 0; i < 10; ++i) {
            s.key(Qt::Key_Return);
            s.key(Qt::Key_Down);
        }
        QStringList ids = s.asked();
        for (QString& id : ids) {
            id = id.section(u' ', 1, 1);
        }
        QCOMPARE(ids, (QStringList{u"a"_s, u"y"_s, u"z"_s, u"x"_s, u"e"_s, u"m"_s, u"n"_s, u"s"_s, u"t"_s, u"k"_s}));
    }

    void theKeysPickAnApp()
    {
        DialogScene s(kOpenWith);
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Down);
        s.key(Qt::Key_Up);
        s.key(Qt::Key_Return);
        for (int i = 0; i < 9; ++i) {
            s.key(Qt::Key_Down);
        }
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), (QStringList{u"open b false"_s, u"open c false"_s, u"open t false"_s}));
        // The last app shows inside the list.
        const QQuickItem* const last = s.button(u"Text editor"_s);
        QVERIFY(last);
        const QQuickItem* const list = s.named(u"apps"_s);
        QVERIFY(list);
        QVERIFY(list->contains(list->mapFromItem(last, QPointF(1, last->height() - 1))));
    }

    void theSearch()
    {
        DialogScene s(kOpenWith);
        s.focus();
        s.type(u"m"_s);
        QCOMPARE(apps(s), (QStringList{u"Camera"_s, u"messages"_s, u"Music"_s}));
        s.key(Qt::Key_Down);
        s.type(u"u"_s);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"open mu false"_s});
        s.type(u"x"_s);
        QCOMPARE(apps(s), QStringList());
        QVERIFY(s.texts().contains(u"No apps"_s));
        QVERIFY(!s.button(u"Open"_s)->isEnabled());
        s.key(Qt::Key_Return);
        s.click(u"Open"_s);
        QCOMPARE(s.asked().size(), 1);
        // Escape first clears the field.
        s.focus();
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked().size(), 1);
        QCOMPARE(apps(s).size(), 5);
        QVERIFY(s.button(u"Open"_s)->isEnabled());
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked().last(), u"rejected"_s);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The current app is the first one again, also when the one before still matches.
    void aLongerSearchStartsAgain()
    {
        DialogScene s(kOpenWith);
        s.set("apps", QVariantList{app("a", "Reader"), app("b", "Recorder")});
        s.focus();
        s.type(u"r"_s);
        s.key(Qt::Key_Down);
        s.type(u"e"_s);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"open a false"_s});
    }

    void thePointerPicksAnApp()
    {
        DialogScene s(kOpenWith);
        s.focus();
        s.click(u"Files"_s);
        QCOMPARE(s.asked(), QStringList());
        s.click(s.named(u"switch"_s));
        s.click(u"Open"_s);
        QCOMPARE(s.asked(), QStringList{u"open f true"_s});
    }

    /// Another program installs or removes an app while the dialog is open.
    void theCurrentAppStays()
    {
        DialogScene s(kOpenWith);
        s.focus();
        const QVariantMap archive = app("z", "Archive");
        s.set("apps", QVariantList{archive, app("b", "Browser"), app("c", "Camera")});
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Down);
        s.set("apps", QVariantList{archive, app("c", "Camera")});
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), (QStringList{u"open b false"_s, u"open c false"_s}));
        // It is gone. The user must first see which app is current now.
        s.set("_calmTime", 100000);
        s.set("apps", QVariantList{archive, app("b", "Browser")});
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().size(), 2);
        s.set("_calmTime", 0);
        QTRY_VERIFY(s.isCalm());
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().last(), u"open z false"_s);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The list of the apps gets new in two steps.
    void anEmptyListForAMoment()
    {
        DialogScene s(kOpenWith);
        s.focus();
        s.set("apps", QVariantList());
        s.set("_calmTime", 100000);
        s.set("apps", QVariantList{app("z", "Archive")});
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList());
    }

    /// The row of the list has a focus of its own, which is not the keyboard.
    void aNewListTakesNoFocus()
    {
        const QByteArray qml = QByteArray(kOpenWith) + "TextInput { objectName: \"other\" }";
        DialogScene s(qml.constData());
        auto* const other = s.window->findChild<QQuickItem*>(u"other"_s);
        s.focus();
        s.key(Qt::Key_Down);
        other->forceActiveFocus();
        s.set("apps", QVariantList{app("z", "Archive"), app("b", "Browser")});
        QVERIFY(other->hasActiveFocus());
    }

    /// The list does not go back to its start.
    void theCurrentAppStaysInView()
    {
        DialogScene s(kOpenWith);
        QVariantList many;
        for (int i = 10; i < 40; ++i) {
            many.append(app(qPrintable(QString::number(i)), qPrintable(u"App %1"_s.arg(i))));
        }
        s.set("apps", many);
        s.focus();
        for (int i = 0; i < 20; ++i) {
            s.key(Qt::Key_Down);
        }
        many.last() = app("x", "App 99");
        s.set("apps", many);
        const QQuickItem* const current = s.button(u"App 30"_s);
        QVERIFY(current);
        const QQuickItem* const list = s.named(u"apps"_s);
        QVERIFY(list->contains(list->mapFromItem(current, QPointF(1, 1))));
        QVERIFY(list->contains(list->mapFromItem(current, QPointF(1, current->height() - 1))));
    }

    void theTextForALink_data()
    {
        QTest::addColumn<QString>("type");
        QTest::addColumn<QString>("text");
        QTest::newRow("https") << u"x-scheme-handler/https"_s << u"Always use this app for web pages"_s;
        QTest::newRow("http") << u"x-scheme-handler/http"_s << u"Always use this app for web pages"_s;
        QTest::newRow("email") << u"x-scheme-handler/mailto"_s << u"Always use this app for email links"_s;
        QTest::newRow("other") << u"x-scheme-handler/httpsx"_s << u"Always use this app for this type of link"_s;
    }
    void theTextForALink()
    {
        QFETCH(QString, type);
        QFETCH(QString, text);
        DialogScene s(kOpenWith);
        s.set("mimeType", type);
        QCOMPARE(s.texts().last(), text);
        // A name of the system does not come in its place.
        s.set("typeText", type);
        QCOMPARE(s.texts().last(), text);
        QCOMPARE(s.warnings, QStringList());
    }

    void theTextOfTheSwitch()
    {
        DialogScene s(kOpenWith);
        s.click(s.named(u"switch"_s));
        s.set("mimeType", u"application/pdf"_s);
        s.set("typeText", u"PDF document"_s);
        QCOMPARE(s.texts().last(), u"Always use this app for the type \"PDF document\""_s);
        s.set("typeText", QString());
        QCOMPARE(s.texts().last(), u"Always use this app for this type of file"_s);
        s.set("mimeType", u"application/octet-stream"_s);
        QVERIFY(!s.named(u"switch"_s));
        // Several types have no default app in common.
        s.set("mimeType", QString());
        QVERIFY(!s.named(u"switch"_s));
        s.focus();
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"open b false"_s});
    }

    /// The value comes from a file of another program. It loads no address.
    void anAddressIsNoIcon()
    {
        DialogScene s(kOpenWith);
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            QVERIFY(!item->property("source").toString().contains(u"example.com"_s));
        }
        QVERIFY(s.named(u"noIcon"_s));
    }

    void aScreenReaderGetsTheCurrentApp()
    {
        DialogScene s(kOpenWith);
        s.focus();
        s.key(Qt::Key_Down);
        const QAccessibleInterface* const field = QAccessible::queryAccessibleInterface(s.window->activeFocusItem());
        QVERIFY(field);
        QCOMPARE(field->text(QAccessible::Name), u"Search apps"_s);
        QCOMPARE(field->text(QAccessible::Description), u"Camera"_s);
    }
};

QTEST_MAIN(TestOpenWith)
#include "test_openwith.moc"
