// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <PhosphorShellDesktop/IconKind.h>

#include <QAccessible>
#include <QDateTime>
#include <QKeyEvent>
#include <QTest>

#include <utility>
#include <vector>

namespace IconKind = PhosphorShellDesktop::IconKind;

namespace {

constexpr auto kConflict = R"(
    NameConflictDialog {
        objectName: "dialog"
        canReplace: true
        _calmTime: 0
        onSkipRequested: (question, forAll) => root.note("skip", question, forAll)
        onKeepBothRequested: (question, forAll) => root.note("keep", question, forAll)
        onReplaceRequested: (question, forAll) => root.note("replace", question, forAll)
    }
)";

constexpr auto kNoTrash = R"(
    NoTrashDialog {
        objectName: "dialog"
        label: "Notes.txt"
        onAccepted: root.note("closed")
        onRejected: root.note("rejected")
    }
)";

constexpr auto kEmpty = R"(
    EmptyTrashDialog {
        objectName: "dialog"
        list: ({ id: 7, count: 3 })
        _calmTime: 0
        onEmptyRequested: listId => root.note("empty", listId)
        onRejected: root.note("rejected")
    }
)";

qint64 nanoseconds(const char* time)
{
    return QDateTime::fromString(QLatin1String(time), u"yyyy-MM-dd hh:mm"_s).toMSecsSinceEpoch() * 1'000'000;
}

QVariantMap facts(const char* place, qint64 size, const char* time, bool isNewer = false, int kind = IconKind::File,
                  bool isSymlink = false)
{
    return {{u"place"_s, QLatin1String(place)}, {u"kind"_s, kind},      {u"isSymlink"_s, isSymlink}, {u"size"_s, size},
            {u"modified"_s, nanoseconds(time)}, {u"isNewer"_s, isNewer}};
}

QVariantMap conflict(int question = 5, int others = 2, const QString& label = u"Notes.txt"_s)
{
    return {{u"question"_s, question},
            {u"label"_s, label},
            {u"existing"_s, facts("Desktop", 640, "2026-12-10 08:31")},
            {u"incoming"_s, facts("Documents", 702, "2026-12-10 09:15", true)},
            {u"others"_s, others}};
}

/// As the files service gives it: a size that is not known is 0.
QVariantMap trash(int id, int count, double size = -1)
{
    return {{u"id"_s, id}, {u"count"_s, count}, {u"size"_s, qMax(0.0, size)}, {u"isSizeKnown"_s, size >= 0}};
}

} // namespace

class TestDialogs : public QObject
{
    Q_OBJECT

    const TestHome m_home;

private Q_SLOTS:
    /// A name that starts from right to left does not turn the sentence around, and its ending stays with it.
    void theDirectionOfANameInATitle()
    {
        const QString name = u"\u05D0\u05D1.txt"_s;
        const QString shown = u'\u2068' + name + u'\u2069';
        DialogScene noTrash(kNoTrash);
        noTrash.set("label", name);
        QCOMPARE(noTrash.dialog->property("title").toString(), shown + u" cannot go to the trash"_s);
        DialogScene same(kConflict);
        same.set("conflict",
                 QVariantMap{{u"question"_s, 1},
                             {u"label"_s, name},
                             {u"existing"_s, QVariantMap{{u"place"_s, u"Work"_s}}},
                             {u"incoming"_s, QVariantMap{{u"place"_s, u"Documents"_s}}}});
        QVERIFY(same.dialog->property("title").toString().startsWith(shown + u" is already "_s));
    }

    void init()
    {
        QLocale::setDefault(QLocale::c());
    }

    // ── A name that is taken ────────────────────────────────────────────────

    void theConflictOfTheDesign()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        QCOMPARE(s.texts(),
                 (QStringList{u"Notes.txt is already on the desktop"_s, u"Desktop"_s, u"640 B"_s, u"2026-12-10 08:31"_s,
                              u"Documents"_s, u"Newer"_s, u"702 B"_s, u"2026-12-10 09:15"_s,
                              u"The same for the next 2 files"_s}));
        QCOMPARE(s.buttons(), (QStringList{u"Replace"_s, u"Skip"_s, u"Keep both"_s}));
        QCOMPARE(s.dialog->width(), 460);
        QCOMPARE(s.warnings, QStringList());
    }

    void theKeysOfTheConflictChangeNoFile()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked(), (QStringList{u"keep 5 false"_s, u"skip 5 false"_s}));
    }

    void eachAnswerCountsForTheQuestion()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        QTRY_VERIFY(s.isCalm());
        s.click(u"Replace"_s);
        s.click(u"Skip"_s);
        s.click(u"Keep both"_s);
        s.click(s.named(u"switch"_s));
        s.click(u"Replace"_s);
        s.click(u"Skip"_s);
        s.click(u"Keep both"_s);
        QCOMPARE(s.asked(),
                 (QStringList{u"replace 5 false"_s, u"skip 5 false"_s, u"keep 5 false"_s, u"replace 5 true"_s,
                              u"skip 5 true"_s, u"keep 5 true"_s}));
    }

    /// "The same for the next files" is a new decision in each question.
    void aNewQuestionStartsAgain()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        s.focus();
        s.click(s.named(u"switch"_s));
        s.button(u"Replace"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("conflict", conflict(6, 1, u"Plan.txt"_s));
        QTRY_VERIFY(s.isCalm());
        QCOMPARE(s.texts().first(), u"Plan.txt is already on the desktop"_s);
        QCOMPARE(s.texts().last(), u"The same for the next file"_s);
        // The card has the keyboard, and not the button of the question before.
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"keep 6 false"_s});
    }

    /// The last file has no next one.
    void theLastFileHasNoSwitch()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict(6, 0));
        QTRY_VERIFY(s.isCalm());
        QVERIFY(!s.named(u"switch"_s));
        s.click(u"Replace"_s);
        QCOMPARE(s.asked(), QStringList{u"replace 6 false"_s});
    }

    /// The second click of a double click does not replace the next file.
    void aDoubleClickReplacesOneFile()
    {
        DialogScene s(kConflict);
        s.set("_calmTime", 100000);
        s.set("conflict", conflict(6));
        s.click(u"Replace"_s);
        QCOMPARE(s.asked(), QStringList());
        s.click(u"Keep both"_s);
        QCOMPARE(s.asked(), QStringList{u"keep 6 false"_s});
        s.set("_calmTime", 0);
        QTRY_VERIFY(s.isCalm());
        s.click(u"Replace"_s);
        QCOMPARE(s.asked().last(), u"replace 6 false"_s);
    }

    void withoutReplace()
    {
        DialogScene s(kConflict);
        s.set("canReplace", false);
        s.set("conflict", conflict());
        QCOMPARE(s.buttons(), (QStringList{u"Skip"_s, u"Keep both"_s}));
    }

    /// One of the two files changed while the question was open, so the question comes again with new data.
    void theSameFileAgain()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        s.click(u"Replace"_s);
        s.set("_calmTime", 100000);
        QVariantMap changed = conflict(6);
        changed[u"incoming"_s] = facts("Documents", 90, "2026-12-10 09:16", true);
        s.set("conflict", changed);
        QVERIFY(s.texts().contains(u"90 B"_s) && !s.texts().contains(u"702 B"_s));
        s.click(u"Replace"_s);
        QCOMPARE(s.asked(), QStringList{u"replace 5 false"_s});
        s.set("_calmTime", 0);
        QTRY_VERIFY(s.isCalm());
        s.click(u"Replace"_s);
        QCOMPARE(s.asked().last(), u"replace 6 false"_s);
    }

    /// The copy continues while the user is in another window, and asks the next question.
    void aQuestionInAnInactiveWindow()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        s.button(u"Replace"_s)->forceActiveFocus(Qt::MouseFocusReason);
        s.whileInactive([&s] {
            s.set("conflict", conflict(6));
        });
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"keep 6 false"_s});
    }

    /// A new question takes the keyboard from a button, with the focus ring that the button had.
    void aNewQuestionKeepsTheRing()
    {
        DialogScene s(kConflict);
        QVariantMap next = conflict();
        s.set("conflict", next);
        for (const Qt::FocusReason reason : {Qt::TabFocusReason, Qt::MouseFocusReason}) {
            s.named(u"reject"_s)->forceActiveFocus(reason);
            QVERIFY(!s.dialog->hasActiveFocus());
            next[u"question"_s] = 100 + int(reason);
            s.set("conflict", next);
            QVERIFY(s.dialog->hasActiveFocus());
            QCOMPARE(s.dialog->property("visualFocus").toBool(), reason == Qt::TabFocusReason);
        }
    }

    /// A dialog that the user does not use takes the keyboard from no other item.
    void aNewQuestionTakesNoFocus()
    {
        DialogScene s(R"(
            TextInput { objectName: "other" }
            NameConflictDialog { objectName: "dialog" }
        )");
        auto* const other = s.window->findChild<QQuickItem*>(u"other"_s);
        other->forceActiveFocus();
        s.set("conflict", conflict());
        QVERIFY(other->hasActiveFocus());
    }

    void aHeldKeyAnswersOneQuestion_data()
    {
        QTest::addColumn<Qt::Key>("key");
        QTest::addColumn<QString>("answer");
        QTest::newRow("Escape") << Qt::Key_Escape << u"skip"_s;
        QTest::newRow("Return") << Qt::Key_Return << u"keep"_s;
    }

    /// The next question comes at once. A held key answers only the one that the user saw.
    void aHeldKeyAnswersOneQuestion()
    {
        QFETCH(Qt::Key, key);
        QFETCH(QString, answer);
        DialogScene s(R"(
            NameConflictDialog {
                objectName: "dialog"
                function answer(text, question, forAll) {
                    root.note(text, question, forAll);
                    conflict = Object.assign({}, conflict, { question: question + 1 });
                }
                onSkipRequested: (question, forAll) => answer("skip", question, forAll)
                onKeepBothRequested: (question, forAll) => answer("keep", question, forAll)
            }
        )");
        s.set("conflict", conflict());
        s.focus();
        for (int press = 5; press < 7; ++press) {
            QTest::keyPress(s.window, key);
            for (int i = 0; i < 3; ++i) {
                for (const QEvent::Type type : {QEvent::KeyRelease, QEvent::KeyPress}) {
                    QKeyEvent repeat(type, key, Qt::NoModifier, {}, true);
                    QCoreApplication::sendEvent(s.window, &repeat);
                }
            }
            QTest::keyRelease(s.window, key);
            QCOMPARE(s.asked().last(), u"%1 %2 false"_s.arg(answer).arg(press));
        }
        QCOMPARE(s.asked().size(), 2);
    }

    void aConflictInAnotherFolder()
    {
        DialogScene s(kConflict);
        s.set("onDesktop", false);
        QVariantMap data = conflict(5, 0, u"%2 a %1.txt"_s);
        data[u"existing"_s] = facts("Work", 640, "2026-12-10 08:31");
        s.set("conflict", data);
        QCOMPARE(s.texts().first(), u"%2 a %1.txt is already in Work"_s);
    }

    /// A folder and a link have no size that tells something.
    void aFolderAndALinkHaveNoSize()
    {
        DialogScene s(kConflict);
        QVariantMap data = conflict(5, 0);
        data[u"existing"_s] = facts("Desktop", 0, "2026-12-10 08:31", false, IconKind::Folder);
        data[u"incoming"_s] = facts("Documents", 12, "2026-12-10 08:31", false, IconKind::File, true);
        s.set("conflict", data);
        QCOMPARE(s.texts().sliced(1),
                 (QStringList{u"Desktop"_s, u"Folder"_s, u"2026-12-10 08:31"_s, u"Documents"_s, u"Link"_s,
                              u"2026-12-10 08:31"_s}));
    }

    void aDialogWithNoData()
    {
        const std::vector<std::pair<const char*, QStringList>> dialogs{
            {kConflict, {u"Replace"_s, u"Skip"_s, u"Keep both"_s}},
            {kEmpty, {u"Empty the trash"_s}},
        };
        for (const auto& [qml, buttons] : dialogs) {
            DialogScene s(qml);
            for (const char* const data : {"conflict", "list"}) {
                if (s.dialog->property(data).isValid()) {
                    s.set(data, QVariant());
                }
            }
            QTRY_VERIFY(s.isCalm());
            for (const QString& button : buttons) {
                s.click(button);
            }
            QCOMPARE(s.asked(), QStringList());
            QCOMPARE(s.warnings, QStringList());
        }
    }

    // ── A file with no trash ────────────────────────────────────────────────

    void noTrash()
    {
        DialogScene s(kNoTrash);
        QCOMPARE(s.texts(),
                 (QStringList{u"Notes.txt cannot go to the trash"_s,
                              u"This disk has no trash. The file is still on the desktop."_s}));
        QCOMPARE(s.buttons(), QStringList{u"Close"_s});
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked(), (QStringList{u"closed"_s, u"closed"_s}));
        s.set("isFolder", true);
        QCOMPARE(s.texts().last(), u"This disk has no trash. The folder is still on the desktop."_s);
        s.set("count", 3);
        QCOMPARE(s.texts(),
                 (QStringList{u"3 items cannot go to the trash"_s,
                              u"This disk has no trash. The items are still on the desktop."_s}));
        QCOMPARE(s.warnings, QStringList());
    }

    // ── Empty the trash ─────────────────────────────────────────────────────

    void emptyTheTrash()
    {
        DialogScene s(kEmpty);
        QCOMPARE(s.texts(), (QStringList{u"Empty the trash?"_s, u"This deletes 3 items. You cannot undo this."_s}));
        s.set("list", trash(7, 3, 48e6));
        QCOMPARE(s.texts().last(), u"This deletes 3 items (48 MB). You cannot undo this."_s);
        // The size of the list before does not stay.
        s.set("list", trash(8, 4));
        QCOMPARE(s.texts().last(), u"This deletes 4 items. You cannot undo this."_s);
        s.set("list", trash(8, 1, 0));
        QCOMPARE(s.texts().last(), u"This deletes 1 item (0 B). You cannot undo this."_s);
        QCOMPARE(s.buttons(), (QStringList{u"Empty the trash"_s, u"Cancel"_s}));
        QTRY_VERIFY(s.isCalm());
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked(), (QStringList{u"rejected"_s, u"rejected"_s}));
        s.click(u"Empty the trash"_s);
        QCOMPARE(s.asked().last(), u"empty 8"_s);
        QCOMPARE(s.warnings, QStringList());
    }

    /// The double click on the entry of a menu does not also answer.
    void aDialogThatShowsAgainWaits()
    {
        DialogScene s(kEmpty);
        QTRY_VERIFY(s.isCalm());
        s.set("_calmTime", 100000);
        s.set("visible", false);
        s.set("visible", true);
        s.click(u"Empty the trash"_s);
        QCOMPARE(s.asked(), QStringList());
    }

    /// The first dialog waits too, for the time of a double click.
    void aNewDialogWaits()
    {
        const DialogScene s(R"(EmptyTrashDialog { objectName: "dialog"; _calmTime: 100000 })");
        QVERIFY(!s.isCalm());
        const DialogScene usual(R"(EmptyTrashDialog { objectName: "dialog" })");
        QVERIFY(usual.dialog->property("_calmTime").toInt() >= 100);
    }

    void theSizes_data()
    {
        QTest::addColumn<double>("bytes");
        QTest::addColumn<QString>("text");
        QTest::newRow("bytes") << 999.0 << u"(999 B)"_s;
        QTest::newRow("kilo") << 1000.0 << u"(1 kB)"_s;
        QTest::newRow("a part") << 2449000.0 << u"(2.4 MB)"_s;
        QTest::newRow("rounded to ten") << 9960000.0 << u"(10 MB)"_s;
        QTest::newRow("rounded to the next unit") << 999600.0 << u"(1 MB)"_s;
        QTest::newRow("large") << 148e9 << u"(148 GB)"_s;
        QTest::newRow("largest") << 5e15 << u"(5000 TB)"_s;
    }

    void theSizes()
    {
        QFETCH(const double, bytes);
        QFETCH(const QString, text);
        DialogScene s(kEmpty);
        s.set("list", trash(7, 3, bytes));
        const QString shown = s.texts().last();
        QVERIFY2(shown.contains(text), qPrintable(shown));
    }

    void theNumbersOfTheLanguage()
    {
        QLocale::setDefault(QLocale(QLocale::German));
        DialogScene s(kEmpty);
        s.set("list", trash(7, 3, 2.4e6));
        QVERIFY(s.texts().last().contains(u"2,4 MB"_s));
    }

    void aScreenReaderGetsTheDialog()
    {
        DialogScene s(kConflict);
        s.set("conflict", conflict());
        const QAccessibleInterface* const card = QAccessible::queryAccessibleInterface(s.dialog);
        QVERIFY(card);
        QCOMPARE(card->role(), QAccessible::Dialog);
        QCOMPARE(card->text(QAccessible::Name), u"Notes.txt is already on the desktop"_s);
        QQuickItem* const toggle = s.named(u"switch"_s);
        QVERIFY(toggle);
        const QAccessibleInterface* const forAll = QAccessible::queryAccessibleInterface(toggle);
        QVERIFY(forAll);
        QCOMPARE(forAll->text(QAccessible::Name), u"The same for the next 2 files"_s);
        // The keys reach the switch.
        s.focus();
        QVERIFY(s.tabTo(toggle));
        s.key(Qt::Key_Space);
        QVERIFY(toggle->property("checked").toBool());
    }
};

QTEST_MAIN(TestDialogs)
#include "test_dialogs.moc"
