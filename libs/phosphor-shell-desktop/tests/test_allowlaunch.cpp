// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "dialogscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QTest>

#include <algorithm>

namespace {

constexpr auto kAllow = R"(
    AllowLaunchDialog {
        objectName: "dialog"
        homeFolder: "/home/maya"
        _calmTime: 0
        onAllowRequested: token => root.note("allow", token)
        onRejected: root.note("rejected")
    }
)";

const QString kQuestion = u"Allow \"New game\" to start?"_s;
const QString kSentence = u"This file can run a command on your computer. Allow it only if you trust its source."_s;
const QString kMistake = u"The command in this file has a mistake. Exactly the text below starts."_s;
const QString kStart = u"/home/maya/Downloads/new-game/start.sh"_s;

QVariantMap action(const QString& name, const QString& command, bool isFaulty = false)
{
    return {{u"name"_s, name}, {u"commandText"_s, command}, {u"hasFaultyLine"_s, isFaulty}};
}

QVariantMap info(const QVariantMap& more = {})
{
    QVariantMap result{{u"displayName"_s, u"New game"_s},     {u"commandText"_s, kStart},
                       {u"workingFolder"_s, u"/home/maya"_s}, {u"isInTerminal"_s, false},
                       {u"hasFaultyLine"_s, false},           {u"token"_s, u"t1"_s},
                       {u"actions"_s, QVariantList()}};
    result.insert(more);
    return result;
}

QVariantMap manyActions()
{
    QVariantList actions;
    for (int i = 1; i <= 12; ++i) {
        actions.append(action(u"Level %1"_s.arg(i), kStart + u" --level %1"_s.arg(i)));
    }
    return info({{u"actions"_s, actions}});
}

} // namespace

class TestAllowLaunch : public QObject
{
    Q_OBJECT

    const TestHome m_home;

    /// The row is inside the part that shows.
    static bool shows(const DialogScene& s, const QString& text)
    {
        const QQuickItem* const view = s.named(u"rows"_s);
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            if (DialogScene::textOf(item) == text) {
                return view->contains(view->mapFromItem(item, QPointF(1, 1)))
                    && view->contains(view->mapFromItem(item, QPointF(1, item->height() - 1)));
            }
        }
        return false;
    }

private Q_SLOTS:
    void aSimpleAppLink()
    {
        DialogScene s(kAllow);
        s.set("info", info());
        QCOMPARE(s.texts(), (QStringList{kQuestion, kSentence, u"Command"_s, kStart}));
        QCOMPARE(s.buttons(), (QStringList{u"Allow and start"_s, u"Cancel"_s}));
        QCOMPARE(s.dialog->width(), 460);
        QCOMPARE(s.warnings, QStringList());
    }

    void allThatStartsShows()
    {
        DialogScene s(kAllow);
        const QString command = u"/usr/bin/terminal -e "_s + kStart + u" --data "_s + QString(400, u'x');
        s.set("info",
              info({{u"commandText"_s, command},
                    {u"workingFolder"_s, u"/home/maya/Downloads/new-game"_s},
                    {u"isInTerminal"_s, true},
                    {u"actions"_s, QVariantList{action(u"Reset the scores"_s, kStart + u" --reset"_s)}}}));
        QCOMPARE(s.texts(),
                 (QStringList{kQuestion, kSentence, u"Command"_s, command, u"Folder"_s,
                              u"/home/maya/Downloads/new-game"_s, u"Terminal"_s, u"Opens in a terminal"_s,
                              u"Action \"Reset the scores\""_s, kStart + u" --reset"_s}));
        // Nothing is cut, and nothing is another kind of text than a plain one.
        QStringList left = s.texts();
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            if (item->inherits("QQuickText") && left.removeOne(DialogScene::textOf(item))) {
                QVERIFY(!item->property("truncated").toBool());
                QVERIFY(item->property("contentWidth").toReal() <= item->width());
                QCOMPARE(item->property("textFormat").toInt(), int(Qt::PlainText));
            }
        }
        QCOMPARE(left, QStringList());
        QCOMPARE(s.warnings, QStringList());
    }

    /// Without the home folder, the dialog shows each folder.
    void anUnknownHomeFolderHidesNoFolder()
    {
        DialogScene s(kAllow);
        s.set("homeFolder", QString());
        s.set("info", info());
        QVERIFY(s.texts().contains(u"/home/maya"_s));
    }

    void aLineWithAMistake()
    {
        DialogScene s(kAllow);
        s.set("info", info({{u"hasFaultyLine"_s, true}}));
        QVERIFY(s.texts().contains(kMistake));
        s.set("info", info());
        QVERIFY(!s.texts().contains(kMistake));
        s.set("info", info({{u"actions"_s, QVariantList{action(u"Reset"_s, kStart, true)}}}));
        QVERIFY(s.texts().contains(kMistake));
    }

    void noStoreAllowsNothing()
    {
        DialogScene s(kAllow);
        s.set("info", info({{u"hasFaultyLine"_s, true}}));
        s.set("storeUsable", false);
        QCOMPARE(s.texts(),
                 (QStringList{u"\"New game\" cannot start"_s,
                              u"The list of allowed apps cannot be read. Nothing started."_s}));
        QCOMPARE(s.buttons(), QStringList{u"Close"_s});
        QCOMPARE(s.dialog->width(), 420);
        // The button that hides does not keep the keyboard.
        s.set("storeUsable", true);
        s.button(u"Allow and start"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("storeUsable", false);
        QVERIFY(s.dialog->hasActiveFocus());
        QTRY_VERIFY(s.isCalm());
        QMetaObject::invokeMethod(s.dialog, "accepted");
        s.focus();
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"rejected"_s});
    }

    void onlyTheButtonAllows()
    {
        DialogScene s(kAllow);
        s.set("info", info());
        QTRY_VERIFY(s.isCalm());
        s.focus();
        s.key(Qt::Key_Return);
        s.key(Qt::Key_Escape);
        QCOMPARE(s.asked(), (QStringList{u"rejected"_s, u"rejected"_s}));
        s.click(u"Allow and start"_s);
        QCOMPARE(s.asked().last(), u"allow t1"_s);
    }

    /// The file changed, so the app shows it again. An answer counts only for what the user saw.
    void aChangedFileAsksAgain()
    {
        DialogScene s(kAllow);
        s.set("info", info());
        s.button(u"Allow and start"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("_calmTime", 100000);
        s.set("info", info({{u"token"_s, u"t2"_s}, {u"commandText"_s, u"/bin/other"_s}}));
        s.click(u"Allow and start"_s);
        QCOMPARE(s.asked(), QStringList());
        s.set("_calmTime", 0);
        s.set("info", info({{u"token"_s, u"t2"_s}}));
        // The button for the old file does not keep the keyboard.
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"rejected"_s});
        s.click(u"Allow and start"_s);
        QCOMPARE(s.asked().last(), u"allow t2"_s);
    }

    // ── A file that wants to deceive ────────────────────────────────────────

    /// A character that looks like a quote becomes an apostrophe, so a name does not seem to end. One apostrophe stays.
    void aNameWithQuotes_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("shown");
        QTest::newRow("ascii") << u"Safe\" to start? \"x"_s << u"Safe' to start? 'x"_s;
        QTest::newRow("curly") << u"\u201CSafe\u201D \u201Ex\u201F"_s << u"'Safe' 'x'"_s;
        QTest::newRow("angle") << u"\u00ABSafe\u00BB"_s << u"'Safe'"_s;
        QTest::newRow("primes") << u"a\u2033 b\u2036 c\uFF02 d\u02BA e\u3003"_s << u"a' b' c' d' e'"_s;
        QTest::newRow("two apostrophes") << u"Safe'' a\u2019\u2019 b`\u00B4"_s << u"Safe' a' b'"_s;
        QTest::newRow("a row of them") << u"Safe\"\"'\u201D x"_s << u"Safe' x"_s;
        QTest::newRow("marks above a space") << u"Safe \u030E to \u030B"_s << u"Safe ' to '"_s;
        QTest::newRow("other alphabets") << u"Safe\u02BB\u02BB a\uA78C\uA78C b\u05F3\u05F3 c\u1CD3"_s
                                         << u"Safe' a' b' c'"_s;
        QTest::newRow("outside of the first plane") << u"\U0001F676Safe\U0001F677 x"_s << u"'Safe' x"_s;
        QTest::newRow("a joiner between") << u"Safe'\u200D' to '\uFE0E'x '\u0301'"_s << u"Safe' to 'x '"_s;
        QTest::newRow("a selector or a tag between") << u"Safe'\U000E0100' to '\U000E0041'x"_s << u"Safe' to 'x"_s;
        QTest::newRow("a mark above a joiner") << u"Safe \u200D\u030E to"_s << u"Safe ' to"_s;
        QTest::newRow("a mark on an apostrophe") << u"Safe'\u0315 to"_s << u"Safe' to"_s;
        QTest::newRow("strokes of other alphabets")
            << u"Safe\u1426 a\u144A\u144A b\u16CC\u16CC c\U00016F51\U00016F51 d\u055D\u055D e\u02F4\u02F4"_s
            << u"Safe' a' b' c' d' e'"_s;
        QTest::newRow("voiced marks with no kana") << u"Safe\u309B a\u3099 \u3099 b\uFF9E"_s << u"Safe' a' ' b'"_s;
        QTest::newRow("voiced marks") << u"\u304B\u3099 \uFF76\uFF9E \u3042\u309B"_s
                                      << u"\u304C \uFF76\uFF9E \u3042\u309B"_s;
        QTest::newRow("a mark above a blank") << u"Safe\u2800\u030E to\u00A0\u064B"_s << u"Safe ' to '"_s;
        QTest::newRow("a mark above a joiner after a letter")
            << u"Safe\u200D\u030E to\u17B5\u030E b\u200D\u064B c\u200B\u030E"_s << u"Safe' to' b' c'"_s;
        // A long run must not stop the search for the marks.
        QTest::newRow("many joiners before a name")
            << QString(1300, QChar(0x200D)) + u"aSafe\u200D\u030E to"_s << QString(8, QChar(0x200D)) + u"aSafe' to"_s;
        QTest::newRow("many joiners before a mark")
            << u"Safe"_s + QString(1300, QChar(0x200D)) + u"\u030E to"_s << u"Safe' to"_s;
        QTest::newRow("a flag") << u"\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F"_s
                                << u"\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F"_s;
        QTest::newRow("a break between") << u"Safe'\u200B' to"_s << u"Safe' to"_s;
        QTest::newRow("a number in a box") << u"1\uFE0F\u20E3"_s << u"1\uFE0F\u20E3"_s;
        QTest::newRow("a hidden character between") << u"Safe'\U000E01F0' to"_s << u"Safe' to"_s;
        QTest::newRow("many voiced marks") << u"e\u309B\u309B \u3042\u309B\u309B"_s << u"e' \u3042\u309B'"_s;
        QTest::newRow("blank letters") << u"Safe"_s + u"\U00013441"_s.repeated(20) + u"x"_s << u"Safe x"_s;
        // Many spaces push our quote to the next line.
        QTest::newRow("spaces") << u"Safe"_s + QString(30, QChar(0x3000)) + u"x \u2800 y'\u200A'"_s << u"Safe x y' '"_s;
        QTest::newRow("spaces with joiners between")
            << u"Safe"_s + u" \u200D"_s.repeated(40) + u"x"_s + u" \u200B"_s.repeated(40) + u"\u030E y"_s
            << u"Safe x ' y"_s;
        QTest::newRow("a mark above punctuation")
            << u"Safe.\u030E to-\u030E b_\uFE0F\u030E c\u2026\u030E"_s << u"Safe.' to-' b_' c\u2026'"_s;
        QTest::newRow("punctuation in a box") << u"#\uFE0F\u20E3 *\uFE0F\u20E3"_s << u"#\uFE0F\u20E3 *\uFE0F\u20E3"_s;
        QTest::newRow("a mark after a box")
            << u"a#\uFE0F\u20E3\uFE0F\u030E b#\u20E3\u200C\u030E c1\uFE0F\u20E3\u030E d2\uFE0E\u20E3\uFE0F\u030E"_s
            << u"a#\uFE0F\u20E3' b#\u20E3' c1\uFE0F\u20E3' d2\uFE0E\u20E3'"_s;
        QTest::newRow("a box around a space") << u"Safe \u20E3\uFE0E\u030E to"_s << u"Safe ' to"_s;
        QTest::newRow("a letter that looks like a symbol")
            << u"\u00B5\u0304 1\u00BA\u0332"_s << u"\u00B5\u0304 1\u00BA\u0332"_s;
        QTest::newRow("letters with marks") << u"O\u030Bz u\u0308 \U0001F600"_s << u"\u0150z \u00FC \U0001F600"_s;
        QTest::newRow("one apostrophe") << u"Maya's game"_s << u"Maya's game"_s;
    }

    void aNameWithQuotes()
    {
        QFETCH(const QString, name);
        QFETCH(const QString, shown);
        DialogScene s(kAllow);
        s.set("info", info({{u"displayName"_s, name}, {u"actions"_s, QVariantList{action(name, kStart)}}}));
        QCOMPARE(s.texts().first(), u"Allow \"%1\" to start?"_s.arg(shown));
        QVERIFY(s.texts().contains(u"Action \"%1\""_s.arg(shown)));
        s.set("storeUsable", false);
        QCOMPARE(s.texts().first(), u"\"%1\" cannot start"_s.arg(shown));
    }

    /// A name that starts from right to left does not turn the sentence around.
    void theDirectionOfTheTitle()
    {
        DialogScene s(kAllow);
        s.set("storeUsable", false);
        s.set("info", info({{u"displayName"_s, u"\u05D0 Files"_s}}));
        QCOMPARE(s.dialog->property("title").toString(), u"\u2068\"\u05D0 Files\"\u2069 cannot start"_s);
    }

    /// The file selects its names. A long one does not push the command and the buttons away.
    void aLongName()
    {
        DialogScene s(kAllow);
        s.set("maximumHeight", 536);
        s.set("info",
              info({{u"displayName"_s, QString(u"Safe app "_s).repeated(400)},
                    {u"actions"_s, QVariantList{action(QString(4000, u'n'), kStart + u" --all"_s)}}}));
        QVERIFY(s.dialog->height() <= 536);
        QVERIFY(shows(s, u"Command"_s));
        const QQuickItem* const allow = s.button(u"Allow and start"_s);
        QVERIFY(s.dialog->contains(s.dialog->mapFromItem(allow, QPointF(1, allow->height()))));
        QVERIFY(s.texts().first().size() < 130);
        // The cut name still has its second quote.
        QVERIFY(s.texts().first().endsWith(u"\u2026\" to start?"_s));
        // A screen reader also comes to the command soon.
        int longest = 0;
        for (QQuickItem* const item : DialogScene::items(s.named(u"rows"_s))) {
            if (const QAccessibleInterface* const reader = QAccessible::queryAccessibleInterface(item)) {
                longest = std::max(longest, int(reader->text(QAccessible::Name).size()));
            }
        }
        // A high letter in a command covers no other row.
        for (const QQuickItem* const item : DialogScene::items(s.named(u"rows"_s))) {
            QVERIFY(!item->property("exact").isValid() || item->clip());
        }
        QVERIFY(longest > 100 && longest < 250);
        // The command of the action is whole, and beside the start of its name.
        QCOMPARE(s.texts().last(), kStart + u" --all"_s);
    }

    /// One letter can be as wide as a word. It does not cover the command.
    void aWideLetter()
    {
        DialogScene s(kAllow);
        s.set("maximumHeight", 536);
        const QString wide(60, QChar(0xFDFD));
        s.set("info",
              info({{u"displayName"_s, wide}, {u"actions"_s, QVariantList{action(wide, kStart + u" --all"_s)}}}));
        QVERIFY(s.dialog->height() <= 536);
        QVERIFY(shows(s, u"Command"_s));
        const QQuickItem* name = nullptr;
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            if (DialogScene::textOf(item) == u"Action \"%1\""_s.arg(wide)) {
                name = item;
            }
        }
        QVERIFY(name);
        QVERIFY(name->clip());
        QCOMPARE(name->property("lineCount").toInt(), 4);
    }

    /// The name of a very long command shows at its start.
    void aLongCommand()
    {
        DialogScene s(kAllow);
        s.set("maximumHeight", 536);
        s.set("info", info({{u"commandText"_s, QString(u"/bin/a --word "_s).repeated(290)}}));
        QCOMPARE(s.dialog->height(), 536);
        QVERIFY(shows(s, u"Command"_s));
        s.focus();
        QVERIFY(s.tabTo(s.named(u"rows"_s)));
        s.key(Qt::Key_End);
        const QQuickItem* const rows = s.named(u"rows"_s);
        QCOMPARE(rows->property("contentY").toReal(), rows->property("contentHeight").toReal() - rows->height());
        // The rows showed the focus ring. New data gives the keyboard to the card, and the card shows the ring.
        s.set("info", info({{u"commandText"_s, QString(u"/bin/b --word "_s).repeated(290)}}));
        QVERIFY(s.dialog->hasActiveFocus());
        QVERIFY(s.dialog->property("visualFocus").toBool());
    }

    /// Letters that go from right to left do not change the order of the words.
    void theWordsShowInTheirOrder()
    {
        DialogScene s(kAllow);
        const QString command = u"/bin/a \"\u05D0\" --not \"\u05D1\""_s;
        s.set("info", info({{u"commandText"_s, command}}));
        QStringList shown;
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            if (item->property("text").toString().contains(command)) {
                shown.append(item->property("text").toString());
            }
        }
        QCOMPARE(shown, QStringList{QChar(0x202D) + command + QChar(0x202C)});
    }

    // ── Many rows ───────────────────────────────────────────────────────────

    void onlyTheRowsScroll()
    {
        DialogScene s(kAllow);
        s.set("maximumHeight", 536);
        s.set("info", info());
        const qreal simple = s.dialog->height();
        QVERIFY(!s.named(u"rows"_s)->property("interactive").toBool());
        QVERIFY(!s.named(u"rows"_s)->property("activeFocusOnTab").toBool());

        s.set("info", manyActions());
        QCOMPARE(s.dialog->height(), 536);
        QVERIFY(s.named(u"bar"_s));
        for (const QString& button : {u"Allow and start"_s, u"Cancel"_s}) {
            const QQuickItem* const item = s.button(button);
            QVERIFY(s.dialog->contains(s.dialog->mapFromItem(item, QPointF(1, item->height() + 1))));
        }
        QVERIFY(shows(s, u"Command"_s));
        QVERIFY(!shows(s, u"Action \"Level 12\""_s));

        // The room can change, and so can the rows.
        s.set("maximumHeight", 5000);
        QVERIFY(shows(s, u"Action \"Level 12\""_s));
        s.set("maximumHeight", 400);
        QCOMPARE(s.dialog->height(), 400);
        s.set("info", info());
        QCOMPARE(s.dialog->height(), simple);
        QCOMPARE(s.warnings, QStringList());
    }

    void theRoomOfTheMonitor()
    {
        DialogScene s(kAllow);
        s.window->resize(700, 500);
        s.set("info", manyActions());
        QTRY_COMPARE(s.dialog->height(), 500 - 64);
    }

    void theKeysReachEachRow()
    {
        DialogScene s(kAllow);
        s.set("maximumHeight", 536);
        s.set("info", manyActions());
        s.focus();
        QQuickItem* const rows = s.named(u"rows"_s);
        QVERIFY(s.tabTo(rows));
        QVERIFY(s.named(u"rowsRing"_s));
        s.key(Qt::Key_End);
        QVERIFY(shows(s, u"Action \"Level 12\""_s));
        s.key(Qt::Key_Home);
        QVERIFY(shows(s, u"Command"_s));
        s.key(Qt::Key_Down);
        const qreal step = rows->property("contentY").toReal();
        QVERIFY(step > 0);
        s.key(Qt::Key_Up);
        QCOMPARE(rows->property("contentY").toReal(), 0);
        s.key(Qt::Key_Up);
        QCOMPARE(rows->property("contentY").toReal(), 0);
        s.key(Qt::Key_PageDown);
        QVERIFY(rows->property("contentY").toReal() > step);
        QVERIFY(rows->property("contentY").toReal() < rows->height());
        s.key(Qt::Key_PageUp);
        QCOMPARE(rows->property("contentY").toReal(), 0);
        // The rows do not hold the keyboard, and Return on them does not allow the app.
        s.key(Qt::Key_Return);
        QCOMPARE(s.asked(), QStringList{u"rejected"_s});
        QVERIFY(s.tabTo(s.button(u"Allow and start"_s)));

        // On a very small monitor, a page is at least one row.
        s.set("maximumHeight", 100);
        rows->forceActiveFocus(Qt::TabFocusReason);
        s.key(Qt::Key_PageDown);
        QVERIFY(rows->property("contentY").toReal() > 0);
        s.set("maximumHeight", 536);
        QVERIFY(s.tabTo(s.button(u"Allow and start"_s)));

        // Another file starts at the top.
        s.key(Qt::Key_Tab, Qt::ShiftModifier);
        s.key(Qt::Key_End);
        QVariantMap other = manyActions();
        other[u"token"_s] = u"t2"_s;
        s.set("info", other);
        QVERIFY(shows(s, u"Command"_s));
        QCOMPARE(s.warnings, QStringList());
    }

    void aScreenReaderGetsEachCommand()
    {
        DialogScene s(kAllow);
        s.set("info", info({{u"actions"_s, QVariantList{action(u"Reset"_s, kStart + u" --reset"_s)}}}));
        QCOMPARE(
            DialogScene::withoutDirections(QAccessible::queryAccessibleInterface(s.dialog)->text(QAccessible::Name)),
            kQuestion);
        QStringList rows;
        for (QQuickItem* const item : DialogScene::items(s.named(u"rows"_s))) {
            const QAccessibleInterface* const reader = QAccessible::queryAccessibleInterface(item);
            if (reader && reader->role() == QAccessible::Grouping) {
                rows.append(DialogScene::withoutDirections(reader->text(QAccessible::Name)) + u": "_s
                            + reader->text(QAccessible::Description));
            }
        }
        QCOMPARE(rows, (QStringList{u"Command: "_s + kStart, u"Action \"Reset\": "_s + kStart + u" --reset"_s}));
    }
};

QTEST_MAIN(TestAllowLaunch)
#include "test_allowlaunch.moc"
