// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <QTest>

#include <tuple>

namespace {

constexpr auto kLocation = R"(
    LinkToLocationDialog {
        objectName: "dialog"
        _calmTime: 0
        onAddRequested: (name, address) => root.note("add", name, address)
        onFolderRequested: root.note("folder")
        onRejected: root.note("rejected")
    }
    TextInput { objectName: "other" }
)";

QString errorOf(const DialogScene& s, const QString& field)
{
    return s.named(field)->property("errorText").toString();
}

} // namespace

class TestNewLink : public QObject
{
    Q_OBJECT

    const TestHome m_home;

private Q_SLOTS:
    void aLinkToAnApp()
    {
        DialogScene s(R"(
            LinkToAppDialog {
                objectName: "dialog"
                _calmTime: 0
                apps: [{ id: "f", name: "Files" }, { id: "b", name: "Browser" }]
                onPicked: (id, always) => root.note("link", id, always)
                onRejected: root.note("rejected")
            }
        )");
        QCOMPARE(s.texts().first(), u"Link to an app"_s);
        QVERIFY(!s.named(u"switch"_s));
        s.focus();
        s.key(Qt::Key_Return);
        // A second press makes no second link.
        s.click(u"Files"_s);
        s.click(u"Add"_s);
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked(), (QStringList{u"link b false"_s, u"rejected"_s}));
        QCOMPARE(s.warnings, QStringList());
    }

    /// For example a full disk. FileTasks tells it, and the dialog does not wait without end.
    void anAppLinkThatIsNotMade()
    {
        DialogScene s(R"(
            LinkToAppDialog {
                objectName: "dialog"
                _calmTime: 0
                apps: [{ id: "f", name: "Files" }, { id: "b", name: "Browser" }]
                onPicked: id => root.note("link", id)
                onRejected: root.note("rejected")
            }
        )");
        const QStringList before = s.texts();
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"link b"_s});
        QVERIFY(!s.button(u"Add"_s)->isEnabled());
        QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, QString()));
        QVERIFY(s.button(u"Add"_s)->isEnabled());
        QCOMPARE(s.texts(), before);
        // The user can select another app, and can also find none.
        s.click(u"Files"_s);
        s.click(u"Add"_s);
        QCOMPARE(s.asked(), (QStringList{u"link b"_s, u"link f"_s}));
        QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, QString()));
        s.type(u"zz"_s);
        QVERIFY(!s.button(u"Add"_s)->isEnabled());
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().size(), 2);
        QCOMPARE(s.warnings, QStringList());
    }

    void aLinkToALocation()
    {
        DialogScene s(kLocation);
        s.focus();
        s.type(u" Studio server "_s);
        s.key(Qt::Key_Tab);
        s.type(u" https:x "_s);
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"add Studio server https:x"_s});
        // The app makes the link now. A second press makes no second one, and the button shows that.
        QVERIFY(!s.button(u"Add"_s)->isEnabled());
        s.key(Qt::Key_Return);
        s.click(u"Add"_s);
        s.click(u"Select a folder"_s);
        s.type(u"x"_s);
        QCOMPARE(s.asked().size(), 1);
        QCOMPARE(s.dialog->property("name").toString(), u" Studio server "_s);
        QCOMPARE(s.dialog->property("address").toString(), u" https:x "_s);
        // FileTasks tells the fault, and the user can try again.
        QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, QString()));
        QCOMPARE(errorOf(s, u"name"_s) + errorOf(s, u"address"_s), QString());
        QVERIFY(s.button(u"Add"_s)->isEnabled());
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked().size(), 2);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked().last(), u"rejected"_s);
        QCOMPARE(s.warnings, QStringList());
    }

    void whatIsNotValid_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("address");
        QTest::addColumn<QString>("nameError");
        QTest::addColumn<QString>("addressError");
        const QString address = u"Type a web address or a folder"_s;
        QTest::newRow("no name") << u" "_s << u"/srv"_s << u"Type a name"_s << QString();
        QTest::newRow("slash") << u"a/b"_s << u"/srv"_s << u"A name cannot contain /"_s << QString();
        QTest::newRow("no address") << u"a"_s << u" "_s << QString() << address;
        QTest::newRow("nothing") << QString() << QString() << u"Type a name"_s << address;
    }

    void whatIsNotValid()
    {
        QFETCH(const QString, name);
        QFETCH(const QString, address);
        QFETCH(const QString, nameError);
        QFETCH(const QString, addressError);
        DialogScene s(kLocation);
        s.set("name", name);
        s.set("address", address);
        s.focus();
        const qreal height = s.dialog->height();
        s.click(u"Add"_s);
        QCOMPARE(s.asked(), QStringList());
        QCOMPARE(errorOf(s, u"name"_s), nameError);
        QCOMPARE(errorOf(s, u"address"_s), addressError);
        // The first field with an error has the keyboard, and the card has room for the text.
        QVERIFY(s.named(nameError.isEmpty() ? u"address"_s : u"name"_s)->hasActiveFocus());
        QVERIFY(s.dialog->height() > height);
        s.set("name", u"good"_s);
        s.set("address", u"/good"_s);
        QCOMPARE(errorOf(s, u"name"_s) + errorOf(s, u"address"_s), QString());
        QCOMPARE(s.dialog->height(), height);
        s.click(u"Add"_s);
        QCOMPARE(s.asked(), QStringList{u"add good /good"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    void theAppRefusesIt()
    {
        DialogScene s(kLocation);
        s.set("name", u"Studio server"_s);
        s.set("address", u"studio"_s);
        s.focus();
        for (const auto& [problem, field, text] :
             {std::tuple{u"address"_s, u"address"_s, u"Type a web address or a folder"_s},
              std::tuple{u"name"_s, u"name"_s, u"The disk does not accept the name"_s}}) {
            s.key(Qt::Key_Return);
            // The error before is not true for the new try.
            QCOMPARE(errorOf(s, u"name"_s) + errorOf(s, u"address"_s), QString());
            QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, problem));
            s.settle();
            QCOMPARE(errorOf(s, field), text);
            QVERIFY(s.named(field)->hasActiveFocus());
        }
        QCOMPARE(s.asked().size(), 2);
        // A late answer takes the keyboard from no other item.
        auto* const other = s.window->findChild<QQuickItem*>(u"other"_s);
        other->forceActiveFocus(Qt::TabFocusReason);
        QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, u"address"_s));
        QVERIFY(other->hasActiveFocus());
    }

    /// For example a full disk. FileTasks tells it, so the dialog shows no sentence, and the user can try again.
    void anotherFailure()
    {
        DialogScene s(kLocation);
        s.set("name", u"Work"_s);
        s.set("address", u"/home/maya/Work"_s);
        s.focus();
        s.key(Qt::Key_Return);
        const QStringList before = s.texts();
        const QStringList one{u"add Work /home/maya/Work"_s};
        s.click(u"Add"_s);
        QCOMPARE(s.asked(), one);
        for (const QString& problem : {QString(), u"diskFull"_s}) {
            QMetaObject::invokeMethod(s.dialog, "showProblem", Q_ARG(QString, problem));
            s.settle();
            QCOMPARE(s.texts(), before);
            QCOMPARE(errorOf(s, u"name"_s) + errorOf(s, u"address"_s), QString());
            QCOMPARE(s.dialog->property("name").toString(), u"Work"_s);
            QVERIFY(!s.named(u"name"_s)->property("readOnly").toBool());
            s.click(u"Add"_s);
            QCOMPARE(s.asked().last(), one.first());
        }
        QCOMPARE(s.asked().size(), 3);
        QCOMPARE(s.warnings, QStringList());
    }

    void aFolderFromThePicker()
    {
        DialogScene s(kLocation);
        s.set("name", u"Work"_s);
        s.click(u"Add"_s);
        s.click(u"Select a folder"_s);
        QCOMPARE(s.asked(), QStringList{u"folder"_s});
        s.set("address", u"/home/maya/Work"_s);
        QCOMPARE(errorOf(s, u"address"_s), QString());
        s.click(u"Add"_s);
        QCOMPARE(s.asked().last(), u"add Work /home/maya/Work"_s);
    }

    /// The app opens a window for each request.
    void aDoubleClickAsksForOneFolder()
    {
        DialogScene s(kLocation);
        QTRY_VERIFY(s.isCalm());
        s.dialog->setProperty("_calmTime", 60'000);
        s.click(u"Select a folder"_s);
        s.click(u"Select a folder"_s);
        QCOMPARE(s.asked(), QStringList{u"folder"_s});
        // The user closed that window, and wants another one.
        s.dialog->setProperty("_calmTime", 0);
        QTRY_VERIFY(s.isCalm());
        s.click(u"Select a folder"_s);
        QCOMPARE(s.asked().size(), 2);
    }

    void theOrderOfTab()
    {
        DialogScene s(kLocation);
        s.focus();
        QStringList order;
        for (int i = 0; i < 5; ++i) {
            const QQuickItem* const item = s.window->activeFocusItem();
            order.append(item->objectName().isEmpty() ? item->property("text").toString() : item->objectName());
            s.key(Qt::Key_Tab);
        }
        QCOMPARE(order, (QStringList{u"name"_s, u"address"_s, u"Select a folder"_s, u"reject"_s, u"accept"_s}));
    }
};

QTEST_MAIN(TestNewLink)
#include "test_newlink.moc"
