// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../../../tests/PluralForms.h"
#include "dialogscene.h"
#include "testhome.h"

#include <QAccessible>
#include <QJSValue>
#include <QSignalSpy>
#include <QTest>

#include <utility>

namespace {

constexpr auto kTasks = R"(
    FileTasks {
        objectName: "dialog"
        _calmTime: 0
        onStopped: id => root.note("stop", id)
        onRetried: (id, names) => root.note("retry", id, names.join("|"))
        onDismissed: id => root.note("dismiss", id)
    }
)";

QVariantMap with(QVariantMap map, const QVariantMap& more)
{
    map.insert(more);
    return map;
}

QVariantMap working(int id, const char* label, double value = 0.42)
{
    return {{u"id"_s, id},
            {u"count"_s, 1},
            {u"label"_s, QLatin1String(label)},
            {u"value"_s, value},
            {u"current"_s, u"North coast.mov"_s},
            {u"rate"_s, u"118 MB/s"_s}};
}

QVariantMap failure(const char* cause, const QByteArray& label = "Projects", const QVariantMap& more = {})
{
    return with({{u"fileName"_s, QString(u'/' + QLatin1String(label))},
                 {u"label"_s, QLatin1String(label)},
                 {u"cause"_s, QLatin1String(cause)}},
                more);
}

QVariantMap ended(bool isMove, int count, int done, const QVariantList& failures, const QVariantMap& more = {})
{
    return with({{u"id"_s, 3},
                 {u"isMove"_s, isMove},
                 {u"count"_s, count},
                 {u"label"_s, u"Projects"_s},
                 {u"isEnded"_s, true},
                 {u"done"_s, done},
                 {u"failures"_s, failures}},
                more);
}

/// A rename of several items, and not all of them have a new name.
QVariantMap failedRename(const QString& cause, int done, int count)
{
    return {{u"id"_s, 7}, {u"isRename"_s, true}, {u"count"_s, count}, {u"done"_s, done}, {u"cause"_s, cause}};
}

/// An undo that failed for one item.
QVariantMap failedUndo(const QString& undo, const QString& cause = u"changed"_s, const QVariantMap& more = {})
{
    return with({{u"id"_s, 7}, {u"undo"_s, undo}, {u"label"_s, u"notes.txt"_s}, {u"cause"_s, cause}}, more);
}

/// A new archive of several items, which failed for this cause.
QVariantMap failedPack(const QString& cause, const QVariantMap& more = {})
{
    return with({{u"id"_s, 7},
                 {u"archive"_s, u"Archive.zip"_s},
                 {u"count"_s, 3},
                 {u"isEnded"_s, true},
                 {u"cause"_s, cause},
                 {u"fileNames"_s, QStringList{u"a"_s, u"b"_s, u"c"_s}}},
                more);
}

/// A new link that failed.
QVariantMap failedLink(const QString& link, const QString& cause, const QString& name)
{
    return {{u"id"_s, 7}, {u"link"_s, link}, {u"label"_s, name}, {u"cause"_s, cause}};
}

/// What a screen reader hears.
struct Listener
{
    Listener()
    {
        heard.clear();
        hidden = 0;
        QAccessible::setActive(true);
        old = QAccessible::installUpdateHandler([](QAccessibleEvent* event) {
            if (event->type() == QAccessible::Announcement) {
                heard.append(static_cast<QAccessibleAnnouncementEvent*>(event)->message());
                hidden += event->object() && event->object()->property("visible").toBool() ? 0 : 1;
            }
        });
    }
    ~Listener()
    {
        QAccessible::installUpdateHandler(old);
    }
    Q_DISABLE_COPY_MOVE(Listener)

    static inline QStringList heard;
    /// How many came from an item that did not show.
    static inline int hidden = 0;
    QAccessible::UpdateHandler old = nullptr;
};

const QVariantMap kWhole{{u"original"_s, u"whole"_s}};
const QVariantMap kPart{{u"original"_s, u"part"_s}};
const QVariantMap kMore{{u"original"_s, u"part"_s}, {u"originalHasMore"_s, true}};
const QVariantMap kGone{{u"original"_s, u"gone"_s}};
const QVariantMap kDoubt{{u"original"_s, u"gone"_s}, {u"isIncomplete"_s, true}};
/// The disk did not show if the original is gone.
const QVariantMap kUnsure{{u"original"_s, u"gone"_s}, {u"originalCanBeThere"_s, true}};
/// It did not show the new one too.
const QVariantMap kNoLook{{u"original"_s, u"gone"_s}, {u"isIncomplete"_s, true}, {u"originalCanBeThere"_s, true}};
const QVariantMap kFault{{u"hasWriteError"_s, true}};
const QVariantMap kNumbered{{u"newLabel"_s, u"Projects 2"_s}};
const QVariantMap kHidden{{u"hiddenRest"_s, u".phosphor-1"_s}};
const QVariantMap kMoved{{u"targetFolder"_s, u"moved"_s}};
const QVariantMap kInWork{{u"place"_s, u"Work"_s}};

/// The sentences with the marks for the direction of a name, which `DialogScene::texts()` leaves out.
QStringList detailsOf(const DialogScene& s)
{
    QStringList details;
    for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
        if (const QVariant detail = item->property("detail"); detail.isValid()) {
            details.append(detail.toString());
        }
    }
    return details;
}

} // namespace

class TestFileTasks : public QObject
{
    Q_OBJECT

    const TestHome m_home;

    static void endColumns()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("text");
    }

    static QTestData& end(const QByteArray& tag, const QVariantMap& task, const QByteArray& text)
    {
        return QTest::newRow(tag.constData()) << task << QString::fromLatin1(text);
    }

    static void checkEnd(bool hasRetry = false)
    {
        QFETCH(const QVariantMap, task);
        QFETCH(const QString, text);
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{task});
        QCOMPARE(s.texts().last(), text);
        QCOMPARE(s.button(u"Try again"_s) != nullptr, hasRetry);
        QCOMPARE(s.warnings, QStringList());
    }

private Q_SLOTS:
    void theTasksOfTheDesign()
    {
        DialogScene s(kTasks);
        QVERIFY(!s.dialog->isVisible());
        s.set("tasks",
              QVariantList{
                  with(working(1, ""), {{u"count"_s, 12}}), QVariantMap{{u"id"_s, 2}, {u"label"_s, u"Projects"_s}},
                  ended(false, 9, 4, {failure("diskFull", "a"), failure("diskFull", "b"), failure("diskFull", "c")})});
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.dialog->width(), 400);
        QCOMPARE(
            s.texts(),
            (QStringList{u"Copy 12 items to the desktop"_s, u"North coast.mov"_s, u"118 MB/s"_s,
                         u"Copy Projects to the desktop"_s, u"Counting the files"_s, u"Copy 9 items to the desktop"_s,
                         u"The disk is full. 4 of 9 items are on the desktop."_s}));
        s.click(u"Stop Copy 12 items to the desktop"_s);
        s.click(u"Stop Copy Projects to the desktop"_s);
        s.click(u"Try again"_s);
        s.click(u"Close Copy 9 items to the desktop"_s);
        QCOMPARE(s.asked(), (QStringList{u"stop 1"_s, u"stop 2"_s, u"retry 3 /a|/b|/c"_s, u"dismiss 3"_s}));
        s.set("tasks", QVariantList());
        QVERIFY(!s.dialog->isVisible());
        QCOMPARE(s.warnings, QStringList());
    }

    void theEnds_data()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("text");
        // The names for "Try again". Empty when the button is absent.
        QTest::addColumn<QString>("again");
        const auto row = [](const char* tag, const QVariantMap& task, const char* text, const char* again = "") {
            QTest::newRow(tag) << task << QString::fromLatin1(text) << QString::fromLatin1(again);
        };
        // The approved ends.
        row("copy", ended(false, 1, 0, {failure("diskFull")}), "The disk is full. Projects is not copied.",
            "/Projects");
        row("hidden rest", ended(false, 1, 0, {failure("diskFull", "Projects", kHidden)}),
            "The disk is full. Projects is not copied. A hidden part of it stays on the desktop.", "/Projects");
        row("move", ended(true, 1, 0, {failure("diskFull")}), "The disk is full. Projects is not moved.", "/Projects");
        row("whole original", ended(true, 1, 1, {failure("other", "Projects", kWhole)}),
            "Projects is on the desktop. The original was not deleted.");
        row("part of the original", ended(true, 1, 1, {failure("other", "Projects", kPart)}),
            "The original Projects has only a part of its files. The complete one is on the desktop.");
        row("original with more", ended(true, 1, 1, {failure("other", "Projects", kMore)}),
            "The original Projects has only a part of its files. Check the copy before you delete the original.");
        // Another folder.
        row("copy to a folder", ended(false, 1, 0, {failure("diskFull", "Projects", kHidden)}, kInWork),
            "The disk is full. Projects is not copied. A hidden part of it stays in Work.", "/Projects");
        row("several to a folder", ended(false, 9, 4, {failure("diskFull")}, kInWork),
            "The disk is full. 4 of 9 items are in Work.", "/Projects");
        row("one of several to a folder", ended(false, 9, 1, {failure("diskFull")}, kInWork),
            "The disk is full. 1 of 9 items is in Work.", "/Projects");
        row("whole in a folder", ended(true, 1, 1, {failure("other", "Projects", kWhole)}, kInWork),
            "Projects is in Work. The original was not deleted.");
        row("part in a folder", ended(true, 1, 1, {failure("other", "Projects", kPart)}, kInWork),
            "The original Projects has only a part of its files. The complete one is in Work.");
        row("part with a hidden name", ended(true, 1, 1, {failure("other", "Projects", with(kPart, kHidden))}),
            "The original Projects has only a part of its files. The complete one is on the desktop. A part of the "
            "original has a hidden name now.");
        row("more with a hidden name", ended(true, 1, 1, {failure("other", "Projects", with(kMore, kHidden))}),
            "The original Projects has only a part of its files. Check the copy before you delete the original. A part "
            "of the original has a hidden name now.");
        row("more in a folder", ended(true, 1, 1, {failure("other", "Projects", kMore)}, kInWork),
            "The original Projects has only a part of its files. Check the copy before you delete the original.");
        // A second try takes what can end well, and never an entry whose copy is complete.
        row("the trash is in the old folder", ended(false, 1, 0, {failure("trashInReplaced")}),
            "This would replace the trash. Projects is not copied.");
        row("no trash", ended(true, 1, 0, {failure("noTrash")}),
            "The trash of this disk cannot be used. Projects is not moved.", "/Projects");
        row("a later item needs the old folder", ended(true, 1, 0, {failure("needsReplaced")}),
            "Another item of this task needs the old Projects. Projects is not moved.");
        row("a later item, and a moved folder",
            ended(true, 1, 0, {failure("needsReplaced", "Projects", kMoved)}, kInWork),
            "Another item of this task needs the old Projects. The folder Work was moved. Projects is not moved.");
        row("a later item, and no name", ended(true, 1, 0, {failure("needsReplaced", "")}),
            "Another item of this task needs the old one.  is not moved.");
        row("several, a later item", ended(true, 3, 2, {failure("needsReplaced", "%1 a")}),
            "Another item of this task needs the old %1 a. 2 of 3 items are on the desktop.");
        row("several, the trash is in the old folder", ended(false, 3, 2, {failure("trashInReplaced")}),
            "This would replace the trash. 2 of 3 items are on the desktop.");
        row("several, no trash", ended(false, 3, 1, {failure("noTrash", "a"), failure("needsReplaced", "b")}),
            "The trash of this disk cannot be used. 1 of 3 items is on the desktop.", "/a");
        row("no second try", ended(false, 1, 0, {failure("intoItself")}),
            "A folder cannot go into itself. Projects is not copied.");
        row("unknown cause", ended(false, 1, 0, {failure("new cause")}), "An error occurred. Projects is not copied.",
            "/Projects");
        row("original with a hidden rest", ended(true, 1, 1, {failure("other", "Projects", with(kWhole, kHidden))}),
            "Projects is on the desktop. The original was not deleted. A part of the original has a hidden name now.");
        row("stop with an original with a hidden rest",
            ended(true, 1, 1, {failure("canceled", "Projects", with(kWhole, kHidden))}),
            "Projects is on the desktop. The original was not deleted. A part of the original has a hidden name now.");
        row("some again",
            ended(true, 4, 2,
                  {failure("specialFile", "a"), failure("noPermission", "b"), failure("other", "c", kWhole)}),
            "A pipe, a socket or a device cannot be copied. 2 of 4 items are on the desktop. c is on the desktop. The "
            "original was not deleted.",
            "/b");
        row("one of several", ended(false, 9, 1, {failure("diskFull")}),
            "The disk is full. 1 of 9 items is on the desktop.", "/Projects");
        row("several with a hidden rest", ended(false, 9, 4, {failure("diskFull", "a", kHidden)}),
            "The disk is full. 4 of 9 items are on the desktop. A hidden part of a stays on the desktop.", "/a");
        // Nobody knows if the copy of c is there, so the number does not have it.
        row("a failure and an original with more",
            ended(true, 3, 2, {failure("diskFull", "b"), failure("other", "c", kMore)}),
            "The disk is full. 1 of 3 items is on the desktop. The original c has only a part of its files. Check the "
            "copy before you delete the original.",
            "/b");
        // The originals that the user must look at come first, and none is silent.
        row("many originals",
            ended(true, 5, 5,
                  {failure("other", "a", kWhole), failure("other", "b", kWhole), failure("other", "c", kPart),
                   failure("other", "d", kMore), failure("other", "e", with(kWhole, kHidden))}),
            "The original d has only a part of its files. Check the copy before you delete the original. "
            "The original c has only a part of its files. The complete one is on the desktop. "
            "e is on the desktop. The original was not deleted. A part of the original has a hidden name now. "
            "2 more originals are still there.");
        // After a stop, only what is not as the user expects.
        row("stop with a hidden rest", ended(false, 1, 0, {failure("canceled", "Projects", kHidden)}),
            "Projects is not copied. A hidden part of it stays on the desktop.");
        row("stop after a failure",
            ended(true, 4, 1, {failure("other", "a", kPart), failure("other", "b", kWhole), failure("canceled", "c")}),
            "The original a has only a part of its files. The complete one is on the desktop. b is on the desktop. The "
            "original was not deleted.");
        // The copy was complete, so the user has the entry two times now.
        row("stop after the copy", ended(true, 1, 1, {failure("canceled", "Projects", kWhole)}),
            "Projects is on the desktop. The original was not deleted.");
        row("stop after the copy of one of several",
            ended(true, 4, 2, {failure("canceled", "b", kWhole), failure("canceled", "c")}),
            "b is on the desktop. The original was not deleted.");
        row("stop after a full disk", ended(false, 4, 1, {failure("diskFull", "a"), failure("canceled", "b")}),
            "The disk is full. 1 of 4 items is on the desktop.", "/a");
        // A copy that stays although it failed, because its original changed or cannot be read.
        row("whole original of a copy", ended(false, 1, 1, {failure("other", "Projects", kWhole)}),
            "Projects is on the desktop. The original was not deleted.");
        row("whole original of a copy after a stop", ended(false, 1, 1, {failure("canceled", "Projects", kWhole)}),
            "Projects is on the desktop. The original was not deleted.");
        // The new one is the only one now.
        row("original gone, move", ended(true, 1, 1, {failure("other", "Projects", kGone)}),
            "Projects is on the desktop. The original does not exist any more.");
        row("original gone, copy", ended(false, 1, 1, {failure("diskFull", "Projects", kGone)}),
            "Projects is on the desktop. The original does not exist any more.");
        row("original gone, stop", ended(false, 1, 1, {failure("canceled", "Projects", kGone)}),
            "Projects is on the desktop. The original does not exist any more.");
        row("original gone, in a folder", ended(true, 1, 1, {failure("other", "Projects", kGone)}, kInWork),
            "Projects is in Work. The original does not exist any more.");
        row("only a hidden copy, move", ended(true, 1, 0, {failure("other", "Projects", with(kGone, kHidden))}),
            "The original Projects does not exist any more. A complete copy with a hidden name is on the desktop.");
        row("only a hidden copy, copy", ended(false, 1, 0, {failure("other", "Projects", with(kGone, kHidden))}),
            "The original Projects does not exist any more. A complete copy with a hidden name is on the desktop.");
        row("only a hidden copy, stop", ended(false, 1, 0, {failure("canceled", "Projects", with(kGone, kHidden))}),
            "The original Projects does not exist any more. A complete copy with a hidden name is on the desktop.");
        row("only a hidden copy, in a folder",
            ended(false, 1, 0, {failure("other", "Projects", with(kGone, kHidden))}, kInWork),
            "The original Projects does not exist any more. A complete copy with a hidden name is in Work.");
        // The original went while the copy read it, so nobody knows if the copy has all of it.
        row("incomplete", ended(true, 1, 1, {failure("other", "Projects", kDoubt)}),
            "Projects is on the desktop, but it can be incomplete. The original does not exist any more.");
        row("incomplete, in a folder",
            ended(true, 1, 1, {failure("other", "Projects", with(kDoubt, kNumbered))}, kInWork),
            "Projects 2 is in Work, but it can be incomplete. The original does not exist any more.");
        row("incomplete, hidden", ended(true, 1, 0, {failure("other", "Projects", with(kDoubt, kHidden))}),
            "The original Projects does not exist any more. A copy with a hidden name is on the desktop, but it can be "
            "incomplete.");
        row("incomplete, hidden in a folder",
            ended(true, 1, 0, {failure("other", "Projects", with(kDoubt, kHidden))}, kInWork),
            "The original Projects does not exist any more. A copy with a hidden name is in Work, but it can be "
            "incomplete.");
        const auto doubts = [](int count) {
            QVariantList failures{failure("other", "z", kGone)};
            for (int i = 0; i < count; ++i) {
                failures.append(failure("other", QByteArray(1, char('a' + i)), kDoubt));
            }
            return ended(true, count + 1, count + 1, failures);
        };
        const QByteArray three =
            "a is on the desktop, but it can be incomplete. The original does not exist any more. "
            "b is on the desktop, but it can be incomplete. The original does not exist any more. "
            "c is on the desktop, but it can be incomplete. The original does not exist any more. ";
        row("three of several incomplete", doubts(3),
            QByteArray(three + "1 more original does not exist any more.").constData());
        row("four of several incomplete", doubts(4),
            QByteArray(three + "2 more originals do not exist any more. 1 more copy can be incomplete.").constData());
        row("five of several incomplete", doubts(5),
            QByteArray(three + "3 more originals do not exist any more. 2 more copies can be incomplete.").constData());
        // The disk of the new one reported an error at the last write.
        row("write error", ended(true, 1, 1, {failure("other", "Projects", with(kWhole, kFault))}),
            "Projects is on the desktop. The original was not deleted. The disk reported an error. Check Projects.");
        row("write error, with a number",
            ended(true, 1, 1, {failure("other", "Projects", with(with(kDoubt, kNumbered), kFault))}),
            "Projects 2 is on the desktop, but it can be incomplete. The original does not exist any more. The disk "
            "reported an error. Check Projects 2.");
        row("write error, with a warning", ended(true, 1, 1, {failure("other", "Projects", with(kMore, kFault))}),
            "The original Projects has only a part of its files. Check the copy before you delete the original. The "
            "disk reported an error. Check Projects.");
        row("write error, only a hidden copy",
            ended(true, 1, 0, {failure("other", "Projects", with(with(kDoubt, kHidden), kFault))}),
            "The original Projects does not exist any more. A copy with a hidden name is on the desktop, but it can be "
            "incomplete.");
        row("write error, no new one", ended(false, 1, 0, {failure("diskFull", "Projects", kFault)}),
            "The disk is full. Projects is not copied.", "/Projects");
        const auto faults = [](int count) {
            QVariantList failures;
            for (int i = 0; i < count; ++i) {
                failures.append(failure("other", QByteArray(1, char('a' + i)), with(kWhole, kFault)));
            }
            return ended(true, 9, 9, failures);
        };
        const QByteArray kept =
            "a is on the desktop. The original was not deleted. b is on the desktop. The original "
            "was not deleted. c is on the desktop. The original was not deleted. ";
        const QByteArray checks = "The disk reported an error. Check a. Check b. Check c.";
        row("three write errors", faults(3), QByteArray(kept + checks).constData());
        row("four write errors", faults(4),
            QByteArray(kept + "1 more original is still there. " + checks + " Check 1 more item.").constData());
        row("five write errors", faults(5),
            QByteArray(kept + "2 more originals are still there. " + checks + " Check 2 more items.").constData());
        row("names are data in both", ended(true, 1, 1, {failure("other", "%2 %1", with(kDoubt, kFault))}, kInWork),
            "%2 %1 is in Work, but it can be incomplete. The original does not exist any more. The disk reported an "
            "error. Check %2 %1.");
        // Another file has the old name, so the user must know which one is the copy.
        row("original gone, with a number", ended(false, 1, 1, {failure("other", "Projects", with(kGone, kNumbered))}),
            "Projects 2 is on the desktop. The original does not exist any more.");
        row("original gone, with a number in a folder",
            ended(false, 1, 1, {failure("other", "Projects", with(kGone, kNumbered))}, kInWork),
            "Projects 2 is in Work. The original does not exist any more.");
        row("whole original, with a number", ended(true, 1, 1, {failure("other", "Projects", with(kWhole, kNumbered))}),
            "Projects 2 is on the desktop. The original was not deleted.");
        row("whole original, with a number in a folder",
            ended(true, 1, 1, {failure("other", "Projects", with(kWhole, kNumbered))}, kInWork),
            "Projects 2 is in Work. The original was not deleted.");
        row("one of several with a number",
            ended(true, 3, 2, {failure("diskFull", "a"), failure("other", "Projects", with(kGone, kNumbered))}),
            "The disk is full. 2 of 3 items are on the desktop. Projects 2 is on the desktop. The original does not "
            "exist any more.",
            "/a");
        // These sentences are about the original.
        row("only a hidden copy, with another name",
            ended(false, 1, 0, {failure("other", "Projects", with(with(kGone, kHidden), kNumbered))}),
            "The original Projects does not exist any more. A complete copy with a hidden name is on the desktop.");
        // The original is still there, so the card says no more than before.
        row("a hidden copy beside its original", ended(false, 1, 0, {failure("other", "Projects", kHidden)}),
            "An error occurred. Projects is not copied. A hidden part of it stays on the desktop.", "/Projects");
        row("no original at the start", ended(false, 1, 0, {failure("missing")}),
            "The original does not exist. Projects is not copied.");
        // Of several, the cause and the number come first when one has no new name.
        row("one of several is the only one", ended(true, 3, 3, {failure("other", "b", kGone)}),
            "b is on the desktop. The original does not exist any more.");
        row("one of several has only a hidden copy", ended(false, 3, 2, {failure("other", "b", with(kGone, kHidden))}),
            "An error occurred. 2 of 3 items are on the desktop. The original b does not exist any more. A complete "
            "copy with a hidden name is on the desktop.");
        row("one of several after a stop",
            ended(false, 3, 1, {failure("canceled", "b", kGone), failure("canceled", "c")}),
            "b is on the desktop. The original does not exist any more.");
        row("one of several with a hidden copy after a stop",
            ended(false, 3, 1, {failure("canceled", "b", with(kGone, kHidden)), failure("canceled", "c")}),
            "The original b does not exist any more. A complete copy with a hidden name is on the desktop.");
        row("a failure and an only one", ended(true, 3, 2, {failure("diskFull", "a"), failure("other", "b", kGone)}),
            "The disk is full. 2 of 3 items are on the desktop. b is on the desktop. The original does not exist any "
            "more.",
            "/a");
        // The cause is the one that "Try again" is for.
        row("a hidden copy before a full disk",
            ended(false, 4, 2, {failure("other", "a", with(kGone, kHidden)), failure("diskFull", "b")}),
            "The disk is full. 2 of 4 items are on the desktop. The original a does not exist any more. A complete "
            "copy with a hidden name is on the desktop.",
            "/b");
        // The only copies come before the originals that are still there.
        row("each kind of end",
            ended(true, 5, 3,
                  {failure("other", "a", kWhole), failure("other", "b", kGone), failure("diskFull", "c", kHidden),
                   failure("other", "d", with(kGone, kHidden)), failure("other", "e", kPart)}),
            "The disk is full. 3 of 5 items are on the desktop. The original d does not exist any more. A complete "
            "copy with a hidden name is on the desktop. b is on the desktop. The original does not exist any more. A "
            "hidden "
            "part of c stays on the desktop. The original e has only a part of its files. The complete one is on the "
            "desktop. a is on the desktop. The original was not deleted.",
            "/c");
        // The card names three of each kind, and first those with a hidden name. Each kind has its number.
        row("four only ones",
            ended(true, 4, 3,
                  {failure("other", "a", kGone), failure("canceled", "b", kGone), failure("other", "c", kGone),
                   failure("canceled", "d", with(kGone, kHidden))}),
            "The original d does not exist any more. A complete copy with a hidden name is on the desktop. a is on the "
            "desktop. The original does not exist any more. b is on the desktop. The original does not exist any more. "
            "1 more original does not exist any more.");
        row("three only ones",
            ended(true, 3, 3,
                  {failure("other", "a", kGone), failure("other", "b", kGone), failure("other", "c", kGone)}),
            "a is on the desktop. The original does not exist any more. b is on the desktop. The original does not "
            "exist "
            "any more. c is on the desktop. The original does not exist any more.");
        row("many of both kinds",
            ended(true, 9, 9,
                  {failure("other", "a", kWhole), failure("other", "b", kGone), failure("other", "c", kWhole),
                   failure("other", "d", kGone), failure("other", "e", kWhole), failure("other", "f", kGone),
                   failure("other", "g", kWhole), failure("other", "h", kGone), failure("other", "i", kGone)}),
            "b is on the desktop. The original does not exist any more. d is on the desktop. The original does not "
            "exist "
            "any more. f is on the desktop. The original does not exist any more. 2 more originals do not exist any "
            "more. a is on the desktop. The original was not deleted. c is on the desktop. The original was not "
            "deleted. "
            "e is on the desktop. The original was not deleted. 1 more original is still there.");
        // Names are data.
        row("the name of an only one", ended(true, 1, 1, {failure("other", "%2 %1", kGone)}, kInWork),
            "%2 %1 is in Work. The original does not exist any more.");
        row("the name of a hidden copy", ended(true, 1, 0, {failure("other", "%2 %1", with(kGone, kHidden))}, kInWork),
            "The original %2 %1 does not exist any more. A complete copy with a hidden name is in Work.");
        row("a name with a place", ended(true, 1, 1, {failure("other", "%2 %1", kWhole)}, kInWork),
            "%2 %1 is in Work. The original was not deleted.");
    }

    /// The new one has another name than the original, so the user must know which one to check.
    void theNameOfTheNewOne_data()
    {
        endColumns();
        const QVariantMap part = failure("other", "Projects", with(kPart, kNumbered));
        const QVariantMap more = failure("other", "Projects", with(kMore, kNumbered));
        end("part", ended(true, 1, 1, {part}),
            "The original Projects has only a part of its files. The complete one is Projects 2 on the desktop.");
        end("part in a folder", ended(true, 1, 1, {part}, kInWork),
            "The original Projects has only a part of its files. The complete one is Projects 2 in Work.");
        end("more", ended(true, 1, 1, {more}),
            "The original Projects has only a part of its files. Check Projects 2 before you delete the original.");
        end("more in a folder", ended(true, 1, 1, {more}, kInWork),
            "The original Projects has only a part of its files. Check Projects 2 before you delete the original.");
        end("part with a hidden name", ended(true, 1, 1, {with(part, kHidden)}),
            "The original Projects has only a part of its files. The complete one is Projects 2 on the desktop. A part "
            "of the original has a hidden name now.");
        // Each entry has its own.
        end("several", ended(true, 3, 3, {part, more, failure("other", "c", kPart)}),
            "The original Projects has only a part of its files. Check Projects 2 before you delete the original. The "
            "original Projects has only a part of its files. The complete one is Projects 2 on the desktop. The "
            "original c has only a part of its files. The complete one is on the desktop.");
        end("names are data",
            ended(true, 1, 1, {failure("other", "%2 %3", with(kPart, {{u"newLabel"_s, u"%1 %3"_s}}))}, kInWork),
            "The original %2 %3 has only a part of its files. The complete one is %1 %3 in Work.");
    }

    void theNameOfTheNewOne()
    {
        checkEnd();
    }

    /// The card names three, and the user cannot see the others in the folder.
    void manyHiddenCopies_data()
    {
        endColumns();
        const auto hidden = [](int count, const QVariantMap& more = {}) {
            QVariantList failures;
            for (int i = 0; i < count; ++i) {
                failures.append(failure("canceled", QByteArray(1, char('a' + i)), with(with(kGone, kHidden), more)));
            }
            return failures;
        };
        const QByteArray three =
            "The original a does not exist any more. A complete copy with a hidden name is on the desktop. The "
            "original "
            "b does not exist any more. A complete copy with a hidden name is on the desktop. The original c does not "
            "exist any more. A complete copy with a hidden name is on the desktop.";
        const auto inWork = [](QByteArray text) {
            return text.replace("on the desktop", "in Work");
        };
        end("three", ended(true, 3, 0, hidden(3)), three);
        end("four", ended(true, 4, 0, hidden(4)),
            three
                + " 1 more original does not exist any more. 1 more complete copy with a hidden name is on the "
                  "desktop.");
        const QByteArray five = three
            + " 2 more originals do not exist any more. 2 more complete copies with a hidden name are on the desktop.";
        end("five", ended(true, 5, 0, hidden(5)), five);
        end("four in a folder", ended(true, 4, 0, hidden(4), kInWork),
            inWork(three)
                + " 1 more original does not exist any more. 1 more complete copy with a hidden name is in Work.");
        end("five in a folder", ended(true, 5, 0, hidden(5), kInWork), inWork(five));
        // Those with a name are only one of the originals that are gone.
        end("five and two with a name",
            ended(true, 7, 2, hidden(5) + QVariantList{failure("other", "y", kGone), failure("other", "z", kGone)}),
            three
                + " 4 more originals do not exist any more. 2 more complete copies with a hidden name are on the "
                  "desktop.");
        end("three and two with a name",
            ended(true, 5, 2, hidden(3) + QVariantList{failure("canceled", "y", kGone), failure("other", "z", kGone)}),
            three + " 2 more originals do not exist any more.");
        end("four in a moved folder", ended(true, 4, 0, hidden(4, kMoved), kInWork),
            "The original a does not exist any more. The folder Work was moved. A complete copy with a hidden name is "
            "in it. The original b does not exist any more. A complete copy with a hidden name is in it. The original "
            "c does not exist any more. A complete copy with a hidden name is in it. 1 more original does not exist "
            "any more. 1 more complete copy with a hidden name is in it.");
        end("five in a moved folder", ended(true, 5, 0, hidden(5, kMoved), kInWork),
            "The original a does not exist any more. The folder Work was moved. A complete copy with a hidden name is "
            "in it. The original b does not exist any more. A complete copy with a hidden name is in it. The original "
            "c does not exist any more. A complete copy with a hidden name is in it. 2 more originals do not exist any "
            "more. 2 more complete copies with a hidden name are in it.");
        for (const char* const state : {"deleted", "notFound"}) {
            end(QByteArray("five, ") + state,
                ended(true, 5, 0, hidden(5, {{u"targetFolder"_s, QLatin1String(state)}}), kInWork),
                "The original a does not exist any more. The folder Work is not available. A complete copy with a "
                "hidden name was in it. The original b does not exist any more. A complete copy with a hidden name was "
                "in it. The original c does not exist any more. A complete copy with a hidden name was in it. 2 more "
                "originals do not exist any more. 2 more complete copies with a hidden name were in it.");
            end(QByteArray("five with a cause, ") + state,
                ended(false, 5, 0,
                      hidden(5, {{u"cause"_s, u"folderUnusable"_s}, {u"targetFolder"_s, QLatin1String(state)}}),
                      kInWork),
                "The folder Work is not available. 0 of 5 items were in it. The original a does not exist any more. A "
                "complete copy with a hidden name was in it. The original b does not exist any more. A complete copy "
                "with a hidden name was in it. The original c does not exist any more. A complete copy with a hidden "
                "name was in it. 2 more originals do not exist any more. 2 more complete copies with a hidden name "
                "were "
                "in it.");
            end(QByteArray("four, ") + state,
                ended(true, 4, 0, hidden(4, {{u"targetFolder"_s, QLatin1String(state)}}), kInWork),
                "The original a does not exist any more. The folder Work is not available. A complete copy with a "
                "hidden name was in it. The original b does not exist any more. A complete copy with a hidden name was "
                "in it. The original c does not exist any more. A complete copy with a hidden name was in it. 1 more "
                "original does not exist any more. 1 more complete copy with a hidden name was in it.");
        }
        end("four with a cause", ended(false, 4, 0, hidden(4, {{u"cause"_s, u"invalidName"_s}})),
            "The disk does not accept the name. 0 of 4 items are on the desktop. " + three
                + " 1 more original does not exist any more. 1 more complete copy with a hidden name is on the "
                  "desktop.");
    }

    void manyHiddenCopies()
    {
        checkEnd();
    }

    void aTargetFolderThatWasMoved_data()
    {
        endColumns();
        QTest::addColumn<bool>("hasRetry");
        const auto moved = [](const char* cause, const char* label, const QVariantMap& more = {}) {
            return failure(cause, label, with(more, kMoved));
        };
        // Each one with a folder and with the desktop.
        const auto both = [](const char* tag, const QVariantMap& task, const QByteArray& text) {
            end(QByteArray(tag) + ", folder", with(task, kInWork), text) << false;
            end(QByteArray(tag) + ", desktop", task,
                QByteArray(text)
                    .replace("The folder Work was moved", "The desktop folder was moved")
                    .replace("in Work", "on the desktop"))
                << false;
        };
        // The approved ones.
        both("only the copy", ended(true, 1, 1, {moved("other", "Projects", kGone)}),
             "The original Projects does not exist any more. The folder Work was moved. The copy is in it.");
        both("only a hidden copy", ended(false, 1, 0, {moved("folderUnusable", "Projects", with(kGone, kHidden))}),
             "The original Projects does not exist any more. The folder Work was moved. A complete copy with a hidden "
             "name is in it.");
        both("several", ended(false, 9, 3, {moved("folderUnusable", "a"), moved("folderUnusable", "b")}),
             "The folder Work was moved. 3 of 9 items are in it.");
        both("one of several", ended(false, 9, 1, {moved("folderUnusable", "a")}),
             "The folder Work was moved. 1 of 9 items is in it.");
        both("whole original", ended(true, 1, 1, {moved("other", "Projects", kWhole)}),
             "The folder Work was moved. The copy of Projects is in it. The original was not deleted.");
        // One entry that has no new one.
        both("not copied", ended(false, 1, 0, {moved("folderUnusable", "Projects")}),
             "The folder Work was moved. Projects is not copied.");
        both("not moved", ended(true, 1, 0, {moved("folderUnusable", "Projects")}),
             "The folder Work was moved. Projects is not moved.");
        both("not copied, with no known cause", ended(false, 1, 0, {moved("other", "Projects")}),
             "The folder Work was moved. Projects is not copied.");
        both("not copied, with a cause of its own", ended(false, 1, 0, {moved("diskFull", "Projects")}),
             "The disk is full. The folder Work was moved. Projects is not copied.");
        both("a hidden part", ended(false, 1, 0, {moved("canceled", "Projects", kHidden)}),
             "The folder Work was moved. Projects is not copied. A hidden part of Projects stays in it.");
        // A part of the original.
        both("part", ended(true, 1, 1, {moved("other", "Projects", kPart)}),
             "The original Projects has only a part of its files. The folder Work was moved. The complete one is in "
             "it.");
        both(
            "part with a number", ended(true, 1, 1, {moved("other", "Projects", with(kPart, kNumbered))}),
            "The original Projects has only a part of its files. The folder Work was moved. The complete one is in it, "
            "with the name Projects 2.");
        both(
            "part with a hidden name", ended(true, 1, 1, {moved("other", "Projects", with(kPart, kHidden))}),
            "The original Projects has only a part of its files. The folder Work was moved. The complete one is in it. "
            "A part of the original has a hidden name now.");
        both("more", ended(true, 1, 1, {moved("other", "Projects", kMore)}),
             "The original Projects has only a part of its files. The folder Work was moved. Check the copy in it "
             "before "
             "you delete the original.");
        both("more with a number", ended(true, 1, 1, {moved("other", "Projects", with(kMore, kNumbered))}),
             "The original Projects has only a part of its files. The folder Work was moved. Check Projects 2 before "
             "you "
             "delete the original.");
        both("more with a hidden name", ended(true, 1, 1, {moved("other", "Projects", with(kMore, kHidden))}),
             "The original Projects has only a part of its files. A part of the original has a hidden name now. The "
             "folder Work was moved. Check the copy in it before you delete the original.");
        // The original is still there.
        both("whole original with a hidden name",
             ended(true, 1, 1, {moved("other", "Projects", with(kWhole, kHidden))}),
             "The folder Work was moved. The copy of Projects is in it. The original was not deleted. A part of the "
             "original has a hidden name now.");
        // The card names the folder one time.
        both("each kind of end",
             ended(true, 7, 3,
                   {failure("other", "a", kWhole), failure("other", "b", kGone), moved("folderUnusable", "c", kHidden),
                    moved("other", "d", with(kGone, kHidden)), moved("folderUnusable", "e")}),
             "The folder Work was moved. 3 of 7 items are in it. The original d does not exist any more. A complete "
             "copy with a hidden name is in it. The original b does not exist any more. The copy is in it. A hidden "
             "part of c stays in it. The copy of a is in it. The original was not deleted.");
        // The user must act on the warning, so it comes last, also behind the number of the others.
        both("a warning and others",
             ended(true, 9, 5,
                   {moved("other", "a", kMore), moved("other", "b", kPart), moved("other", "c", kWhole),
                    moved("folderUnusable", "d")}),
             "The folder Work was moved. 4 of 9 items are in it. The original b has only a part of its files. The "
             "complete b is in it. The copy of c is in it. The original was not deleted. The original a has only a "
             "part of its files. Check the copy before you delete the original.");
        // With other sentences between the folder and the warning, "in it" can mean the original.
        both(
            "a warning with a hidden name, and others",
            ended(true, 9, 5, {moved("folderUnusable", "d"), moved("other", "a", with(kMore, kHidden))}),
            "The folder Work was moved. 4 of 9 items are in it. The original a has only a part of its files. A part of "
            "the original has a hidden name now. Check the copy before you delete the original.");
        both("two parts, one with a number",
             ended(true, 2, 2, {moved("other", "Photos", kPart), moved("other", "Projects", with(kPart, kNumbered))}),
             "The original Photos has only a part of its files. The folder Work was moved. The complete Photos is in "
             "it. The original Projects has only a part of its files. The complete Projects is in it, with the name "
             "Projects 2.");
        both("two warnings", ended(true, 2, 2, {moved("other", "a", kMore), moved("other", "b", kMore)}),
             "The original a has only a part of its files. The folder Work was moved. Check the copy in it before you "
             "delete the original. The original b has only a part of its files. Check the copy before you delete the "
             "original.");
        const QByteArray three =
            "The original a has only a part of its files. The folder Work was moved. Check the copy "
            "in it before you delete the original. The original b has only a part of its files. "
            "Check the copy before you delete the original. The original c has only a part of its "
            "files. Check the copy before you delete the original. 1 more original is still there.";
        both("four warnings",
             ended(true, 4, 4,
                   {moved("other", "a", kMore), moved("other", "b", kMore), moved("other", "c", kMore),
                    moved("other", "d", kMore)}),
             three);
        both("three warnings and a whole original",
             ended(true, 4, 4,
                   {moved("other", "a", kMore), moved("other", "b", kMore), moved("other", "c", kMore),
                    moved("other", "d", kWhole)}),
             three);
        both(
            "a later failure has nothing to do with the folder",
            ended(false, 9, 3, {moved("folderUnusable", "a"), failure("other", "b", kWhole)}),
            "The folder Work was moved. 3 of 9 items are in it. The copy of b is in it. The original was not deleted.");
        both("a warning and more originals",
             ended(true, 5, 5,
                   {moved("other", "a", kMore), moved("other", "b", kWhole), moved("other", "c", kWhole),
                    moved("other", "d", kWhole), moved("other", "e", kWhole)}),
             "The folder Work was moved. The copy of b is in it. The original was not deleted. The copy of c is in it. "
             "The original was not deleted. 2 more originals are still there. The original a has only a part of its "
             "files. Check the copy before you delete the original.");
        both("two only copies", ended(true, 3, 3, {failure("other", "a", kGone), moved("other", "b", kGone)}),
             "The original a does not exist any more. The folder Work was moved. The copy is in it. The original b "
             "does not exist any more. The copy is in it.");
        both("two whole originals", ended(true, 3, 3, {moved("other", "a", kWhole), moved("canceled", "b", kWhole)}),
             "The folder Work was moved. The copy of a is in it. The original was not deleted. The copy of b is in it. "
             "The original was not deleted.");
        // The first fault of a copy counts, also when the folder moved after it.
        both("a full disk and the folder", ended(false, 9, 3, {moved("diskFull", "a")}),
             "The disk is full. The folder Work was moved. 3 of 9 items are in it.");
        both("a full disk and the folder, an only copy",
             ended(false, 2, 1, {moved("diskFull", "a", with(kGone, kHidden))}),
             "The disk is full. The folder Work was moved. 1 of 2 items is in it. The original a does not exist any "
             "more. A complete copy with a hidden name is in it.");
        both("another program and the folder", ended(false, 9, 3, {moved("changed", "a")}),
             "Another program changed the files. The folder Work was moved. 3 of 9 items are in it.");
        // This one tells nothing beside the folder.
        both("no known cause and the folder", ended(true, 9, 3, {moved("other", "a")}),
             "The folder Work was moved. 3 of 9 items are in it.");
        both("a second cause of its own", ended(true, 9, 3, {moved("other", "a"), moved("readOnlyDisk", "b")}),
             "The disk is read-only. The folder Work was moved. 3 of 9 items are in it.");
        both("no known cause before the folder",
             ended(false, 9, 3, {failure("other", "a"), moved("folderUnusable", "b")}),
             "An error occurred. The folder Work was moved. 3 of 9 items are in it.");
        // Another cause before, and then the folder.
        both("a full disk before", ended(false, 9, 3, {failure("diskFull", "a"), moved("folderUnusable", "b")}),
             "The disk is full. The folder Work was moved. 3 of 9 items are in it.");
        both(
            "a cause of an only copy before",
            ended(true, 3, 2, {failure("invalidName", "a", with(kGone, kHidden)), moved("canceled", "b", kWhole)}),
            "The disk does not accept the name. The folder Work was moved. 2 of 3 items are in it. The original a does "
            "not exist any more. A complete copy with a hidden name is in it. The copy of b is in it. The original was "
            "not deleted.");
        both("the folder is the cause of both",
             ended(false, 9, 3, {failure("folderUnusable", "a"), moved("other", "b")}),
             "The folder Work was moved. 3 of 9 items are in it.");
        both("whole original with a number", ended(true, 1, 1, {moved("other", "Projects", with(kWhole, kNumbered))}),
             "The folder Work was moved. The copy of Projects is in it, with the name Projects 2. The original was not "
             "deleted.");
        both("only the copy with a number", ended(true, 1, 1, {moved("other", "Projects", with(kGone, kNumbered))}),
             "The original Projects does not exist any more. The folder Work was moved. The copy Projects 2 is in it.");
        both("only a hidden copy, with a number",
             ended(true, 1, 0, {moved("other", "Projects", with(with(kGone, kNumbered), kHidden))}),
             "The original Projects does not exist any more. The folder Work was moved. A complete copy with a hidden "
             "name is in it.");
        both("incomplete", ended(true, 1, 1, {moved("other", "Projects", kDoubt)}),
             "The original Projects does not exist any more. The folder Work was moved. The copy is in it, but it can "
             "be incomplete.");
        both("incomplete, with a number", ended(true, 1, 1, {moved("other", "Projects", with(kDoubt, kNumbered))}),
             "The original Projects does not exist any more. The folder Work was moved. The copy Projects 2 is in it, "
             "but it can be incomplete.");
        both(
            "incomplete, hidden", ended(true, 1, 0, {moved("other", "Projects", with(kDoubt, kHidden))}),
            "The original Projects does not exist any more. The folder Work was moved. A copy with a hidden name is in "
            "it, but it can be incomplete.");
        both("write error", ended(true, 1, 1, {moved("other", "Projects", with(kDoubt, kFault))}),
             "The original Projects does not exist any more. The folder Work was moved. The copy is in it, but it can "
             "be incomplete. The disk reported an error. Check Projects.");
        end("names are data", ended(true, 1, 1, {moved("other", "%2 %1", kGone)}, {{u"place"_s, u"%1 $&"_s}}),
            "The original %2 %1 does not exist any more. The folder %1 $& was moved. The copy is in it.")
            << false;
        end("hidden names are data",
            ended(true, 1, 0, {moved("other", "%2 %1", with(kGone, kHidden))}, {{u"place"_s, u"%1 $&"_s}}),
            "The original %2 %1 does not exist any more. The folder %1 $& was moved. A complete copy with a hidden "
            "name is in it.")
            << false;
        const QVariantMap other{{u"newLabel"_s, u"%1 %3"_s}};
        const QVariantMap strange{{u"place"_s, u"%1 $&"_s}};
        end("two names are data", ended(true, 1, 1, {moved("other", "%2 %1", with(kWhole, other))}, strange),
            "The folder %1 $& was moved. The copy of %2 %1 is in it, with the name %1 %3. The original was not "
            "deleted.")
            << false;
        end("the new name of a complete one is data",
            ended(true, 1, 1, {moved("other", "%2 %1", with(kPart, other))}, strange),
            "The original %2 %1 has only a part of its files. The folder %1 $& was moved. The complete one is in it, "
            "with "
            "the name %1 %3.")
            << false;
        // The card knows only three values.
        end("another value",
            ended(false, 9, 3, {failure("folderUnusable", "a", {{u"targetFolder"_s, u"elsewhere"_s}})}, kInWork),
            "The folder is not available. 3 of 9 items are in Work.")
            << true;
    }

    void aTargetFolderThatWasMoved()
    {
        QFETCH(const bool, hasRetry);
        checkEnd(hasRetry);
    }

    /// A stop by the user that left nothing behind is no news, also with a moved folder.
    void aStopWithAMovedFolder()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{ended(false, 4, 1, {failure("canceled", "a", kMoved)}, kInWork)});
        QVERIFY(!s.dialog->isVisible());
    }

    void aTargetFolderThatIsNotAvailable_data()
    {
        endColumns();
        QTest::addColumn<bool>("hasRetry");
        for (const char* const state : {"deleted", "notFound"}) {
            const QVariantMap away{{u"targetFolder"_s, QLatin1String(state)}};
            const auto failed = [&away](const char* cause, const char* label, const QVariantMap& more = {}) {
                return failure(cause, label, with(more, away));
            };
            const auto both = [state](const char* tag, const QVariantMap& task, const QByteArray& text,
                                      bool canComeBack = false) {
                // Only a folder that is not found can be there again.
                const bool hasRetry = canComeBack && state == "notFound"_ba;
                const QByteArray name = QByteArray(state) + ", " + tag;
                end(name + ", folder", with(task, kInWork), text) << hasRetry;
                end(name + ", desktop", task,
                    QByteArray(text)
                        .replace("The folder Work is", "The desktop folder is")
                        .replace("in Work", "on the desktop"))
                    << hasRetry;
            };
            both(
                "only the copy", ended(true, 1, 1, {failed("other", "Projects", kGone)}),
                "The original Projects does not exist any more. The folder Work is not available. The copy was in it.");
            both("several", ended(false, 9, 3, {failed("folderUnusable", "a"), failed("folderUnusable", "b")}),
                 "The folder Work is not available. 3 of 9 items were in it.", true);
            both("one of several", ended(false, 9, 1, {failed("folderUnusable", "a")}),
                 "The folder Work is not available. 1 of 9 items was in it.", true);
            both("several and an only copy",
                 ended(true, 9, 3, {failure("other", "a", kGone), failed("folderUnusable", "b")}),
                 "The folder Work is not available. 3 of 9 items were in it. The original a does not exist any more. "
                 "The copy was in it.",
                 true);
            // The folder is at one place, so the newest value counts.
            both("moved before",
                 ended(false, 9, 3, {failure("folderUnusable", "a", kMoved), failed("folderUnusable", "b")}),
                 "The folder Work is not available. 3 of 9 items were in it.", true);
            // Nobody can check it there.
            both(
                "incomplete with a write error", ended(true, 1, 1, {failed("other", "Projects", with(kDoubt, kFault))}),
                "The original Projects does not exist any more. The folder Work is not available. The copy was in it.");
            QVariantList doubts;
            for (const char* const name : {"a", "b", "c", "d"}) {
                doubts.append(failed("other", name, kDoubt));
            }
            both("four incomplete", ended(true, 4, 4, doubts),
                 "The original a does not exist any more. The folder Work is not available. The copy was in it. The "
                 "original b does not exist any more. The copy was in it. The original c does not exist any more. The "
                 "copy was in it. 1 more original does not exist any more.");
            both("incomplete with a number", ended(true, 1, 1, {failed("other", "Projects", with(kDoubt, kNumbered))}),
                 "The original Projects does not exist any more. The folder Work is not available. The copy Projects 2 "
                 "was in it.");
            both(
                "incomplete and hidden", ended(true, 1, 0, {failed("other", "Projects", with(kDoubt, kHidden))}),
                "The original Projects does not exist any more. The folder Work is not available. A copy with a hidden "
                "name was in it.");
            both("only a hidden copy", ended(false, 1, 0, {failed("other", "Projects", with(kGone, kHidden))}),
                 "The original Projects does not exist any more. The folder Work is not available. A complete copy "
                 "with a hidden name was in it.");
            both("whole original", ended(true, 1, 1, {failed("other", "Projects", kWhole)}),
                 "The folder Work is not available. The copy of Projects was in it. The original was not deleted.");
            both("each kind of end",
                 ended(true, 7, 3,
                       {failure("other", "a", kWhole), failure("other", "b", kGone),
                        failed("other", "d", with(kGone, kHidden)), failed("folderUnusable", "e")}),
                 "The folder Work is not available. 3 of 7 items were in it. The original d does not exist any more. A "
                 "complete copy with a hidden name was in it. The original b does not exist any more. The copy was in "
                 "it. The copy of a was in it. The original was not deleted.",
                 true);
            both("a full disk and the folder", ended(false, 9, 3, {failed("diskFull", "a")}),
                 "The disk is full. The folder Work is not available. 3 of 9 items were in it.", true);
            const QVariantMap place{{u"place"_s, u"%1 $&"_s}};
            const QByteArray data = QByteArray(state) + ", names are data";
            end(data + ", copy", ended(true, 1, 1, {failed("other", "%2 %1", kGone)}, place),
                "The original %2 %1 does not exist any more. The folder %1 $& is not available. The copy was in it.")
                << false;
            end(data + ", hidden copy", ended(true, 1, 0, {failed("other", "%2 %1", with(kGone, kHidden))}, place),
                "The original %2 %1 does not exist any more. The folder %1 $& is not available. A complete copy with a "
                "hidden name was in it.")
                << false;
            end(data + ", original", ended(true, 1, 1, {failed("other", "%2 %1", kWhole)}, place),
                "The folder %1 $& is not available. The copy of %2 %1 was in it. The original was not deleted.")
                << false;
            end(data + ", several", ended(false, 9, 3, {failed("folderUnusable", "%2 %1")}, place),
                "The folder %1 $& is not available. 3 of 9 items were in it.")
                << (state == "notFound"_ba);
            both("not copied", ended(false, 1, 0, {failed("folderUnusable", "Projects")}),
                 "The folder Work is not available. Projects is not copied.", true);
            both("not moved", ended(true, 1, 0, {failed("folderUnusable", "Projects")}),
                 "The folder Work is not available. Projects is not moved.", true);
            both("a hidden part", ended(false, 1, 0, {failed("canceled", "Projects", kHidden)}),
                 "The folder Work is not available. Projects is not copied. A hidden part of Projects was in it.");
            both("part", ended(true, 1, 1, {failed("other", "Projects", kPart)}),
                 "The original Projects has only a part of its files. The folder Work is not available. The complete "
                 "one "
                 "was in it.");
            both(
                "more", ended(true, 1, 1, {failed("other", "Projects", kMore)}),
                "The original Projects has only a part of its files. The folder Work is not available. The copy was in "
                "it.");
            both("more with a number", ended(true, 1, 1, {failed("other", "Projects", with(kMore, kNumbered))}),
                 "The original Projects has only a part of its files. The folder Work is not available. The copy "
                 "Projects 2 was in it.");
            both("whole original with a number",
                 ended(true, 1, 1, {failed("other", "Projects", with(kWhole, kNumbered))}),
                 "The folder Work is not available. The copy of Projects was in it, with the name Projects 2. The "
                 "original was not deleted.");
            both("only the copy with a number",
                 ended(true, 1, 1, {failed("other", "Projects", with(kGone, kNumbered))}),
                 "The original Projects does not exist any more. The folder Work is not available. The copy Projects 2 "
                 "was in it.");
            both("part with a number", ended(true, 1, 1, {failed("other", "Projects", with(kPart, kNumbered))}),
                 "The original Projects has only a part of its files. The folder Work is not available. The complete "
                 "one was in it, with the name Projects 2.");
            both("part with a hidden name", ended(true, 1, 1, {failed("other", "Projects", with(kPart, kHidden))}),
                 "The original Projects has only a part of its files. The folder Work is not available. The complete "
                 "one "
                 "was in it. A part of the original has a hidden name now.");
            both(
                "more with a hidden name", ended(true, 1, 1, {failed("other", "Projects", with(kMore, kHidden))}),
                "The original Projects has only a part of its files. A part of the original has a hidden name now. The "
                "folder Work is not available. The copy was in it.");
            both("whole original with a hidden name",
                 ended(true, 1, 1, {failed("other", "Projects", with(kWhole, kHidden))}),
                 "The folder Work is not available. The copy of Projects was in it. The original was not deleted. A "
                 "part "
                 "of the original has a hidden name now.");
            both("a hidden part, with a cause", ended(false, 1, 0, {failed("folderUnusable", "Projects", kHidden)}),
                 "The folder Work is not available. Projects is not copied. A hidden part of Projects was in it.",
                 true);
            both("four warnings",
                 ended(true, 4, 4,
                       {failed("other", "a", kMore), failed("other", "b", kMore), failed("other", "c", kMore),
                        failed("other", "d", kMore)}),
                 "The original a has only a part of its files. The folder Work is not available. The copy of a "
                 "was in it. The original b has only a part of its files. The copy of b was in it. The original c has "
                 "only a part of its files. The copy of c was in it. 1 more original is still there.");
            both("two parts, one with a number",
                 ended(true, 2, 2,
                       {failed("other", "Photos", kPart), failed("other", "Projects", with(kPart, kNumbered))}),
                 "The original Photos has only a part of its files. The folder Work is not available. The complete "
                 "Photos was in it. The original Projects has only a part of its files. The complete Projects was in "
                 "it, with the name Projects 2.");
            both("two copies, one with a number",
                 ended(true, 2, 2,
                       {failed("other", "Photos", kMore), failed("other", "Projects", with(kMore, kNumbered))}),
                 "The original Photos has only a part of its files. The folder Work is not available. The copy of "
                 "Photos was in it. The original Projects has only a part of its files. The copy of Projects was in "
                 "it, with the name Projects 2.");
            both("a hidden part of one of several",
                 ended(false, 4, 1, {failed("folderUnusable", "a", kHidden), failed("folderUnusable", "b")}),
                 "The folder Work is not available. 1 of 4 items was in it. A hidden part of a was in it.", true);
        }
    }

    void aTargetFolderThatIsNotAvailable()
    {
        QFETCH(const bool, hasRetry);
        checkEnd(hasRetry);
    }

    void theEnds()
    {
        QFETCH(const QVariantMap, task);
        QFETCH(const QString, text);
        QFETCH(const QString, again);
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{task});
        QCOMPARE(s.texts().last(), text);
        QCOMPARE(s.button(u"Try again"_s) != nullptr, !again.isEmpty());
        if (!again.isEmpty()) {
            s.click(u"Try again"_s);
            QCOMPARE(s.asked(), QStringList{u"retry 3 "_s + again});
        }
        QCOMPARE(s.warnings, QStringList());
    }

    /// The disk did not show if the original is gone.
    void anOriginalThatCanBeThere_data()
    {
        endColumns();
        const QVariantMap away{{u"targetFolder"_s, u"notFound"_s}};
        // Each one with a folder and with the desktop, and as a move and a copy.
        const auto both = [](const QByteArray& tag, int count, int done, const QVariantList& failures,
                             const QByteArray& text) {
            for (const bool isMove : {true, false}) {
                const QByteArray way = tag + (isMove ? ", move" : ", copy");
                end(way + ", folder", ended(isMove, count, done, failures, kInWork), text);
                end(way + ", desktop", ended(isMove, count, done, failures),
                    QByteArray(text)
                        .replace("The folder Work", "The desktop folder")
                        .replace("in Work", "on the desktop"));
            }
        };
        const auto one = [&both](const QByteArray& tag, const QVariantMap& more, const QByteArray& text) {
            for (const char* const cause : {"other", "canceled"}) {
                both(tag + ", " + cause, 1, more.contains(u"hiddenRest"_s) ? 0 : 1, {failure(cause, "Projects", more)},
                     text);
            }
        };
        // The approved ones.
        one("seen", kUnsure, "Projects is in Work. The original can still be there.");
        one("not seen", kNoLook, "Projects can be in Work. The original can still be there. Check both.");
        // The original was seen, or it is known to be gone.
        one("whole", with(kWhole, {{u"originalCanBeThere"_s, true}}),
            "Projects is in Work. The original was not deleted.");
        one("gone", with(kGone, {{u"originalCanBeThere"_s, false}}),
            "Projects is in Work. The original does not exist any more.");
        one("seen, with a number", with(kUnsure, kNumbered), "Projects 2 is in Work. The original can still be there.");
        one("not seen, with a number", with(kNoLook, kNumbered),
            "Projects 2 can be in Work. The original can still be there. Check both.");
        one("not seen, with a write error", with(kNoLook, kFault),
            "Projects can be in Work. The original can still be there. Check both. The disk reported an error. Check "
            "Projects.");
        one("hidden", with(kUnsure, kHidden),
            "The original Projects can still be there. A complete copy with a hidden name is in Work.");
        one("hidden, not seen", with(kNoLook, kHidden),
            "The original Projects can still be there. A copy with a hidden name can be in Work. Check both.");
        const QByteArray first = "The original Projects can still be there. The folder Work ";
        one("seen, moved", with(kUnsure, kMoved), first + "was moved. The copy is in it.");
        one("not seen, moved", with(kNoLook, kMoved), first + "was moved. The copy can be in it. Check both.");
        one("seen, moved, with a number", with(with(kUnsure, kNumbered), kMoved),
            first + "was moved. The copy Projects 2 is in it.");
        one("not seen, moved, with a number", with(with(kNoLook, kNumbered), kMoved),
            first + "was moved. The copy Projects 2 can be in it. Check both.");
        one("hidden, moved", with(with(kUnsure, kHidden), kMoved),
            first + "was moved. A complete copy with a hidden name is in it.");
        one("hidden, not seen, moved", with(with(kNoLook, kHidden), kMoved),
            first + "was moved. A copy with a hidden name can be in it. Check both.");
        const QVariantMap part{{u"isOriginalHidden"_s, true}};
        one("a hidden original", with(kUnsure, part),
            "Projects is in Work. The original can still be there. A part of the original has a hidden name now.");
        one("a hidden original, not seen, moved", with(with(kNoLook, part), kMoved),
            first + "was moved. The copy can be in it. Check both. A part of the original has a hidden name now.");
        // Nobody can check it there.
        one("seen, away", with(kUnsure, away), first + "is not available. The copy was in it.");
        one("not seen, away", with(kNoLook, away), first + "is not available. The copy can be in it.");
        one("seen, away, with a number", with(with(kUnsure, kNumbered), away),
            first + "is not available. The copy Projects 2 was in it.");
        one("not seen, away, with a number", with(with(kNoLook, kNumbered), away),
            first + "is not available. The copy Projects 2 can be in it.");
        one("hidden, away", with(with(kUnsure, kHidden), away),
            first + "is not available. A complete copy with a hidden name was in it.");
        one("hidden, not seen, away", with(with(kNoLook, kHidden), away),
            first + "is not available. A copy with a hidden name can be in it.");

        // The rest of several.
        const auto many = [](int unsure, int gone) {
            QVariantList failures;
            for (int i = 0; i < unsure + gone; ++i) {
                failures.append(failure("other", QByteArray(1, char('a' + i)), i < unsure ? kUnsure : kGone));
            }
            return failures;
        };
        const QByteArray three =
            "a is in Work. The original can still be there. b is in Work. The original can still be there. c is in "
            "Work. The original can still be there.";
        both("three", 3, 3, many(3, 0), three);
        both("four", 4, 4, many(4, 0), three + " 1 more original can still be there.");
        both("six", 6, 6, many(6, 0), three + " 3 more originals can still be there.");
        both("the rest is of both kinds", 6, 6, many(4, 2),
             three + " 2 more originals do not exist any more. 1 more original can still be there.");
        both("the rest is gone", 5, 5, many(3, 2), three + " 2 more originals do not exist any more.");
        const QVariantList doubts{failure("other", "a", kNoLook), failure("other", "b", kNoLook),
                                  failure("other", "c", kNoLook), failure("other", "d", kNoLook)};
        const QByteArray checks =
            "a can be in Work. The original can still be there. Check both. b can be in Work. The original can still "
            "be there. Check both. c can be in Work. The original can still be there. Check both.";
        both("four that nobody saw", 4, 4, doubts,
             checks + " 1 more original can still be there. 1 more copy can be incomplete.");
        // The number tells only of those that are there for sure.
        const QVariantList mixed{failure("specialFile", "s"), failure("other", "a", kNoLook),
                                 failure("other", "b", kUnsure)};
        both("the number", 5, 4, mixed,
             "A pipe, a socket or a device cannot be copied. 3 of 5 items are in Work. a can be in Work. The original "
             "can still be there. Check both. b is in Work. The original can still be there.");
        // A copy with only a hidden name is not in it.
        both("the number with a hidden copy", 5, 3,
             {failure("specialFile", "s"), failure("other", "a", with(kNoLook, kHidden))},
             "A pipe, a socket or a device cannot be copied. 3 of 5 items are in Work. The original a can still be "
             "there. A copy with a hidden name can be in Work. Check both.");
    }

    /// No row has "Try again", because the entry can be in both places.
    void anOriginalThatCanBeThere()
    {
        checkEnd();
    }

    /// "Try again" takes the entry that has no new one, and not the ones that can be in both places.
    void aSecondTryLeavesAnUnsureOriginal()
    {
        DialogScene s(kTasks);
        s.set("tasks",
              QVariantList{ended(true, 3, 2,
                                 {failure("noPermission", "a", kNoLook), failure("noPermission", "b"),
                                  failure("noPermission", "c", kUnsure)})});
        s.click(u"Try again"_s);
        QCOMPARE(s.asked(), QStringList{u"retry 3 /b"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    /// A "Replace" that failed, and the old one did not come back.
    void anOldFileInTheTrash_data()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("hasRetry");
        const auto row = [](const char* tag, const QVariantMap& task, const char* text, bool hasRetry = false) {
            QTest::newRow(tag) << task << QString::fromLatin1(text) << hasRetry;
        };
        const QVariantMap seen{{u"oldInTrash"_s, u"seen"_s}};
        const QVariantMap maybe{{u"oldInTrash"_s, u"maybe"_s}};
        const QVariantMap gone{{u"oldInTrash"_s, u"gone"_s}};
        row("copy", ended(false, 1, 0, {failure("noPermission", "Projects", seen)}),
            "You do not have permission. Projects is not copied. The old Projects is in the trash.", true);
        row("move, no look", ended(true, 1, 0, {failure("noPermission", "Projects", maybe)}, kInWork),
            "You do not have permission. Projects is not moved. The old Projects can be in the trash.", true);
        row("not in the trash",
            ended(true, 1, 0, {failure("noPermission", "Projects", {{u"oldInTrash"_s, QString()}})}),
            "You do not have permission. Projects is not moved.", true);
        row("stop", ended(true, 1, 0, {failure("canceled", "Projects", seen)}),
            "Projects is not moved. The old Projects is in the trash.");
        row("a moved folder", ended(true, 1, 0, {failure("folderUnusable", "Projects", with(seen, kMoved))}, kInWork),
            "The folder Work was moved. Projects is not moved. The old Projects is in the trash.");
        row("the copy has a number",
            ended(false, 1, 1, {failure("other", "Projects", with(with(kWhole, kNumbered), seen))}),
            "Projects 2 is on the desktop. The original was not deleted. The old Projects is in the trash.");
        row("the original can be there", ended(true, 1, 1, {failure("other", "Projects", with(kNoLook, seen))}),
            "Projects can be on the desktop. The original can still be there. Check both. The old Projects is in the "
            "trash.");
        row("names are data", ended(true, 1, 0, {failure("noPermission", "%2 %1", seen)}),
            "You do not have permission. %2 %1 is not moved. The old %2 %1 is in the trash.", true);
        QVariantList five;
        for (const char* const name : {"a", "b", "c", "d", "e"}) {
            five.append(failure("noPermission", name, *name == 'b' ? maybe : seen));
        }
        row("five", ended(true, 6, 1, five),
            "You do not have permission. 1 of 6 items is on the desktop. The old a is in the trash. "
            "The old b can be in the trash. The old c is in the trash. Check 2 more items.",
            true);
        row("stop of several", ended(true, 3, 1, {failure("canceled", "a", seen), failure("canceled", "b")}),
            "The old a is in the trash.");
        // The new one went back, but the old one did not come.
        const QVariantList left{failure("other", "notes.txt", seen)};
        row("undo of a copy",
            failedUndo(u"copy"_s, QString(), {{u"done"_s, 1}, {u"count"_s, 1}, {u"failures"_s, left}}),
            "The old notes.txt is in the trash.");
        const QVariantList back{
            failure("other", "notes.txt", with(maybe, {{u"isBack"_s, true}, {u"original"_s, u"gone"_s}}))};
        row("undo of a move",
            failedUndo(u"move"_s, QString(), {{u"done"_s, 1}, {u"count"_s, 1}, {u"failures"_s, back}}),
            "The old notes.txt can be in the trash.");
        const QVariantList stays{failure("noPermission", "notes.txt", seen)};
        row("undo of a move that failed", failedUndo(u"move"_s, u"noPermission"_s, {{u"failures"_s, stays}}),
            "You do not have permission. The move of notes.txt is not undone. The old notes.txt is in the trash.");
        row("undo of a copy that failed", failedUndo(u"copy"_s, u"noPermission"_s, {{u"failures"_s, stays}}),
            "You do not have permission. The copy of notes.txt is not undone. The old notes.txt is in the trash.");
        row("gone during the copy", ended(false, 1, 0, {failure("noPermission", "Projects", gone)}),
            "You do not have permission. Projects is not copied. The old Projects is not in the trash any more.", true);
        // The undo looked for the old one first, so it changed nothing.
        const auto refused = [](const QString& undo, const QVariantMap& old, const QVariantMap& more = {}) {
            const QVariantMap task{{u"label"_s, u"Projects"_s},
                                   {u"failures"_s, QVariantList{failure("oldMissing", "Projects", old)}}};
            return failedUndo(undo, u"oldMissing"_s, with(task, more));
        };
        row("undo of a copy, the old one is gone", refused(u"copy"_s, gone),
            "The copy of Projects is not undone. The old Projects is not in the trash any more.");
        row("undo of a move, the old one is gone", refused(u"move"_s, gone),
            "The move of Projects is not undone. The old Projects is not in the trash any more.");
        row("undo of a copy, no look", refused(u"copy"_s, maybe),
            "The copy of Projects is not undone. The old Projects can be in the trash.");
        row("undo of a move, no look", refused(u"move"_s, maybe),
            "The move of Projects is not undone. The old Projects can be in the trash.");
        // The old one is there, but its trash brings nothing back.
        const QVariantMap locked{{u"cause"_s, u"noTrash"_s}};
        row("undo of a copy, a trash that cannot be used", refused(u"copy"_s, seen, locked),
            "The trash of this disk cannot be used. The copy of Projects is not undone. The old Projects is in the "
            "trash.");
        row("undo of a move, a trash that cannot be used", refused(u"move"_s, seen, locked),
            "The trash of this disk cannot be used. The move of Projects is not undone. The old Projects is in the "
            "trash.");
        const QVariantMap several{{u"count"_s, 3}, {u"done"_s, 2}};
        row("undo of several copies", refused(u"copy"_s, gone, several),
            "2 of 3 items are changed back. The old Projects is not in the trash any more.");
        row("undo of several moves", refused(u"move"_s, gone, several),
            "2 of 3 items are changed back. The old Projects is not in the trash any more.");
        // The old one went after the look, and the new one is back.
        const QVariantMap done{{u"count"_s, 1}, {u"done"_s, 1}, {u"cause"_s, QString()}};
        row("undo of a copy, gone after the look", refused(u"copy"_s, gone, done),
            "The old Projects is not in the trash any more.");
        row("undo of a move, gone after the look",
            failedUndo(u"move"_s, QString(),
                       {{u"count"_s, 1},
                        {u"done"_s, 1},
                        {u"failures"_s,
                         QVariantList{failure("other", "Projects",
                                              with(gone, {{u"isBack"_s, true}, {u"original"_s, u"gone"_s}}))}}}),
            "The old Projects is not in the trash any more.");
    }

    void anOldFileInTheTrash()
    {
        QFETCH(const bool, hasRetry);
        checkEnd(hasRetry);
    }

    void anArchiveWhileItWorks()
    {
        DialogScene s(kTasks);
        s.set("tasks",
              QVariantList{with(working(1, "Projects"), {{u"archive"_s, u"Projects.zip"_s}}),
                           with(working(2, ""), {{u"archive"_s, u"Archive.zip"_s}, {u"count"_s, 3}})});
        QCOMPARE(s.texts(),
                 (QStringList{u"Pack Projects into Projects.zip"_s, u"North coast.mov"_s, u"118 MB/s"_s,
                              u"Pack 3 items into Archive.zip"_s, u"North coast.mov"_s, u"118 MB/s"_s}));
        QStringList symbols;
        for (const QQuickItem* const item : DialogScene::items(s.dialog)) {
            if (item->property("detail").isValid()) {
                symbols.append(item->property("iconName").toString());
            }
        }
        QCOMPARE(symbols, (QStringList{u"package"_s, u"package"_s}));
        s.click(u"Stop Pack Projects into Projects.zip"_s);
        QCOMPARE(s.asked(), QStringList{u"stop 1"_s});
        // A good end shows nothing.
        s.set("tasks", QVariantList{failedPack(u"canceled"_s)});
        QVERIFY(!s.dialog->isVisible());
        s.set("tasks", QVariantList{failedPack({}, kHidden)});
        QVERIFY(!s.dialog->isVisible());
        QCOMPARE(s.warnings, QStringList());
    }

    void anArchiveThatFailed_data()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("hasRetry");
        const auto row = [](const char* tag, const QVariantMap& task, const char* text, bool hasRetry) {
            QTest::newRow(tag) << task << QString::fromLatin1(text) << hasRetry;
        };
        const auto cause = [&row](const char* name, const char* text, bool hasRetry) {
            const QByteArray all = text + QByteArray(" Archive.zip is not made.");
            row(name, failedPack(QLatin1String(name)), all.constData(), hasRetry);
        };
        cause("diskFull", "The disk is full.", true);
        cause("readOnlyDisk", "The disk is read-only.", true);
        cause("noPermission", "You do not have permission.", true);
        cause("changed", "Another program changed the files.", true);
        cause("folderUnusable", "The folder is not available.", true);
        cause("other", "An error occurred.", true);
        cause("new cause", "An error occurred.", true);
        cause("missing", "The original does not exist.", false);
        cause("specialFile", "A pipe, a socket or a device cannot be packed.", false);
        cause("otherMount", "Another disk is mounted in the folder.", false);
        cause("intoItself", "A folder cannot go into itself.", false);
        cause("tooLarge", "The file is too large for the disk.", false);
        cause("invalidName", "The disk does not accept the name.", false);
        cause("notSupported", "The disk has no safe way to do this.", false);
        cause("nameNotPackable", "An error occurred.", false); // the app gave no name
        const QString refused = u"nameNotPackable"_s;
        row("a name", failedPack(refused, {{u"refusedLabel"_s, u"back\\slash.txt"_s}}),
            "An archive cannot hold the name back\\slash.txt. Archive.zip is not made.", false);
        row("names are data", failedPack(refused, {{u"refusedLabel"_s, u"%2 $&"_s}, {u"archive"_s, u"%1.zip"_s}}),
            "An archive cannot hold the name %2 $&. %1.zip is not made.", false);
        row("a hidden part", failedPack(u"diskFull"_s, kHidden),
            "The disk is full. Archive.zip is not made. A hidden part of it stays on the desktop.", true);
        row("a hidden part after a stop", failedPack(u"canceled"_s, kHidden),
            "Archive.zip is not made. A hidden part of it stays on the desktop.", false);
        const QVariantMap deleted{{u"targetFolder"_s, u"deleted"_s}};
        const QVariantMap notFound{{u"targetFolder"_s, u"notFound"_s}};
        const QString folder = u"folderUnusable"_s;
        row("a moved folder", failedPack(folder, kMoved), "The desktop folder was moved. Archive.zip is not made.",
            false);
        row("a deleted folder", failedPack(folder, deleted),
            "The desktop folder is not available. Archive.zip is not made.", false);
        row("a folder that is not found", failedPack(folder, notFound),
            "The desktop folder is not available. Archive.zip is not made.", true);
        row("a hidden part in a moved folder", failedPack(u"diskFull"_s, with(kMoved, kHidden)),
            "The disk is full. The desktop folder was moved. Archive.zip is not made. A hidden part of Archive.zip "
            "stays in it.",
            false);
        row("a hidden part in a folder that is not found", failedPack(u"diskFull"_s, with(notFound, kHidden)),
            "The disk is full. The desktop folder is not available. Archive.zip is not made. A hidden part of "
            "Archive.zip was in it.",
            true);
        row("a name and a moved folder", failedPack(refused, with(kMoved, {{u"refusedLabel"_s, u"a"_s}})),
            "An archive cannot hold the name a. The desktop folder was moved. Archive.zip is not made.", false);
        row("it can be there, in a moved folder",
            failedPack(u"other"_s, with(kMoved, {{u"newLabel"_s, u"Archive.zip"_s}})),
            "The desktop folder was moved. Archive.zip can be in it.", false);
        row("it can be there, with a hidden name",
            failedPack(u"other"_s, with(kHidden, {{u"newLabel"_s, u"Archive.zip"_s}})),
            "An error occurred. Archive.zip can be on the desktop.", false);
        row("it can be there", failedPack(u"other"_s, {{u"newLabel"_s, u"Archive 2.zip"_s}}),
            "An error occurred. Archive 2.zip can be on the desktop.", false);
    }

    void anArchiveThatFailed()
    {
        QFETCH(const QVariantMap, task);
        QFETCH(const QString, text);
        QFETCH(const bool, hasRetry);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{task});
        s.settle();
        const QString title = u"Pack 3 items into "_s + task[u"archive"_s].toString();
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        QCOMPARE(s.button(u"Try again"_s) != nullptr, hasRetry);
        if (hasRetry) {
            // The archive needs each item again.
            s.click(u"Try again"_s);
            QCOMPARE(s.asked(), QStringList{u"retry 7 a|b|c"_s});
        }
        QCOMPARE(s.warnings, QStringList());
    }

    void aLinkThatIsNotMade_data()
    {
        QTest::addColumn<QString>("cause");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* cause, const char* text) {
            QTest::newRow(cause) << QString::fromLatin1(cause) << u"Studio server"_s
                                 << QString::fromLatin1(text) + u" The link to Studio server is not made."_s;
        };
        row("diskFull", "The disk is full.");
        row("readOnlyDisk", "The disk is read-only.");
        row("noPermission", "You do not have permission.");
        row("folderUnusable", "The folder is not available.");
        row("invalidName", "The disk does not accept the name.");
        row("other", "An error occurred.");
        row("new cause", "An error occurred.");
        QTest::newRow("no cause") << QString() << u"Work"_s << u"An error occurred. The link to Work is not made."_s;
        // Names are data.
        const auto name = [](const char* tag, const QString& name, const QString& shown) {
            QTest::newRow(tag) << u"diskFull"_s << name
                               << u"The disk is full. The link to %1 is not made."_s.replace(u"%1"_s, shown);
        };
        name("a name with a place", u"%1 %2"_s, u"%1 %2"_s);
        name("a name with marks", u"<b>x</b> &amp; $& $1"_s, u"<b>x</b> &amp; $& $1"_s);
    }

    /// The owner approved the sentence for a full disk. Each other cause has its own first one.
    void aLinkThatIsNotMade()
    {
        QFETCH(const QString, cause);
        QFETCH(const QString, name);
        QFETCH(const QString, text);
        for (const auto& [link, title] : {std::pair{u"app"_s, u"Link to an app"_s},
                                          {u"location"_s, u"Link to a location"_s},
                                          {u"file"_s, u"Make a link"_s}}) {
            DialogScene s(kTasks);
            s.set("tasks", QVariantList{failedLink(link, cause, name)});
            QVERIFY(s.dialog->isVisible());
            QCOMPARE(s.texts(), (QStringList{title, text}));
            // The card does not know what the link leads to, so a second try is in the dialog or in the menu.
            QVERIFY(!s.button(u"Try again"_s));
            s.click(u"Close "_s + title);
            QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
            QCOMPARE(s.warnings, QStringList());
        }
    }

    /// A name from right to left does not turn the sentence around. The other tests do not see these marks.
    void theDirectionOfTheNameOfALink()
    {
        DialogScene s(kTasks);
        const QString name = u"\u05D0\u05D1. OK"_s;
        s.set("tasks", QVariantList{failedLink(u"location"_s, u"diskFull"_s, name)});
        QCOMPARE(detailsOf(s),
                 QStringList{u"The disk is full. The link to \u2068"_s + name + u"\u2069 is not made."_s});
    }

    /// The sentence is only for a link that failed.
    void noOtherTaskTellsOfALink()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{failedLink(u"location"_s, u"canceled"_s, u"Work"_s)});
        QVERIFY(!s.dialog->isVisible());
        for (const char* const cause : {"diskFull", "noPermission", "readOnlyDisk", "other"}) {
            for (const bool isMove : {false, true}) {
                s.set("tasks", QVariantList{ended(isMove, 1, 0, {failure(cause)})});
                QVERIFY(s.dialog->isVisible());
                QVERIFY(!s.texts().join(u' ').contains(u"link"_s, Qt::CaseInsensitive));
            }
        }
        QCOMPARE(s.warnings, QStringList());
    }

    void aNewFileOrAWallpaperThatFailed_data()
    {
        QTest::addColumn<QVariantMap>("values");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* tag, const QString& make, const QString& cause, const QVariantMap& more,
                            const char* title, const char* text) {
            QTest::newRow(tag) << with({{u"make"_s, make}, {u"cause"_s, cause}}, more) << QString::fromLatin1(title)
                               << QString::fromLatin1(text);
        };
        const QVariantMap letter{{u"label"_s, u"Letter.odt"_s}};
        row("folder", u"folder"_s, u"diskFull"_s, {}, "New folder", "The disk is full. The new folder is not made.");
        row("text file", u"textFile"_s, u"noPermission"_s, {}, "New text file",
            "You do not have permission. The new text file is not made.");
        row("template", u"template"_s, u"diskFull"_s, letter, "New file", "The disk is full. Letter.odt is not made.");
        row("no template", u"template"_s, u"missing"_s, letter, "New file",
            "The original does not exist. Letter.odt is not made.");
        row("hidden part", u"template"_s, u"diskFull"_s, with(letter, kHidden), "New file",
            "The disk is full. Letter.odt is not made. A hidden part of it stays on the desktop.");
        row("stopped with a hidden part", u"template"_s, u"canceled"_s, with(letter, kHidden), "New file",
            "Letter.odt is not made. A hidden part of it stays on the desktop.");
        const QVariantMap there{{u"newLabel"_s, u"Letter 2.odt"_s}};
        row("can be there", u"template"_s, u"other"_s, with(with(letter, kHidden), there), "New file",
            "An error occurred. Letter 2.odt can be on the desktop.");
        row("stopped and can be there", u"template"_s, u"canceled"_s, with(letter, there), "New file",
            "Letter 2.odt can be on the desktop.");
        const auto wallpaper = [&](const char* cause, const char* text) {
            QTest::addRow("wallpaper, %s", cause) << QVariantMap{{u"isWallpaper"_s, true},
                                                                 {u"label"_s, u"notes.png"_s},
                                                                 {u"cause"_s, QString::fromLatin1(cause)}}
                                                  << u"Set as wallpaper"_s << QString::fromLatin1(text);
        };
        wallpaper("notShown", "notes.png cannot be shown as a wallpaper. The wallpaper is not changed.");
        wallpaper("missing", "notes.png does not exist any more. The wallpaper is not changed.");
        wallpaper("diskFull", "The disk is full. The wallpaper is not changed.");
        wallpaper("readOnlyDisk", "The disk is read-only. The wallpaper is not changed.");
        wallpaper("noPermission", "You do not have permission. The wallpaper is not changed.");
        wallpaper("other", "An error occurred. The wallpaper is not changed.");
        const auto setting = [&](const QString& kind, const char* cause, const char* title, const char* text) {
            QTest::addRow("%s, %s", qPrintable(kind), cause)
                << QVariantMap{{u"setting"_s, kind}, {u"label"_s, u"Kate"_s}, {u"cause"_s, QString::fromLatin1(cause)}}
                << QString::fromLatin1(title) << QString::fromLatin1(text);
        };
        setting(u"defaultApp"_s, "noPermission", "Always use this app",
                "You do not have permission. Kate is not the default app for this type.");
        setting(u"defaultApp"_s, "diskFull", "Always use this app",
                "The disk is full. Kate is not the default app for this type.");
        setting(u"defaultApp"_s, "other", "Always use this app",
                "An error occurred. Kate is not the default app for this type.");
        setting(u"launching"_s, "noPermission", "Allow launching", "You do not have permission. Kate can still start.");
        setting(u"launching"_s, "other", "Allow launching", "An error occurred. Kate can still start.");
        // A second try is only in the menu.
        const QVariantMap failed{{u"failures"_s, QVariantList{failure("diskFull")}}};
        row("with failures", u"folder"_s, u"diskFull"_s, failed, "New folder",
            "The disk is full. The new folder is not made.");
        row("name with a place", u"template"_s, u"diskFull"_s, {{u"label"_s, u"%1 $&"_s}}, "New file",
            "The disk is full. %1 $& is not made.");
    }

    void aNewFileOrAWallpaperThatFailed()
    {
        QFETCH(const QVariantMap, values);
        QFETCH(const QString, title);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{with(values, {{u"id"_s, 7}})});
        s.settle();
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        QVERIFY(!s.button(u"Try again"_s));
        s.click(u"Close "_s + title);
        QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    void aStoppedNewFileShowsNothing()
    {
        DialogScene s(kTasks);
        s.set("tasks",
              QVariantList{QVariantMap{{u"id"_s, 7},
                                       {u"make"_s, u"template"_s},
                                       {u"label"_s, u"a"_s},
                                       {u"cause"_s, u"canceled"_s}}});
        QVERIFY(!s.dialog->isVisible());
        QCOMPARE(s.warnings, QStringList());
    }

    void aMoveToTheTrashThatFailed_data()
    {
        QTest::addColumn<QString>("cause");
        QTest::addColumn<int>("failed");
        QTest::addColumn<int>("count");
        QTest::addColumn<QStringList>("unsure");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* cause, int failed, int count, const char* title, const char* text,
                            const QStringList& unsure = {}) {
            QTest::addRow("%s, %d of %d, %d unsure", cause, failed, count, int(unsure.size()))
                << QString::fromLatin1(cause) << failed << count << unsure << QString::fromLatin1(title)
                << QString::fromLatin1(text);
        };
        row("noPermission", 1, 1, "Move notes.txt to the trash",
            "You do not have permission. notes.txt is not moved to the trash.");
        row("missing", 1, 1, "Move notes.txt to the trash",
            "Another program changed the files. notes.txt is not moved to the trash.");
        row("noPermission", 2, 3, "Move 3 items to the trash",
            "You do not have permission. 2 of 3 items are not moved to the trash.");
        row("other", 1, 3, "Move 3 items to the trash", "An error occurred. 1 of 3 items is not moved to the trash.");
        row("other", 1, 1, "Move notes.txt to the trash", "An error occurred. notes.txt can be in the trash.",
            {u"notes.txt"_s});
        // The count has the one that is not certain.
        row("other", 2, 3, "Move 3 items to the trash",
            "An error occurred. 2 of 3 items are not moved to the trash. Check notes.txt.", {u"notes.txt"_s});
        row("other", 5, 9, "Move 9 items to the trash",
            "An error occurred. 5 of 9 items are not moved to the trash. Check a. Check b. Check %1. Check 1 more "
            "item.",
            {u"a"_s, u"b"_s, u"%1"_s, u"d"_s});
        row("other", 6, 9, "Move 9 items to the trash",
            "An error occurred. 6 of 9 items are not moved to the trash. Check a. Check b. Check c. Check 2 more "
            "items.",
            {u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"e"_s});
    }

    void aMoveToTheTrashThatFailed()
    {
        QFETCH(const QString, cause);
        QFETCH(const int, failed);
        QFETCH(const int, count);
        QFETCH(const QStringList, unsure);
        QFETCH(const QString, title);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks",
              QVariantList{QVariantMap{{u"id"_s, 7},
                                       {u"isTrash"_s, true},
                                       {u"unsure"_s, unsure},
                                       {u"count"_s, count},
                                       {u"failed"_s, failed},
                                       {u"label"_s, u"notes.txt"_s},
                                       {u"cause"_s, cause},
                                       {u"failures"_s, QVariantList{failure("diskFull")}}}});
        s.settle();
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        QVERIFY(!s.button(u"Try again"_s));
        s.click(u"Close "_s + title);
        QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    void aRenameThatFailed_data()
    {
        QTest::addColumn<QString>("cause");
        QTest::addColumn<int>("done");
        QTest::addColumn<int>("count");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* cause, int done, int count, const char* text) {
            QTest::addRow("%s, %d of %d", cause, done, count)
                << QString::fromLatin1(cause) << done << count << QString::fromLatin1(text);
        };
        row("changed", 2, 3, "Another program changed the files. 2 of 3 items have a new name.");
        row("changed", 1, 3, "Another program changed the files. 1 of 3 items has a new name.");
        row("changed", 0, 3, "Another program changed the files. 0 of 3 items have a new name.");
        row("missing", 2, 3, "Another program changed the files. 2 of 3 items have a new name.");
        row("diskFull", 2, 3, "The disk is full. 2 of 3 items have a new name.");
        row("readOnlyDisk", 0, 2, "The disk is read-only. 0 of 2 items have a new name.");
        row("noPermission", 1, 2, "You do not have permission. 1 of 2 items has a new name.");
        row("folderUnusable", 11, 12, "The folder is not available. 11 of 12 items have a new name.");
        row("notSupported", 0, 2, "The disk has no safe way to do this. 0 of 2 items have a new name.");
        row("other", 1, 2, "An error occurred. 1 of 2 items has a new name.");
        row("new cause", 1, 2, "An error occurred. 1 of 2 items has a new name.");
    }

    void aRenameThatFailed()
    {
        QFETCH(const QString, cause);
        QFETCH(const int, done);
        QFETCH(const int, count);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{failedRename(cause, done, count)});
        s.settle();
        const QString title = u"Rename %1 items"_s.arg(count);
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        // The user renames the rest with the icons.
        QVERIFY(!s.button(u"Try again"_s));
        s.click(u"Close "_s + title);
        QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    /// The field shows the reason. When the field is gone, the card does.
    void aRenameOfOneItem()
    {
        for (const auto& [cause, text] : {std::pair{u"nameTaken"_s, u"The desktop has a file with this name."_s},
                                          {u"invalidName"_s, u"The disk does not accept the name."_s},
                                          {u"missing"_s, u"Another program changed the files."_s}}) {
            const Listener listener;
            DialogScene s(kTasks);
            s.set("tasks", QVariantList{with(failedRename(cause, 0, 1), {{u"label"_s, u"notes.txt"_s}})});
            s.settle();
            QCOMPARE(s.texts(), (QStringList{u"Rename notes.txt"_s, text}));
            QCOMPARE(Listener::heard, QStringList{u"Rename notes.txt. "_s + text});
            QVERIFY(!s.button(u"Try again"_s));
            s.click(u"Close Rename notes.txt"_s);
            QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
            QCOMPARE(s.warnings, QStringList());
        }
    }

    void anOpenThatFailed_data()
    {
        QTest::addColumn<QVariantMap>("values");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("text");
        const auto file = [](const char* cause, const QString& app, const char* text) {
            QTest::addRow("file, %s, %s", cause, qPrintable(app))
                << QVariantMap{{u"open"_s, u"file"_s}, {u"label"_s, u"notes.txt"_s},
                               {u"appName"_s, app},    {u"count"_s, 1},
                               {u"failed"_s, 1},       {u"cause"_s, QString::fromLatin1(cause)}}
                << u"Open notes.txt"_s << QString::fromLatin1(text);
        };
        file("noProgram", u"Kate"_s, "notes.txt is not opened. Kate is not installed.");
        file("noProgram", {}, "An error occurred. notes.txt is not opened.");
        file("noTerminal", u"Kate"_s, "notes.txt is not opened. Kate needs a terminal, and no terminal is set up.");
        file("noTerminal", {}, "An error occurred. notes.txt is not opened.");
        file("missing", {}, "notes.txt is not opened. It is not on the desktop any more.");
        file("targetMissing", {}, "The original does not exist. notes.txt is not opened.");
        file("noPermission", {}, "You do not have permission. notes.txt is not opened.");
        file("folderUnusable", {}, "The desktop folder is not available. notes.txt is not opened.");
        file("other", u"Kate"_s, "An error occurred. notes.txt is not opened.");
        file("", {}, "An error occurred. notes.txt is not opened.");
        file("noProgram", u"%1 <b>"_s, "notes.txt is not opened. %1 <b> is not installed.");

        const auto app = [](const char* cause, const char* text) {
            QTest::addRow("app, %s", cause)
                << QVariantMap{{u"open"_s, u"app"_s}, {u"label"_s, u"Kate"_s}, {u"cause"_s, QString::fromLatin1(cause)}}
                << u"Start Kate"_s << QString::fromLatin1(text);
        };
        app("noProgram", "Kate is not started. Its program is not installed.");
        app("noTerminal", "Kate is not started. Kate needs a terminal, and no terminal is set up.");
        app("noPermission", "You do not have permission. Kate is not started.");
        app("other", "An error occurred. Kate is not started.");

        const auto terminal = [](const char* cause, const QString& app, const char* text) {
            QTest::addRow("terminal, %s, %s", cause, qPrintable(app))
                << QVariantMap{{u"open"_s, u"terminal"_s},
                               {u"appName"_s, app},
                               {u"cause"_s, QString::fromLatin1(cause)}}
                << u"Open a terminal here"_s << QString::fromLatin1(text);
        };
        terminal("noTerminal", u"zsh"_s, "No terminal is set up.");
        terminal("noProgram", u"zsh"_s, "zsh is not installed.");
        terminal("noProgram", {}, "An error occurred.");
        terminal("folderUnusable", u"zsh"_s, "The desktop folder is not available.");
        terminal("other", u"zsh"_s, "An error occurred.");
        QTest::addRow("terminal in a folder icon")
            << QVariantMap{{u"open"_s, u"terminal"_s}, {u"label"_s, u"Projects"_s}, {u"cause"_s, u"folderUnusable"_s}}
            << u"Open a terminal here"_s << u"The folder Projects is not available."_s;
        QTest::newRow("web page, no browser") << QVariantMap{{u"open"_s, u"webPage"_s}, {u"cause"_s, u"noApp"_s}}
                                              << u"Open a web page"_s << u"No web browser is installed."_s;
        QTest::newRow("web page, other") << QVariantMap{{u"open"_s, u"webPage"_s}, {u"cause"_s, u"other"_s}}
                                         << u"Open a web page"_s << u"An error occurred. The page is not opened."_s;

        const auto several = [](const char* open, const char* label, int failed, const char* cause, const char* text) {
            QTest::addRow("several, %s, %s, %d", open, cause, failed)
                << QVariantMap{{u"open"_s, QString::fromLatin1(open)},
                               {u"label"_s, QString::fromLatin1(label)},
                               {u"appName"_s, u"Writer"_s},
                               {u"count"_s, 3},
                               {u"failed"_s, failed},
                               {u"cause"_s, QString::fromLatin1(cause)}}
                << u"Open 3 items"_s << QString::fromLatin1(text);
        };
        several("file", "notes.txt", 2, "noProgram", "Writer is not installed. 2 of 3 items are not opened.");
        several("file", "notes.txt", 1, "noPermission", "You do not have permission. 1 of 3 items is not opened.");
        several("file", "notes.txt", 3, "other", "An error occurred. 3 of 3 items are not opened.");
        several("file", "notes.txt", 2, "missing",
                "notes.txt is not opened. It is not on the desktop any more. 2 of 3 items are not opened.");
        several("file", "notes.txt", 2, "targetMissing", "The original does not exist. 2 of 3 items are not opened.");
        several("file", "notes.txt", 2, "noTerminal",
                "Writer needs a terminal, and no terminal is set up. 2 of 3 items are not opened.");
        several("app", "Kate", 2, "noTerminal",
                "Kate needs a terminal, and no terminal is set up. 2 of 3 items are not opened.");
        several("app", "Kate", 1, "noProgram",
                "Kate is not started. Its program is not installed. 1 of 3 items is not opened.");
        QTest::newRow("name with a mark of the text")
            << QVariantMap{{u"open"_s, u"file"_s}, {u"label"_s, u"%1 <b>"_s}, {u"cause"_s, u"missing"_s}}
            << u"Open %1 <b>"_s << u"%1 <b> is not opened. It is not on the desktop any more."_s;
    }

    void anOpenThatFailed()
    {
        QFETCH(const QVariantMap, values);
        QFETCH(const QString, title);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{with({{u"id"_s, 7}}, values)});
        s.settle();
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        // The user opens the item again on the desktop.
        QVERIFY(!s.button(u"Try again"_s));
        s.click(u"Close "_s + title);
        QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    void aRenameWithNoNewsShowsNoCard()
    {
        DialogScene s(kTasks);
        for (const QVariantMap& task :
             {failedRename(u"other"_s, 3, 3), failedRename(u"canceled"_s, 1, 3), failedRename(u"other"_s, 1, 1)}) {
            s.set("tasks", QVariantList{task});
            QVERIFY(!s.dialog->isVisible());
        }
        QCOMPARE(s.warnings, QStringList());
    }

    void anUndoThatFailed_data()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("text");
        const auto row = [](const char* tag, const QVariantMap& task, const char* title, const char* text) {
            QTest::newRow(tag) << task << QString::fromLatin1(title) << QString::fromLatin1(text);
        };
        const QVariantMap seen{{u"inTrash"_s, u"seen"_s}};
        const QVariantMap maybe{{u"inTrash"_s, u"maybe"_s}};
        const auto label = [](const char* name) {
            return QVariantMap{{u"label"_s, QLatin1String(name)}};
        };
        const auto several = [](int done, int count) {
            return QVariantMap{{u"count"_s, count}, {u"done"_s, done}, {u"label"_s, QString()}};
        };
        // The approved ones.
        row("rename", failedUndo(u"rename"_s), "Undo rename",
            "Another program changed the files. The rename of notes.txt is not undone.");
        row("move", failedUndo(u"move"_s), "Undo move",
            "Another program changed the files. The move of notes.txt is not undone.");
        row("trash, seen there", failedUndo(u"trash"_s, u"changed"_s, seen), "Undo move to the trash",
            "Another program changed the files. notes.txt is still in the trash.");
        row("trash", failedUndo(u"trash"_s), "Undo move to the trash",
            "Another program changed the files. The move of notes.txt to the trash is not undone.");
        row("copy", failedUndo(u"copy"_s), "Undo copy",
            "Another program changed the files. The copy of notes.txt is not undone.");
        row("copy, maybe in the trash", failedUndo(u"copy"_s, u"other"_s, maybe), "Undo copy",
            "An error occurred. The copy of notes.txt can be in the trash.");
        row("new file", failedUndo(u"newFile"_s), "Undo new file",
            "Another program changed the files. The new file notes.txt is not removed.");
        row("new file, maybe in the trash", failedUndo(u"newFile"_s, u"other"_s, maybe), "Undo new file",
            "An error occurred. The new file notes.txt can be in the trash.");
        row("new folder", failedUndo(u"newFolder"_s, u"changed"_s, label("Projects")), "Undo new folder",
            "Another program changed the files. The new folder Projects is not removed.");
        row("new link", failedUndo(u"newLink"_s, u"changed"_s, label("Studio server")), "Undo new link",
            "Another program changed the files. The new link Studio server is not removed.");
        row("new archive", failedUndo(u"newArchive"_s, u"changed"_s, label("Archive.zip")), "Undo new archive",
            "Another program changed the files. The new archive Archive.zip is not removed.");
        row("new archive, maybe in the trash",
            failedUndo(u"newArchive"_s, u"other"_s, with(label("Archive.zip"), maybe)), "Undo new archive",
            "An error occurred. The new archive Archive.zip can be in the trash.");
        row("the new archive is gone", failedUndo(u"newArchive"_s, u"missing"_s), "Undo new archive",
            "Another program changed the files.");
        row("0 of 3", failedUndo(u"rename"_s, u"changed"_s, several(0, 3)), "Undo rename",
            "Another program changed the files. 0 of 3 items are changed back.");
        row("1 of 3", failedUndo(u"rename"_s, u"changed"_s, several(1, 3)), "Undo rename",
            "Another program changed the files. 1 of 3 items is changed back.");
        row("2 of 3", failedUndo(u"rename"_s, u"changed"_s, several(2, 3)), "Undo rename",
            "Another program changed the files. 2 of 3 items are changed back.");
        row("another cause", failedUndo(u"move"_s, u"diskFull"_s), "Undo move",
            "The disk is full. The move of notes.txt is not undone.");
        // The count is for each kind, also when some can be in the trash.
        row("several from the trash", failedUndo(u"trash"_s, u"changed"_s, with(several(1, 3), seen)),
            "Undo move to the trash", "Another program changed the files. 1 of 3 items is changed back.");
        row("several copies", failedUndo(u"copy"_s, u"other"_s, with(several(2, 3), maybe)), "Undo copy",
            "An error occurred. 2 of 3 items are changed back.");
        // Each value of `inTrash` counts only for its own kinds.
        row("trash, maybe there", failedUndo(u"trash"_s, u"changed"_s, maybe), "Undo move to the trash",
            "Another program changed the files. The move of notes.txt to the trash is not undone.");
        row("copy, seen in the trash", failedUndo(u"copy"_s, u"changed"_s, seen), "Undo copy",
            "Another program changed the files. The copy of notes.txt is not undone.");
        row("rename, maybe in the trash", failedUndo(u"rename"_s, u"changed"_s, maybe), "Undo rename",
            "Another program changed the files. The rename of notes.txt is not undone.");
        row("new folder, maybe in the trash", failedUndo(u"newFolder"_s, u"changed"_s, with(label("Projects"), maybe)),
            "Undo new folder", "Another program changed the files. The new folder Projects is not removed.");
        row("new link, maybe in the trash", failedUndo(u"newLink"_s, u"changed"_s, with(label("Studio server"), maybe)),
            "Undo new link", "Another program changed the files. The new link Studio server is not removed.");
        row("another value of the trash", failedUndo(u"copy"_s, u"changed"_s, {{u"inTrash"_s, true}}), "Undo copy",
            "Another program changed the files. The copy of notes.txt is not undone.");
        // The text of a missing original would be wrong here, because the file that is gone is the new one.
        row("the file is gone", failedUndo(u"rename"_s, u"missing"_s), "Undo rename",
            "Another program changed the files. The rename of notes.txt is not undone.");
        // The new one is gone, so the sentence that it is not removed would be wrong.
        const char* const gone = "Another program changed the files.";
        row("the copy is gone", failedUndo(u"copy"_s, u"missing"_s), "Undo copy", gone);
        row("the new file is gone", failedUndo(u"newFile"_s, u"missing"_s), "Undo new file", gone);
        row("the new folder is gone", failedUndo(u"newFolder"_s, u"missing"_s), "Undo new folder", gone);
        row("the new link is gone", failedUndo(u"newLink"_s, u"missing"_s), "Undo new link", gone);
        row("the moved file is gone", failedUndo(u"move"_s, u"missing"_s), "Undo move",
            "Another program changed the files. The move of notes.txt is not undone.");
        row("gone from the trash", failedUndo(u"trash"_s, u"missing"_s), "Undo move to the trash",
            "Another program changed the files. The move of notes.txt to the trash is not undone.");
        row("a count of 0", failedUndo(u"rename"_s, u"changed"_s, {{u"count"_s, 0}, {u"done"_s, 0}}), "Undo rename",
            "Another program changed the files. The rename of notes.txt is not undone.");
        row("a cause that is not known", failedUndo(u"copy"_s, u"new cause"_s), "Undo copy",
            "An error occurred. The copy of notes.txt is not undone.");
        // The user stopped "Empty trash". The folder is back, but files of it are gone.
        const QVariantMap partial{{u"label"_s, u"Projects"_s}, {u"partial"_s, QStringList{u"Projects"_s}}};
        const char* const loss = "The trash was emptied in part. Projects has only a part of its files.";
        const auto back = [](int done, int count) {
            return QVariantMap{{u"count"_s, count}, {u"done"_s, done}};
        };
        row("a part is back", failedUndo(u"trash"_s, u"changed"_s, partial), "Undo move to the trash", loss);
        row("a part is back, and it counts as done", failedUndo(u"trash"_s, u"other"_s, with(partial, back(1, 1))),
            "Undo move to the trash", loss);
        row("a part is back, and all others", failedUndo(u"trash"_s, u"other"_s, with(partial, back(3, 3))),
            "Undo move to the trash", loss);
        row("a part is back before a stop", failedUndo(u"trash"_s, u"canceled"_s, with(partial, back(1, 3))),
            "Undo move to the trash", loss);
        row("a part is back, and one failed", failedUndo(u"trash"_s, u"diskFull"_s, with(partial, back(2, 3))),
            "Undo move to the trash",
            "The disk is full. 2 of 3 items are changed back. The trash was emptied in part. Projects has only a part "
            "of its files.");
        const auto parts = [&back](const QStringList& names) {
            return failedUndo(u"trash"_s, {}, with(back(names.size(), names.size()), {{u"partial"_s, names}}));
        };
        const QByteArray three =
            "The trash was emptied in part. a has only a part of its files. b has only a part of "
            "its files. c has only a part of its files.";
        row("three parts are back", parts({u"a"_s, u"b"_s, u"c"_s}), "Undo move to the trash", three.constData());
        row("four parts are back", parts({u"a"_s, u"b"_s, u"c"_s, u"d"_s}), "Undo move to the trash",
            QByteArray(three + " 1 more item has only a part of its files.").constData());
        row("five parts are back", parts({u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"e"_s}), "Undo move to the trash",
            QByteArray(three + " 2 more items have only a part of their files.").constData());
        row("two parts are back",
            failedUndo(u"trash"_s, u"changed"_s, with(back(2, 2), {{u"partial"_s, QStringList{u"%1 $&"_s, u"b"_s}}})),
            "Undo move to the trash",
            "The trash was emptied in part. %1 $& has only a part of its files. b has only a part of its files.");
        const QVariantMap back1{{u"isBack"_s, true}, {u"original"_s, u"whole"_s}};
        row("failures of another kind", failedUndo(u"copy"_s, u"diskFull"_s, {{u"failures"_s, QVariantList{back1}}}),
            "Undo copy", "The disk is full. The copy of notes.txt is not undone.");
        row("names are data", failedUndo(u"trash"_s, u"changed"_s, label("%1 %2 $&")), "Undo move to the trash",
            "Another program changed the files. The move of %1 %2 $& to the trash is not undone.");
    }

    void anUndoThatFailed()
    {
        QFETCH(const QVariantMap, task);
        QFETCH(const QString, title);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{task});
        s.settle();
        QVERIFY(s.dialog->isVisible());
        QCOMPARE(s.texts(), (QStringList{title, text}));
        QCOMPARE(Listener::heard, QStringList{title + u". "_s + text});
        // The step of the undo is gone, so a second try is not possible.
        QVERIFY(!s.button(u"Try again"_s));
        s.click(u"Close "_s + title);
        QCOMPARE(s.asked(), QStringList{u"dismiss 7"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    void aCountHasItsPluralForm_data()
    {
        QTest::addColumn<int>("items");
        QTest::addColumn<QString>("parts");
        QTest::addColumn<QString>("checks");
        // The first three items have their names in the text.
        QTest::newRow("1") << 4 << u" 1 more item has only a part of its files."_s << u" Check 1 more item."_s;
        QTest::newRow("2") << 5 << u" few: 2 more items have only a part of their files."_s
                           << u" few: Check 2 more items."_s;
        QTest::newRow("5") << 8 << u" many: 5 more items have only a part of their files."_s
                           << u" many: Check 5 more items."_s;
    }

    void aCountHasItsPluralForm()
    {
        QFETCH(const int, items);
        QFETCH(const QString, parts);
        QFETCH(const QString, checks);
        PluralForms forms;
        forms.use(u"transfertexts"_s);
        QStringList names;
        QVariantList faults;
        for (int i = 0; i < items; ++i) {
            names.append(QString(QChar(u'a' + i)));
            faults.append(failure("other", names.constLast().toLatin1(), with(kDoubt, kFault)));
        }
        const auto textOf = [](const QVariantMap& task) {
            DialogScene s(kTasks);
            s.set("tasks", QVariantList{task});
            s.settle();
            return s.texts().join(u' ');
        };
        const QString undo =
            textOf(failedUndo(u"trash"_s, {}, {{u"count"_s, items}, {u"done"_s, items}, {u"partial"_s, names}}));
        QVERIFY2(undo.endsWith(parts), qPrintable(undo));
        const QString move = textOf(ended(true, items, items, faults));
        QVERIFY2(move.endsWith(checks), qPrintable(move));
    }

    void anUndoOfAMove_data()
    {
        QTest::addColumn<QVariantMap>("task");
        QTest::addColumn<QString>("text");
        // From Work back to the desktop, and from the desktop back to Work.
        const auto both = [](const char* tag, const QVariantMap& item, const char* toDesktop, const char* toWork) {
            const QVariantMap one{{u"label"_s, u"Projects"_s}, {u"isBack"_s, true}};
            const QVariantMap here = with(with(one, {{u"oldPlace"_s, QString()}}), item);
            const QVariantMap there = with(with(one, {{u"oldPlace"_s, u"Work"_s}}), item);
            QTest::addRow("%s, to the desktop", tag) << failedUndo(
                u"move"_s, u"other"_s,
                {{u"label"_s, u"Projects"_s}, {u"place"_s, u"Work"_s}, {u"failures"_s, QVariantList{here}}})
                                                     << QString::fromLatin1(toDesktop);
            QTest::addRow("%s, to Work", tag) << failedUndo(
                u"move"_s, u"other"_s, {{u"label"_s, u"Projects"_s}, {u"failures"_s, QVariantList{there}}})
                                              << QString::fromLatin1(toWork);
        };
        const QVariantMap gone{{u"original"_s, u"gone"_s}};
        const QVariantMap whole{{u"original"_s, u"whole"_s}};
        const QVariantMap part{{u"original"_s, u"part"_s}};
        const QVariantMap more{{u"original"_s, u"part"_s}, {u"originalHasMore"_s, true}};
        const QVariantMap doubt{{u"original"_s, u"gone"_s}, {u"isIncomplete"_s, true}};
        const QVariantMap hidden{{u"hasHiddenCopy"_s, true}};
        const QVariantMap rest{{u"isOriginalHidden"_s, true}};
        const QVariantMap none{{u"isBack"_s, false}};
        const QVariantMap blind{{u"originalCanBeThere"_s, true}};
        const QVariantMap other{{u"newLabel"_s, u"Projects 2"_s}};
        const QVariantMap fault{{u"hasWriteError"_s, true}};
        const QVariantMap moved{{u"targetFolder"_s, u"moved"_s}};
        const QVariantMap away{{u"targetFolder"_s, u"deleted"_s}};
        const QVariantMap lost{{u"targetFolder"_s, u"notFound"_s}};
        both("another name", with(gone, other), "Projects is back on the desktop, with the name Projects 2.",
             "Projects is back in Work, with the name Projects 2.");
        both("the other one stays", whole, "Projects is back on the desktop. The one in Work was not deleted.",
             "Projects is back in Work. The one on the desktop was not deleted.");
        both("the other one stays, and another name", with(whole, other),
             "Projects is back on the desktop, with the name Projects 2. The one in Work was not deleted.",
             "Projects is back in Work, with the name Projects 2. The one on the desktop was not deleted.");
        both("a part of the other one", part,
             "Projects is back on the desktop. The one in Work has only a part of its files.",
             "Projects is back in Work. The one on the desktop has only a part of its files.");
        both("a part has a hidden name", with(part, rest),
             "Projects is back on the desktop. The one in Work has only a part of its files. A part of the one in Work "
             "has a hidden name now.",
             "Projects is back in Work. The one on the desktop has only a part of its files. A part of the one on the "
             "desktop has a hidden name now.");
        both("incomplete", doubt,
             "Projects is back on the desktop, but it can be incomplete. The one in Work does not exist any more.",
             "Projects is back in Work, but it can be incomplete. The one on the desktop does not exist any more.");
        both(
            "incomplete, and another name", with(doubt, other),
            "Projects is back on the desktop, with the name Projects 2, but it can be incomplete. The one in Work does "
            "not exist any more.",
            "Projects is back in Work, with the name Projects 2, but it can be incomplete. The one on the desktop does "
            "not exist any more.");
        both(
            "incomplete, and a part of the other one", more,
            "Projects is back on the desktop, but it can be incomplete. The one in Work has only a part of its files.",
            "Projects is back in Work, but it can be incomplete. The one on the desktop has only a part of its files.");
        both("a fault of the disk", with(gone, fault), "The disk reported an error. Check Projects.",
             "The disk reported an error. Check Projects.");
        both("a fault of the disk, and another name", with(with(gone, fault), other),
             "Projects is back on the desktop, with the name Projects 2. The disk reported an error. Check Projects 2.",
             "Projects is back in Work, with the name Projects 2. The disk reported an error. Check Projects 2.");
        both("only a hidden name", with(with(gone, hidden), none),
             "The one in Work does not exist any more. A complete copy with a hidden name is on the desktop.",
             "The one on the desktop does not exist any more. A complete copy with a hidden name is in Work.");
        both("only a hidden name, and incomplete", with(with(with(doubt, hidden), fault), none),
             "The one in Work does not exist any more. A copy with a hidden name is on the desktop, but it can be "
             "incomplete.",
             "The one on the desktop does not exist any more. A copy with a hidden name is in Work, but it can be "
             "incomplete.");
        both("the folder is moved", with(gone, moved), "The desktop folder was moved. Projects is in it.",
             "The folder Work was moved. Projects is in it.");
        both("the folder is moved, and another name", with(with(gone, moved), other),
             "The desktop folder was moved. Projects is in it, with the name Projects 2.",
             "The folder Work was moved. Projects is in it, with the name Projects 2.");
        both(
            "the folder is moved, and incomplete", with(doubt, moved),
            "The desktop folder was moved. Projects is in it, but it can be incomplete. The one in Work does not exist "
            "any more.",
            "The folder Work was moved. Projects is in it, but it can be incomplete. The one on the desktop does not "
            "exist any more.");
        both(
            "the folder is moved, incomplete, and another name", with(with(doubt, moved), other),
            "The desktop folder was moved. Projects is in it, with the name Projects 2, but it can be incomplete. The "
            "one in Work does not exist any more.",
            "The folder Work was moved. Projects is in it, with the name Projects 2, but it can be incomplete. The one "
            "on the desktop does not exist any more.");
        both(
            "the folder is moved, and only a hidden name", with(with(with(gone, moved), hidden), none),
            "The one in Work does not exist any more. The desktop folder was moved. A complete copy with a hidden name "
            "is in it.",
            "The one on the desktop does not exist any more. The folder Work was moved. A complete copy with a hidden "
            "name is in it.");
        both("the folder is moved, and the other one stays", with(with(whole, moved), fault),
             "The desktop folder was moved. Projects is in it. The one in Work was not deleted. The disk reported an "
             "error. Check Projects.",
             "The folder Work was moved. Projects is in it. The one on the desktop was not deleted. The disk reported "
             "an "
             "error. Check Projects.");
        both("the folder is not available", with(with(gone, away), fault),
             "The desktop folder is not available. Projects was in it.",
             "The folder Work is not available. Projects was in it.");
        both("the folder is not found, and another name", with(with(gone, lost), other),
             "The desktop folder is not available. Projects was in it, with the name Projects 2.",
             "The folder Work is not available. Projects was in it, with the name Projects 2.");
        both("the folder is not available, and incomplete", with(doubt, away),
             "The desktop folder is not available. Projects was in it. The one in Work does not exist any more.",
             "The folder Work is not available. Projects was in it. The one on the desktop does not exist any more.");
        both("the folder is not available, incomplete, and only a hidden name",
             with(with(with(doubt, away), hidden), none),
             "The one in Work does not exist any more. The desktop folder is not available. A copy with a hidden name "
             "was in it.",
             "The one on the desktop does not exist any more. The folder Work is not available. A copy with a hidden "
             "name was in it.");
        both("the item is not back", with(none, {{u"cause"_s, u"other"_s}, {u"fileName"_s, u"/Projects"_s}}),
             "An error occurred. The move of Projects is not undone.",
             "An error occurred. The move of Projects is not undone.");

        both("the item is not back, and the other one stays", with(whole, none),
             "An error occurred. The move of Projects is not undone.",
             "An error occurred. The move of Projects is not undone.");
        both("nothing is back, and only a part of the other one", with(more, none),
             "An error occurred. The move of Projects is not undone. The one in Work has only a part of its files.",
             "An error occurred. The move of Projects is not undone. The one on the desktop has only a part of its "
             "files.");
        both("both are gone", with(gone, none),
             "An error occurred. The move of Projects is not undone. The one in Work does not exist any more.",
             "An error occurred. The move of Projects is not undone. The one on the desktop does not exist any more.");
        const QVariantMap copy = with(none, hidden);
        both("a complete copy with a hidden name, and the other one did not change", copy,
             "An error occurred. The move of Projects is not undone. A complete copy with a hidden name is on the "
             "desktop.",
             "An error occurred. The move of Projects is not undone. A complete copy with a hidden name is in Work.");
        both("the same, and the folder is moved", with(copy, moved),
             "An error occurred. The move of Projects is not undone. The desktop folder was moved. A complete copy "
             "with a "
             "hidden name is in it.",
             "An error occurred. The move of Projects is not undone. The folder Work was moved. A complete copy with a "
             "hidden name is in it.");
        both(
            "nothing is back, and the other one has a hidden name", with(with(gone, rest), none),
            "An error occurred. The move of Projects is not undone. A part of the one in Work has a hidden name now.",
            "An error occurred. The move of Projects is not undone. A part of the one on the desktop has a hidden name "
            "now.");
        both(
            "the same, and the disk can read it", with(none, rest),
            "An error occurred. The move of Projects is not undone. A part of the one in Work has a hidden name now.",
            "An error occurred. The move of Projects is not undone. A part of the one on the desktop has a hidden name "
            "now.");
        const QVariantMap left{{u"isBack"_s, false}, {u"hiddenRest"_s, u".phosphor-1"_s}};
        both("a part of the copy could not be removed", left,
             "An error occurred. The move of Projects is not undone. A hidden part of Projects stays on the desktop.",
             "An error occurred. The move of Projects is not undone. A hidden part of Projects stays in Work.");
        both("the same, and the other one is gone", with(gone, left),
             "An error occurred. The move of Projects is not undone. The one in Work does not exist any more. A hidden "
             "part of Projects stays on the desktop.",
             "An error occurred. The move of Projects is not undone. The one on the desktop does not exist any more. A "
             "hidden part of Projects stays in Work.");
        both("the same, and the folder is moved", with(left, moved),
             "An error occurred. The move of Projects is not undone. The desktop folder was moved. A hidden part of "
             "Projects stays in it.",
             "An error occurred. The move of Projects is not undone. The folder Work was moved. A hidden part of "
             "Projects "
             "stays in it.");
        both(
            "the same, and the folder is not available", with(left, away),
            "An error occurred. The move of Projects is not undone. The desktop folder is not available. A hidden part "
            "of Projects was in it.",
            "An error occurred. The move of Projects is not undone. The folder Work is not available. A hidden part of "
            "Projects was in it.");
        both("only a hidden name, and the disk does not show the other one",
             with(with(with(gone, hidden), none), blind),
             "An error occurred. The move of Projects is not undone. The one in Work can still be there. A complete "
             "copy "
             "with a hidden name is on the desktop.",
             "An error occurred. The move of Projects is not undone. The one on the desktop can still be there. A "
             "complete "
             "copy with a hidden name is in Work.");
        both("all of the other one has a hidden name", with(gone, rest),
             "Projects is back on the desktop. A part of the one in Work has a hidden name now.",
             "Projects is back in Work. A part of the one on the desktop has a hidden name now.");
        both("the disk does not show the other one", with(gone, blind),
             "Projects is back on the desktop. The one in Work can still be there.",
             "Projects is back in Work. The one on the desktop can still be there.");
        both("incomplete, and the disk does not show the other one", with(doubt, blind),
             "Projects is back on the desktop, but it can be incomplete. The one in Work can still be there.",
             "Projects is back in Work, but it can be incomplete. The one on the desktop can still be there.");

        const auto named = [](const char* name, const QVariantMap& values) {
            return with({{u"label"_s, QLatin1String(name)}, {u"isBack"_s, !values.contains(u"cause"_s)}}, values);
        };
        const auto several = [](const QString& cause, int done, int count, const QVariantList& items) {
            return failedUndo(u"move"_s, cause,
                              {{u"label"_s, QString()},
                               {u"place"_s, u"Work"_s},
                               {u"count"_s, count},
                               {u"done"_s, done},
                               {u"failures"_s, items}});
        };
        QTest::newRow("one of three is not back, and one is not as it was")
            << several(u"diskFull"_s, 2, 3, {named("a", {{u"cause"_s, u"diskFull"_s}}), named("b", whole)})
            << u"The disk is full. 2 of 3 items are changed back. b is back on the desktop. The one in Work was not "
               "deleted."_s;
        QTest::newRow("a stop by the user, and one is not as it was")
            << several(u"canceled"_s, 1, 3, {named("a", {{u"cause"_s, u"canceled"_s}}), named("b", whole)})
            << u"b is back on the desktop. The one in Work was not deleted."_s;
        QTest::newRow("the item that can be incomplete is the first")
            << several({}, 4, 4,
                       {named("a", with(gone, fault)), named("b", whole), named("c", part), named("d", doubt)})
            << u"d is back on the desktop, but it can be incomplete. The one in Work does not exist any more. c is "
               u"back "
               "on the desktop. The one in Work has only a part of its files. b is back on the desktop. The one in "
               "Work "
               "was not deleted. Check 1 more item."_s;
        QTest::newRow("five faults of the disk")
            << several({}, 5, 5,
                       {named("a", with(gone, fault)), named("b", with(gone, fault)), named("c", with(gone, fault)),
                        named("d", with(gone, fault)), named("e", with(gone, fault))})
            << u"The disk reported an error. Check a. Check b. Check c. Check 2 more items."_s;
        QTest::newRow("two items in one moved folder")
            << several({}, 2, 2, {named("a", with(gone, moved)), named("b", with(gone, moved))})
            << u"The desktop folder was moved. a is in it. b is in it."_s;
        QTest::newRow("items in different moved folders")
            << several(
                   {}, 2, 2,
                   {named("a", with(gone, moved)), named("b", with(with(gone, moved), {{u"oldPlace"_s, u"Films"_s}}))})
            << u"The desktop folder was moved. a is in it. The folder Films was moved. b is in it."_s;
        QTest::newRow("the folder is named again after another place")
            << several({}, 2, 2, {named("a", with(whole, moved)), named("b", with(whole, moved))})
            << u"The desktop folder was moved. a is in it. The one in Work was not deleted. The desktop folder was "
               u"moved. "
               "b is in it. The one in Work was not deleted."_s;
        QTest::newRow("two old folders with the same name")
            << several(
                   {}, 2, 2,
                   {named("a", with(with(gone, moved), {{u"oldPlace"_s, u"Work"_s}, {u"oldFolder"_s, u"/1/Work"_s}})),
                    named("b", with(with(gone, moved), {{u"oldPlace"_s, u"Work"_s}, {u"oldFolder"_s, u"/2/Work"_s}}))})
            << u"The folder Work was moved. a is in it. The folder Work was moved. b is in it."_s;
        QTest::newRow("several items with only a hidden name have their names")
            << several(u"invalidName"_s, 0, 2,
                       {named("a", with(with(gone, hidden), none)), named("b", with(with(doubt, hidden), none))})
            << u"The disk does not accept the name. 0 of 2 items are changed back. The move of b is not undone. The "
               u"one in "
               "Work does not exist any more. A copy with a hidden name is on the desktop, but it can be incomplete. "
               "The "
               "move of a is not undone. The one in Work does not exist any more. A complete copy with a hidden name "
               "is on "
               "the desktop."_s;
        QTest::newRow("the item that lost files comes first")
            << several(u"other"_s, 1, 2, {named("a", with(doubt, other)), named("b", with(more, none))})
            << u"An error occurred. 1 of 2 items is changed back. The move of b is not undone. The one in Work has "
               u"only a "
               "part of its files. a is back on the desktop, with the name Projects 2, but it can be incomplete. The "
               "one "
               "in Work does not exist any more."_s;
        QTest::newRow("a stop by the user, and an item that lost files")
            << several(u"canceled"_s, 0, 2, {named("b", with(more, none))})
            << u"The move of b is not undone. The one in Work has only a part of its files."_s;
        QTest::newRow("an item with nothing to tell")
            << several({}, 2, 2, {named("a", gone), named("b", whole)})
            << u"b is back on the desktop. The one in Work was not deleted."_s;
        QTest::newRow("names are data")
            << several({}, 2, 2,
                       {named("%1 %2 $&", with(whole, {{u"newLabel"_s, u"%3 %1"_s}, {u"oldPlace"_s, u"%2"_s}}))})
            << u"%1 %2 $& is back in %2, with the name %3 %1. The one in Work was not deleted."_s;
    }

    /// The item is back, but the undo did not do all of it.
    void anUndoOfAMove()
    {
        QFETCH(const QVariantMap, task);
        QFETCH(const QString, text);
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{task});
        s.settle();
        QCOMPARE(s.texts(), (QStringList{u"Undo move"_s, text}));
        QVERIFY(!s.button(u"Try again"_s));
        QCOMPARE(s.warnings, QStringList());
    }

    void anUndoWithNoNewsShowsNoCard()
    {
        DialogScene s(kTasks);
        for (const QVariantMap& task :
             {failedUndo(u"move"_s, u"canceled"_s),
              failedUndo(u"rename"_s, u"other"_s, {{u"count"_s, 3}, {u"done"_s, 3}}),
              failedUndo(u"rename"_s, u"other"_s, {{u"count"_s, 1}, {u"done"_s, 1}}),
              failedUndo(u"trash"_s, u"other"_s, {{u"done"_s, 1}, {u"partial"_s, QStringList()}}),
              failedUndo(u"move"_s, u"other"_s,
                         {{u"failures"_s, QVariantList{QVariantMap{{u"original"_s, u"gone"_s}, {u"isBack"_s, true}}}}}),
              failedUndo(u"another kind"_s)}) {
            s.set("tasks", QVariantList{task});
            QVERIFY(!s.dialog->isVisible());
        }
        QCOMPARE(s.warnings, QStringList());
    }

    void aTrashThatIsNotEmpty_data()
    {
        QTest::addColumn<int>("count");
        QTest::addColumn<QVariantList>("failures");
        QTest::addColumn<QString>("text");
        const auto item = [](const QString& name, const QString& cause, bool isUnsure, bool isInTrash = true) {
            return QVariantMap{{u"label"_s, name},
                               {u"cause"_s, cause},
                               {u"isUnsure"_s, isUnsure},
                               {u"isInTrash"_s, isInTrash}};
        };
        const auto kept = [&item](const QString& name) {
            return item(name, u"noPermission"_s, false);
        };
        const auto unsure = [&item](const QString& name) {
            return item(name, u"other"_s, true);
        };
        const auto row = [](const char* name, int count, const QVariantList& failures, const char* text) {
            QTest::newRow(name) << count << failures << QString::fromUtf8(text);
        };
        row("one that is not certain", 12, {unsure(u"notes.txt"_s)},
            "notes.txt is still in the trash. It is not certain that you deleted it. Open the trash to check it.");
        row("one with a cause", 12, {kept(u"notes.txt"_s)},
            "You do not have permission. notes.txt is still in the trash.");
        row("several with a cause", 12, {kept(u"a"_s), kept(u"b"_s), kept(u"c"_s)},
            "You do not have permission. 3 of 12 items are still in the trash.");
        row("one of several is not certain", 12, {kept(u"a"_s), kept(u"b"_s), unsure(u"notes.txt"_s)},
            "You do not have permission. 3 of 12 items are still in the trash. It is not certain that you deleted "
            "notes.txt. Open the trash to check it.");
        // The cause is that of the first item with one, also when it comes later.
        const QVariantList three{unsure(u"Photos"_s), unsure(u"notes.txt"_s), unsure(u"Music"_s), kept(u"a"_s)};
        const QByteArray threeText =
            "It is not certain that you deleted some of them. Check Photos. Check notes.txt. Check Music.";
        row("three are not certain", 12, three,
            QByteArray("You do not have permission. 4 of 12 items are still in the trash. " + threeText).constData());
        row("four are not certain", 12, three + QVariantList{unsure(u"Plan.txt"_s)},
            QByteArray("You do not have permission. 5 of 12 items are still in the trash. " + threeText
                       + " Check 1 more item.")
                .constData());
        row("five are not certain", 12, three + QVariantList{unsure(u"Plan.txt"_s), unsure(u"b"_s)},
            QByteArray("You do not have permission. 6 of 12 items are still in the trash. " + threeText
                       + " Check 2 more items.")
                .constData());
        row("only items that are not certain", 12, {unsure(u"a"_s), unsure(u"b"_s)},
            "2 of 12 items are still in the trash. It is not certain that you deleted them. Open the trash to check "
            "them.");
        row("nobody saw it", 12, {item(u"notes.txt"_s, u"changed"_s, false, false)},
            "Another program changed the files. notes.txt can still be in the trash.");
        row("nobody saw one of them", 12, {kept(u"a"_s), kept(u"b"_s), item(u"c"_s, u"changed"_s, false, false)},
            "You do not have permission. 3 of 12 items can still be in the trash.");
        const QVariantMap unseen = item(u"c"_s, u"other"_s, false, false);
        row("nobody saw one of several", 12, {unseen, unseen, unseen},
            "An error occurred. Some items can still be in the trash.");
        row("nothing is deleted", 2, {kept(u"a"_s), kept(u"b"_s)},
            "You do not have permission. The trash is not emptied.");
        row("the one item is not deleted", 1, {kept(u"notes.txt"_s)},
            "You do not have permission. notes.txt is still in the trash.");
        row("nothing is deleted, and one is not certain", 2, {kept(u"a"_s), unsure(u"b"_s)},
            "You do not have permission. 2 of 2 items are still in the trash. It is not certain that you deleted b. "
            "Open the trash to check it.");
        row("it is gone", 12, {item(u"notes.txt"_s, u"missing"_s, false, false)},
            "Another program changed the files. notes.txt can still be in the trash.");
        // An undo had the item, and it stays. No cause is told, because no program and no disk was the reason.
        const QVariantMap used = item(u"notes.txt"_s, u"usedByUndo"_s, false);
        row("one that an undo had", 1, {used}, "notes.txt is still in the trash.");
        row("one of several that an undo had", 12, {used}, "notes.txt is still in the trash.");
        row("several that an undo had", 12, {used, used, used}, "3 of 12 items are still in the trash.");
        row("an undo and another cause", 12, {used, kept(u"a"_s), kept(u"b"_s)},
            "You do not have permission. 3 of 12 items are still in the trash.");
        row("an undo and one that is not certain", 12, {used, unsure(u"a"_s)},
            "2 of 12 items are still in the trash. It is not certain that you deleted a. Open the trash to check it.");
        row("no count", 0, {kept(u"a"_s), kept(u"b"_s)},
            "You do not have permission. 2 of 2 items are still in the trash.");
        row("names are data", 12, {kept(u"a"_s), unsure(u"%1 $&"_s)},
            "You do not have permission. 2 of 12 items are still in the trash. It is not certain that you deleted "
            "%1 $&. Open the trash to check it.");
    }

    void aTrashThatIsNotEmpty()
    {
        QFETCH(const int, count);
        QFETCH(const QVariantList, failures);
        QFETCH(const QString, text);
        const Listener listener;
        DialogScene s(kTasks);
        s.set(
            "tasks",
            QVariantList{
                QVariantMap{{u"id"_s, 1}, {u"isEmptyTrash"_s, true}, {u"count"_s, count}, {u"failures"_s, failures}}});
        s.settle();
        QCOMPARE(s.texts(), (QStringList{u"Empty the trash"_s, text}));
        QVERIFY(!s.button(u"Try again"_s));
        QCOMPARE(Listener::heard, QStringList{u"Empty the trash. "_s + text});
        QCOMPARE(s.warnings, QStringList());
    }

    void anEmptyTrashShowsNoCard()
    {
        DialogScene s(kTasks);
        const QVariantMap stopped{{u"label"_s, u"a"_s}, {u"cause"_s, u"canceled"_s}};
        const QVariantMap kept{{u"label"_s, u"b"_s}, {u"cause"_s, u"noPermission"_s}, {u"isInTrash"_s, true}};
        for (const QVariantList& failures : {QVariantList(), QVariantList{stopped}, QVariantList{kept, stopped}}) {
            s.set(
                "tasks",
                QVariantList{
                    QVariantMap{{u"id"_s, 1}, {u"isEmptyTrash"_s, true}, {u"count"_s, 12}, {u"failures"_s, failures}}});
            QVERIFY(!s.dialog->isVisible());
        }
        QCOMPARE(s.warnings, QStringList());
    }

    /// The link failed while a copy runs. The copy keeps its row and the keyboard.
    void aLinkBesideACopy()
    {
        const Listener listener;
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A")});
        s.button(u"Stop Copy A to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(1, "A"), failedLink(u"location"_s, u"diskFull"_s, u"Studio server"_s)});
        s.settle();
        QVERIFY(s.button(u"Stop Copy A to the desktop"_s)->hasActiveFocus());
        QCOMPARE(Listener::heard,
                 QStringList{u"Link to a location. The disk is full. The link to Studio server is not made."_s});
    }

    /// The card is not there before the first link that failed. A screen reader can ignore an item that does not
    /// show, so the card must show first. The app takes the task away at the second try, and it is a new one then.
    void aScreenReaderHearsOfEachTry()
    {
        const Listener listener;
        DialogScene s(kTasks);
        QVariantMap link = failedLink(u"app"_s, u"diskFull"_s, u"Browser"_s);
        const QString text = u"Link to an app. The disk is full. The link to Browser is not made."_s;
        s.set("tasks", QVariantList{link});
        s.settle();
        QCOMPARE(Listener::heard, QStringList{text});
        s.set("tasks", QVariantList());
        QVERIFY(!s.dialog->isVisible());
        link[u"id"_s] = 8;
        s.set("tasks", QVariantList{link});
        s.settle();
        QCOMPARE(Listener::heard, (QStringList{text, text}));
        // Two at once are both told.
        s.set("tasks", QVariantList());
        s.set("tasks", QVariantList{link, failedLink(u"location"_s, u"diskFull"_s, u"Work"_s)});
        s.settle();
        QCOMPARE(Listener::heard.size(), 4);
        QCOMPARE(Listener::hidden, 0);
    }

    /// A name from right to left does not change the order of the sentence.
    void theDirectionOfTheNameOfAnOnlyCopy()
    {
        DialogScene s(kTasks);
        const QString name = u"\u05D0\u05D1. OK"_s;
        const QString safe = u'\u2068' + name + u'\u2069';
        const std::pair<QVariantMap, QString> ends[]{
            {kGone, safe + u" is on the desktop. The original does not exist any more."_s},
            {with(kGone, kHidden),
             u"The original "_s + safe
                 + u" does not exist any more. A complete copy with a hidden name is on the desktop."_s}};
        for (const auto& [more, text] : ends) {
            s.set("tasks", QVariantList{ended(false, 1, 1, {with(failure("other", "", more), {{u"label"_s, name}})})});
            QCOMPARE(detailsOf(s), QStringList{text});
        }
        // The folder has a name of its own in these sentences.
        const QString folder = u"\u05D2\u05D3. 1"_s;
        const QString safeFolder = u'\u2068' + folder + u'\u2069';
        const QVariantMap away{{u"targetFolder"_s, u"deleted"_s}};
        const std::pair<QVariantMap, QString> inFolder[]{
            {with(kGone, kMoved),
             u"The original "_s + safe + u" does not exist any more. The folder "_s + safeFolder
                 + u" was moved. The copy is in it."_s},
            {with(kWhole, kMoved),
             u"The folder "_s + safeFolder + u" was moved. The copy of "_s + safe
                 + u" is in it. The original was not deleted."_s},
            {with(with(kGone, kHidden), away),
             u"The original "_s + safe + u" does not exist any more. The folder "_s + safeFolder
                 + u" is not available. A complete copy with a hidden name was in it."_s},
            {with(kWhole, away),
             u"The folder "_s + safeFolder + u" is not available. The copy of "_s + safe
                 + u" was in it. The original was not deleted."_s}};
        for (const auto& [more, text] : inFolder) {
            const QVariantMap entry = with(failure("other", "", more), {{u"label"_s, name}});
            s.set("tasks", QVariantList{ended(false, 1, 1, {entry}, {{u"place"_s, folder}})});
            QCOMPARE(detailsOf(s), QStringList{text});
        }
    }

    /// The card closes at a good end, and at a clean stop by the user.
    void anEndWithNoNewsClosesTheCard()
    {
        DialogScene s(kTasks);
        for (const QVariantMap& end :
             {ended(false, 1, 1, {}), ended(false, 1, 0, {failure("canceled")}),
              ended(true, 4, 1, {failure("canceled")}), ended(false, 9, 4, {failure("canceled")})}) {
            s.set("tasks", QVariantList{with(working(3, "Projects"), {})});
            QVERIFY(s.dialog->isVisible());
            s.set("tasks", QVariantList{end});
            QVERIFY(!s.dialog->isVisible());
        }
        QCOMPARE(s.asked(), QStringList());
        QCOMPARE(s.warnings, QStringList());
    }

    /// The numbers change 10 times in a second. The button that the user presses must stay.
    void aPressLivesThroughANewNumber()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A")});
        const QPoint at = DialogScene::centerOf(s.button(u"Stop Copy A to the desktop"_s));
        QTest::mousePress(s.window, Qt::LeftButton, {}, at);
        s.set("tasks", QVariantList{working(1, "A", 0.5)});
        QTest::mouseRelease(s.window, Qt::LeftButton, {}, at);
        QCOMPARE(s.asked(), QStringList{u"stop 1"_s});
        QCOMPARE(s.warnings, QStringList());
    }

    /// The task above ends between the press and the release. The release counts for the task that the user
    /// pressed, and not for the one that is there now.
    void aPressStopsNoOtherTask()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B"), working(3, "C")});
        const QPoint at = DialogScene::centerOf(s.button(u"Stop Copy B to the desktop"_s));
        QTest::mousePress(s.window, Qt::LeftButton, {}, at);
        s.set("tasks", QVariantList{working(2, "B"), working(3, "C")});
        QCOMPARE(DialogScene::centerOf(s.button(u"Stop Copy C to the desktop"_s)), at);
        QTest::mouseRelease(s.window, Qt::LeftButton, {}, at);
        s.settle();
        QCOMPARE(s.asked(), QStringList{u"stop 2"_s});
    }

    /// The second click of a double click is at the place of another task.
    void aDoubleClickStopsOneTask()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B")});
        const QString second = u"Stop Copy B to the desktop"_s;
        const QPoint at = DialogScene::centerOf(s.button(u"Stop Copy A to the desktop"_s));
        s.click(u"Stop Copy A to the desktop"_s);
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{working(2, "B")});
        QCOMPARE(DialogScene::centerOf(s.button(second)), at);
        s.click(second);
        QCOMPARE(s.asked(), QStringList{u"stop 1"_s});
    }

    /// The button to stop a task becomes the one that closes its message.
    void aDoubleClickClosesNoMessage()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(3, "Projects")});
        s.click(u"Stop Copy Projects to the desktop"_s);
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("canceled", "Projects", kHidden)})});
        s.click(u"Close Copy Projects to the desktop"_s);
        QCOMPARE(s.asked(), QStringList{u"stop 3"_s});
    }

    /// A new number is no new row, so the user can stop a task at each time.
    void aNewNumberDoesNotHoldTheButtons()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A")});
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{working(1, "A", 0.5)});
        s.click(u"Stop Copy A to the desktop"_s);
        QCOMPARE(s.asked(), QStringList{u"stop 1"_s});
    }

    /// The row with the keyboard goes, and the next one gets it.
    void theKeyboardGoesToTheNextTask()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B"), working(3, "C")});
        s.button(u"Stop Copy B to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(1, "A"), working(3, "C")});
        QVERIFY(s.button(u"Stop Copy C to the desktop"_s)->hasActiveFocus());
        s.set("tasks", QVariantList{working(1, "A")});
        QVERIFY(s.button(u"Stop Copy A to the desktop"_s)->hasActiveFocus());
        // Another row above goes at the same time.
        s.set("tasks",
              QVariantList{working(1, "A"), working(2, "B"), working(3, "C"), working(4, "D"), working(5, "E")});
        s.button(u"Stop Copy C to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(2, "B"), working(4, "D"), working(5, "E")});
        QVERIFY(s.button(u"Stop Copy D to the desktop"_s)->hasActiveFocus());
        // It goes to the button that closes, and not to the one that starts a copy.
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("diskFull")}), working(5, "E")});
        s.button(u"Stop Copy E to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("diskFull")})});
        QVERIFY(s.button(u"Close Copy Projects to the desktop"_s)->hasActiveFocus());
    }

    void aRowGoesInAnInactiveWindow()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B")});
        s.button(u"Stop Copy A to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.whileInactive([&s] {
            s.set("tasks", QVariantList{working(2, "B")});
        });
        QVERIFY(s.button(u"Stop Copy B to the desktop"_s)->hasActiveFocus());
    }

    /// The second try has the same id. The button for it hides, and does not keep the keyboard.
    void aSecondTryOfTheSameTask()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("diskFull")})});
        s.button(u"Try again"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.key(Qt::Key_Space);
        s.set("tasks", QVariantList{working(3, "Projects")});
        QVERIFY(s.button(u"Stop Copy Projects to the desktop"_s)->hasActiveFocus());
        QCOMPARE(s.asked(), QStringList{u"retry 3 /Projects"_s});
        // The second press of a double one does not stop the new try.
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("diskFull")})});
        s.button(u"Try again"_s)->forceActiveFocus(Qt::TabFocusReason);
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{working(3, "Projects")});
        s.key(Qt::Key_Space);
        QCOMPARE(s.asked(), QStringList{u"retry 3 /Projects"_s});
    }

    /// In a focus scope, a button of the card keeps its turn while another item has the keyboard.
    void theKeyboardOfAnotherItem()
    {
        DialogScene s(R"(
            FocusScope {
                FileTasks {
                    objectName: "dialog"
                    _calmTime: 0
                }
            }
            TextInput { objectName: "other" }
        )");
        auto* const other = s.window->findChild<QQuickItem*>(u"other"_s);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B")});
        s.button(u"Stop Copy A to the desktop"_s)->forceActiveFocus(Qt::TabFocusReason);
        other->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(2, "B")});
        QVERIFY(other->hasActiveFocus());
        s.set("tasks", QVariantList{ended(false, 1, 0, {failure("diskFull")})});
        s.button(u"Try again"_s)->forceActiveFocus(Qt::TabFocusReason);
        other->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(3, "Projects")});
        QVERIFY(other->hasActiveFocus());
    }

    /// A row that comes or moves puts another button below the pointer.
    void aNewOrderHoldsTheButtons()
    {
        DialogScene s(kTasks);
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B")});
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{working(2, "B"), working(1, "A")});
        s.click(u"Stop Copy B to the desktop"_s);
        QCOMPARE(s.asked(), QStringList());
        s.set("_calmTime", 0);
        s.set("tasks", QVariantList{working(1, "A")});
        s.set("_calmTime", 100000);
        s.set("tasks", QVariantList{working(3, "C"), working(1, "A")});
        s.click(u"Stop Copy C to the desktop"_s);
        QCOMPARE(s.asked(), QStringList());
    }

    /// The card takes no focus, so a screen reader must hear of a bad end.
    void aScreenReaderHearsOfTheEnd()
    {
        const Listener listener;
        DialogScene s(kTasks);
        const QVariantMap end = ended(false, 1, 0, {failure("diskFull")});
        s.set("tasks", QVariantList{working(3, "Projects")});
        s.settle();
        QCOMPARE(Listener::heard, QStringList());
        s.set("tasks", QVariantList{end});
        s.set("tasks", QVariantList{end, working(4, "B")});
        const QString text = u"Copy Projects to the desktop. The disk is full. Projects is not copied."_s;
        s.settle();
        QCOMPARE(Listener::heard, QStringList{text});
        // The second try fails too.
        s.set("tasks", QVariantList{working(3, "Projects")});
        s.set("tasks", QVariantList{end});
        s.settle();
        QCOMPARE(Listener::heard, (QStringList{text, text}));
        // A row that is new and has its end is told once.
        QVariantMap late = end;
        late[u"id"_s] = 5;
        s.set("tasks", QVariantList{end, late});
        s.settle();
        QCOMPARE(Listener::heard, (QStringList{text, text, text}));
    }

    /// A press on the card does not reach the desktop below it.
    void aPressOnTheCardStaysThere()
    {
        DialogScene s(R"(
            MouseArea { anchors.fill: parent; onPressed: root.note("desktop") }
            FileTasks { objectName: "dialog" }
        )");
        s.set("tasks", QVariantList{working(1, "A")});
        QTest::mouseClick(s.window, Qt::LeftButton, {}, {3, 30});
        QCOMPARE(s.asked(), QStringList());
        QTest::mouseClick(s.window, Qt::LeftButton, {}, {600, 600});
        QCOMPARE(s.asked(), QStringList{u"desktop"_s});
    }

    /// The keyboard stays at its task, also when others come, go and change their order.
    void theKeyboardStaysAtItsTask()
    {
        DialogScene s(kTasks);
        const auto stop = [&s](const char* name) {
            return s.button(u"Stop Copy %1 to the desktop"_s.arg(QLatin1String(name)));
        };
        s.set("tasks", QVariantList{working(1, "A"), working(2, "B"), working(3, "C")});
        stop("B")->forceActiveFocus(Qt::TabFocusReason);
        s.set("tasks", QVariantList{working(4, "D"), working(3, "C"), working(2, "B", 0.9)});
        QVERIFY(DialogScene::centerOf(stop("D")).y() < DialogScene::centerOf(stop("C")).y());
        QVERIFY(DialogScene::centerOf(stop("C")).y() < DialogScene::centerOf(stop("B")).y());
        QCOMPARE(s.buttons().size(), 3);
        QVERIFY(stop("B")->hasActiveFocus());
        s.key(Qt::Key_Space);
        QCOMPARE(s.asked(), QStringList{u"stop 2"_s});
    }

    /// A file name is bytes, and not each one is text.
    void aSecondTryHasTheExactName()
    {
        DialogScene s(kTasks);
        const QByteArray name("/a\xff\xfe b");
        QVariantMap failed = failure("diskFull");
        failed[u"fileName"_s] = name;
        s.set("tasks", QVariantList{ended(false, 1, 0, {failed})});
        const QSignalSpy spy(s.dialog, SIGNAL(retried(QVariant, QVariant)));
        s.click(u"Try again"_s);
        QCOMPARE(spy.size(), 1);
        QVariant value = spy.first().at(1);
        if (value.metaType() == QMetaType::fromType<QJSValue>()) {
            value = value.value<QJSValue>().toVariant();
        }
        const QVariantList names = value.toList();
        QCOMPARE(names.size(), 1);
        QCOMPARE(names.first().toByteArray(), name);
    }

    void aNewTaskTakesNoFocus()
    {
        DialogScene s(R"(
            TextInput { objectName: "other" }
            FileTasks { objectName: "dialog" }
        )");
        auto* const other = s.window->findChild<QQuickItem*>(u"other"_s);
        other->forceActiveFocus();
        s.set("tasks", QVariantList{working(1, "A")});
        QVERIFY(other->hasActiveFocus());
    }
};

QTEST_MAIN(TestFileTasks)
#include "test_filetasks.moc"
