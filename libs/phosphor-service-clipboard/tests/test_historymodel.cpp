// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Unit test for the clipboard history model. It drives the model with a fake
// clipboard source that delivers selection / data edges directly, so the whole
// policy (preferred-MIME selection, dedup move-to-front, cap eviction,
// sensitive-selection exclusion, preview generation) is exercised
// deterministically with no live compositor. The fake links nothing from
// phosphor-wayland; the production ClipboardDevice adapter is exercised through
// the CLI demo against a real session.

#include "clipboardhistorymodel.h"
#include "fakeclipboardsource.h"

#include <QAbstractItemModelTester>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

#include <chrono>

using namespace PhosphorServiceClipboard;

namespace {

// Answers each read at once, for the tests of what the history does with a content.
class ReadyClipboardSource : public FakeClipboardSource
{
public:
    void push(const QStringList& mimeTypes, const QMap<QString, QByteArray>& contents)
    {
        pushSelection(mimeTypes, contents);
        answerAll();
    }
    void pushText(const QByteArray& text)
    {
        push({QStringLiteral("text/plain;charset=utf-8")}, {{QStringLiteral("text/plain;charset=utf-8"), text}});
    }
    void clearText()
    {
        push({}, {});
    }
};

const QString kText = QStringLiteral("text/plain;charset=utf-8");

QStringList previews(const ClipboardHistoryModel& model)
{
    QStringList list;
    for (int row = 0; row < model.rowCount(); ++row) {
        list.append(model.data(model.index(row), ClipboardHistoryModel::PreviewRole).toString());
    }
    return list;
}

QByteArray utf8(const char* s)
{
    return QByteArray(s);
}

} // namespace

class ClipboardHistoryModelTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void startsEmpty();
    void recordsTextSelection();
    void clearedSelectionKeepsHistory();
    void duplicateMovesToFront();
    void capEvictsOldest();
    void sensitiveSelectionIsDropped();
    void emptyDataIsIgnored();
    void prefersUtf8Text();
    void binaryPreviewIsPlaceholder();
    void removeAndClear();
    void twoQuickCopiesAreBothKept();
    void aSourceThatNeverFinishes();
    void theGraceBelongsToOneRead();
    void manyCopiesDoNotExtendTheGrace();
    void aSlotThatCopies();
    void aSlotThatCopiesBeforeTheEntry();
    void aSecretEndsTheWait();
    void aReadThatFails();
    void anotherSourceEndsTheRead();
    void historyChangedFiresOnMutations();
    void setEntriesTrimsWithoutResave();
    void roleNamesAndRolesMap();
    void previewTruncatesLongText();
    void dedupDistinguishesMimeType();
    void prefersImageFallback();
    void removeAtOutOfRangeIsNoOp();
    void setMaxEntriesBoundaries();
    void dataWithInvalidIndexIsEmpty();
    void modelContractUnderQAbstractItemModelTester();
    void rowsMovedReentrantClearDoesNotEmitInvalidDataChanged();
};

void ClipboardHistoryModelTest::startsEmpty()
{
    ClipboardHistoryModel model;
    QCOMPARE(model.rowCount(), 0);
}

void ClipboardHistoryModelTest::recordsTextSelection()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    QSignalSpy countSpy(&model, &ClipboardHistoryModel::countChanged);

    source.pushText(utf8("hello world"));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("hello world"));
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::MimeTypeRole).toString(),
             QStringLiteral("text/plain;charset=utf-8"));
    QCOMPARE(countSpy.count(), 1);

    source.pushText(utf8("second"));
    QCOMPARE(model.rowCount(), 2);
    // Most-recent first.
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("second"));
    QCOMPARE(model.data(model.index(1), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("hello world"));
}

void ClipboardHistoryModelTest::clearedSelectionKeepsHistory()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.pushText(utf8("kept"));
    QCOMPARE(model.rowCount(), 1);
    // A cleared clipboard does not erase the history.
    source.clearText();
    QCOMPARE(model.rowCount(), 1);
}

void ClipboardHistoryModelTest::duplicateMovesToFront()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.pushText(utf8("a"));
    source.pushText(utf8("b"));
    source.pushText(utf8("c"));
    QCOMPARE(model.rowCount(), 3); // c, b, a

    QSignalSpy countSpy(&model, &ClipboardHistoryModel::countChanged);
    source.pushText(utf8("a")); // re-copy an existing entry
    QCOMPARE(model.rowCount(), 3); // no new row: deduped
    QCOMPARE(countSpy.count(), 0); // count unchanged
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("a"));
    QCOMPARE(model.data(model.index(1), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("c"));
    QCOMPARE(model.data(model.index(2), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("b"));
}

void ClipboardHistoryModelTest::capEvictsOldest()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setMaxEntries(3);
    model.setSource(&source);

    source.pushText(utf8("1"));
    source.pushText(utf8("2"));
    source.pushText(utf8("3"));
    source.pushText(utf8("4")); // evicts "1"
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("4"));
    QCOMPARE(model.data(model.index(2), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("2"));

    // Lowering the cap evicts immediately.
    model.setMaxEntries(1);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("4"));
}

void ClipboardHistoryModelTest::sensitiveSelectionIsDropped()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // A password-manager hint marks the selection secret: never read, never kept.
    source.push({QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("x-kde-passwordManagerHint")},
                {{QStringLiteral("text/plain;charset=utf-8"), utf8("hunter2")}});
    QCOMPARE(model.rowCount(), 0);
}

void ClipboardHistoryModelTest::emptyDataIsIgnored()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // A selection whose read yields no bytes adds nothing.
    source.push({QStringLiteral("text/plain;charset=utf-8")},
                {{QStringLiteral("text/plain;charset=utf-8"), QByteArray()}});
    QCOMPARE(model.rowCount(), 0);
}

void ClipboardHistoryModelTest::prefersUtf8Text()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // Offered both an image and utf-8 text: text wins, and that is what is read.
    source.push({QStringLiteral("image/png"), QStringLiteral("text/plain;charset=utf-8")},
                {{QStringLiteral("text/plain;charset=utf-8"), utf8("pick me")},
                 {QStringLiteral("image/png"), utf8("PNGDATA")}});
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::MimeTypeRole).toString(),
             QStringLiteral("text/plain;charset=utf-8"));
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("pick me"));
}

void ClipboardHistoryModelTest::binaryPreviewIsPlaceholder()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.push({QStringLiteral("image/png")}, {{QStringLiteral("image/png"), utf8("12345")}});
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(),
             QStringLiteral("[image/png, 5 bytes]"));
    const int size = model.roleNames().key("size", -1);
    QVERIFY(size >= 0);
    QCOMPARE(model.data(model.index(0), size).toLongLong(), 5);
}

void ClipboardHistoryModelTest::removeAndClear()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.pushText(utf8("x"));
    source.pushText(utf8("y"));
    QCOMPARE(model.rowCount(), 2);

    model.removeAt(0); // remove "y"
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString(), QStringLiteral("x"));

    model.clear();
    QCOMPARE(model.rowCount(), 0);
}

void ClipboardHistoryModelTest::twoQuickCopiesAreBothKept()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("AAA")}});
    source.pushSelection({kText}, {{kText, utf8("BBB")}});
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(source.reads.size(), 1); // one read at a time
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList(QStringLiteral("AAA")));
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList({QStringLiteral("BBB"), QStringLiteral("AAA")}));
    QVERIFY(!source.answer());
    QVERIFY(source.canceled.isEmpty());
}

void ClipboardHistoryModelTest::aSourceThatNeverFinishes()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setReadGrace(std::chrono::milliseconds(1));
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("never")}});
    const quint64 stuck = source.lastId;
    // Nobody waits, so the read goes on.
    QTest::qWait(20);
    QCOMPARE(source.reads.size(), 1);
    QVERIFY(source.canceled.isEmpty());
    source.pushSelection({kText}, {{kText, utf8("skipped")}});
    source.pushSelection({kText}, {{kText, utf8("last")}});
    QTRY_COMPARE(source.canceled, QList<quint64>{stuck});
    QCOMPARE(source.reads.size(), 1);
    // An answer that comes after all does nothing.
    Q_EMIT source.readFinished(stuck, true, utf8("never"));
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList(QStringLiteral("last")));
    QVERIFY(source.reads.isEmpty());
}

void ClipboardHistoryModelTest::theGraceBelongsToOneRead()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setReadGrace(std::chrono::milliseconds(50));
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("a")}});
    source.pushSelection({kText}, {{kText, utf8("b")}});
    QVERIFY(source.answer());
    QCOMPARE(source.reads.size(), 1);
    // The time of the first read is over, and nothing waits for the second one.
    QTest::qWait(200);
    QVERIFY(source.canceled.isEmpty());
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList({QStringLiteral("b"), QStringLiteral("a")}));
}

void ClipboardHistoryModelTest::manyCopiesDoNotExtendTheGrace()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setReadGrace(std::chrono::milliseconds(100));
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("never")}});
    // Each copy comes before the time of the last one would be over.
    QElapsedTimer time;
    time.start();
    while (source.canceled.isEmpty() && time.elapsed() < 20000) {
        source.pushSelection({kText}, {{kText, utf8("next")}});
        QCoreApplication::processEvents();
    }
    QCOMPARE(source.canceled.size(), 1);
}

/// The write of the slot brings two more selections, so a read runs when it returns.
void ClipboardHistoryModelTest::aSlotThatCopies()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    connect(
        &model, &ClipboardHistoryModel::historyChanged, this,
        [&source] {
            source.pushSelection({kText, QStringLiteral("text/html")}, {{kText, utf8("BBB")}});
            source.pushSelection({kText}, {{kText, utf8("CCC")}});
        },
        Qt::SingleShotConnection);

    source.pushSelection({kText}, {{kText, utf8("AAA")}});
    QVERIFY(source.answer());
    QCOMPARE(source.reads.size(), 1);
    source.answerAll();
    QCOMPARE(previews(model), QStringList({QStringLiteral("CCC"), QStringLiteral("BBB"), QStringLiteral("AAA")}));
    QCOMPARE(source.lastId, quint64(3));
}

/// The entry keeps the type of its own selection, not the one of the next read.
void ClipboardHistoryModelTest::aSlotThatCopiesBeforeTheEntry()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    const QString image = QStringLiteral("image/png");
    connect(
        &model, &ClipboardHistoryModel::rowsAboutToBeInserted, this,
        [&source, image] {
            source.pushSelection({image}, {{image, utf8("PNG")}});
        },
        Qt::SingleShotConnection);

    source.pushSelection({kText}, {{kText, utf8("AAA")}});
    QVERIFY(source.answer());
    QCOMPARE(source.reads.size(), 1);
    QCOMPARE(model.index(0).data(ClipboardHistoryModel::MimeTypeRole).toString(), kText);
    QCOMPARE(model.index(0).data(ClipboardHistoryModel::OfferedTypesRole).toStringList(), QStringList(kText));
}

void ClipboardHistoryModelTest::aSecretEndsTheWait()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setReadGrace(std::chrono::milliseconds(1));
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("never")}});
    source.pushSelection({kText, QStringLiteral("x-kde-passwordManagerHint")}, {{kText, utf8("hunter2")}});
    QTRY_COMPARE(source.canceled.size(), 1);
    QVERIFY(source.reads.isEmpty());
    source.pushSelection({kText}, {{kText, utf8("next")}});
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList(QStringLiteral("next")));
}

void ClipboardHistoryModelTest::aReadThatFails()
{
    FakeClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("failed")}});
    source.pushSelection({kText}, {{kText, utf8("next")}});
    QVERIFY(source.answer(0, false));
    QCOMPARE(model.rowCount(), 0);
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList(QStringLiteral("next")));

    source.startsLeft = 0;
    source.pushSelection({kText}, {{kText, utf8("did not start")}});
    source.startsLeft = 1;
    source.pushSelection({kText}, {{kText, utf8("started")}});
    QVERIFY(source.answer());
    QCOMPARE(previews(model), QStringList({QStringLiteral("started"), QStringLiteral("next")}));
}

void ClipboardHistoryModelTest::anotherSourceEndsTheRead()
{
    FakeClipboardSource source;
    FakeClipboardSource other;
    ClipboardHistoryModel model;
    model.setReadGrace(std::chrono::milliseconds(0));
    model.setSource(&source);

    source.pushSelection({kText}, {{kText, utf8("old")}});
    source.pushSelection({kText}, {{kText, utf8("old, too")}}); // starts the grace time
    model.setSource(&other);
    QCOMPARE(source.canceled.size(), 1);
    other.pushSelection({kText}, {{kText, utf8("new")}});
    QCoreApplication::processEvents(); // the time of the old source ends nothing
    QVERIFY(other.canceled.isEmpty());
    QVERIFY(other.answer());
    QCOMPARE(previews(model), QStringList(QStringLiteral("new")));
}

void ClipboardHistoryModelTest::historyChangedFiresOnMutations()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    QSignalSpy historySpy(&model, &ClipboardHistoryModel::historyChanged);

    source.pushText(utf8("a")); // new capture
    QCOMPARE(historySpy.count(), 1);
    source.pushText(utf8("b")); // new capture
    QCOMPARE(historySpy.count(), 2);
    source.pushText(utf8("a")); // dedup move-to-front still changes persisted order
    QCOMPARE(historySpy.count(), 3);

    model.removeAt(0); // removal
    QCOMPARE(historySpy.count(), 4);
    model.clear(); // clear
    QCOMPARE(historySpy.count(), 5);
}

void ClipboardHistoryModelTest::setEntriesTrimsWithoutResave()
{
    ClipboardHistoryModel model;
    model.setMaxEntries(2);
    QSignalSpy historySpy(&model, &ClipboardHistoryModel::historyChanged);
    QSignalSpy countSpy(&model, &ClipboardHistoryModel::countChanged);

    QList<ClipboardEntry> seed;
    for (int i = 0; i < 5; ++i) {
        ClipboardEntry entry;
        entry.content = QByteArray::number(i);
        entry.mimeType = QStringLiteral("text/plain");
        entry.preview = QString::number(i);
        seed.append(entry);
    }
    model.setEntries(seed);

    QCOMPARE(model.rowCount(), 2); // trimmed to the cap
    QCOMPARE(countSpy.count(), 1); // count went 0 -> 2
    // A load seeds the model but must NOT look like a user mutation, or the host
    // would immediately re-save what it just read.
    QCOMPARE(historySpy.count(), 0);
}

void ClipboardHistoryModelTest::roleNamesAndRolesMap()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    source.push({QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("text/plain")},
                {{QStringLiteral("text/plain;charset=utf-8"), utf8("hi")}});
    QCOMPARE(model.rowCount(), 1);

    const QHash<int, QByteArray> roles = model.roleNames();
    QCOMPARE(roles.value(ClipboardHistoryModel::PreviewRole), QByteArrayLiteral("preview"));
    QCOMPARE(roles.value(ClipboardHistoryModel::MimeTypeRole), QByteArrayLiteral("mimeType"));
    QCOMPARE(roles.value(ClipboardHistoryModel::OfferedTypesRole), QByteArrayLiteral("offeredTypes"));
    QCOMPARE(roles.value(ClipboardHistoryModel::TimestampRole), QByteArrayLiteral("timestamp"));

    const QModelIndex idx = model.index(0);
    // DisplayRole aliases the preview so a plain view shows something readable.
    QCOMPARE(model.data(idx, Qt::DisplayRole), model.data(idx, ClipboardHistoryModel::PreviewRole));
    QCOMPARE(model.data(idx, ClipboardHistoryModel::OfferedTypesRole).toStringList(),
             (QStringList{QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("text/plain")}));
    QVERIFY(model.data(idx, ClipboardHistoryModel::TimestampRole).toDateTime().isValid());
}

void ClipboardHistoryModelTest::previewTruncatesLongText()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // Multi-line, whitespace-heavy, and longer than the 120-char preview cap.
    const QByteArray longText = QByteArray("line one\nline two\t") + QByteArray(200, 'x');
    source.pushText(longText);
    QCOMPARE(model.rowCount(), 1);

    const QString preview = model.data(model.index(0), ClipboardHistoryModel::PreviewRole).toString();
    QVERIFY(!preview.contains(QLatin1Char('\n'))); // collapsed to a single line
    QVERIFY(!preview.contains(QLatin1Char('\t')));
    QVERIFY(preview.endsWith(QStringLiteral("..."))); // truncated
    QCOMPARE(preview.size(), 123); // 120 chars + "..."
}

void ClipboardHistoryModelTest::dedupDistinguishesMimeType()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // Identical bytes under two different MIME types are distinct entries, not a
    // dedup: dedup keys on (content, mimeType).
    const QByteArray bytes = utf8("same bytes");
    source.push({QStringLiteral("text/plain;charset=utf-8")}, {{QStringLiteral("text/plain;charset=utf-8"), bytes}});
    source.push({QStringLiteral("image/png")}, {{QStringLiteral("image/png"), bytes}});
    QCOMPARE(model.rowCount(), 2);
}

void ClipboardHistoryModelTest::prefersImageFallback()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);

    // No text and no image/png: a non-png image type is chosen over an unknown
    // type, exercising the generic-image fallback tier of preferredMimeType.
    source.push({QStringLiteral("application/x-foo"), QStringLiteral("image/jpeg")},
                {{QStringLiteral("image/jpeg"), utf8("JPEGDATA")}, {QStringLiteral("application/x-foo"), utf8("FOO")}});
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), ClipboardHistoryModel::MimeTypeRole).toString(), QStringLiteral("image/jpeg"));
}

void ClipboardHistoryModelTest::removeAtOutOfRangeIsNoOp()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    source.pushText(utf8("only"));

    QSignalSpy countSpy(&model, &ClipboardHistoryModel::countChanged);
    QSignalSpy historySpy(&model, &ClipboardHistoryModel::historyChanged);
    model.removeAt(-1);
    model.removeAt(99);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(countSpy.count(), 0); // the guard must not emit
    QCOMPARE(historySpy.count(), 0); // nor trigger a re-save
}

void ClipboardHistoryModelTest::setMaxEntriesBoundaries()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    source.pushText(utf8("1"));
    source.pushText(utf8("2"));
    QCOMPARE(model.rowCount(), 2);

    QSignalSpy historySpy(&model, &ClipboardHistoryModel::historyChanged);
    QSignalSpy countSpy(&model, &ClipboardHistoryModel::countChanged);

    model.setMaxEntries(0); // a zero cap empties the model
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(historySpy.count(), 1); // eviction changes the persisted history
    QCOMPARE(countSpy.count(), 1);

    model.setMaxEntries(-5); // negative is clamped to zero: a no-op on an empty model
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(historySpy.count(), 1); // nothing evicted, no emit

    // Pushing under cap 0 leaves the model empty and emits neither signal.
    source.pushText(utf8("dropped"));
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(countSpy.count(), 1);
    QCOMPARE(historySpy.count(), 1);
}

void ClipboardHistoryModelTest::dataWithInvalidIndexIsEmpty()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    source.pushText(utf8("x"));

    QVERIFY(!model.data(QModelIndex(), ClipboardHistoryModel::PreviewRole).isValid());
    QVERIFY(!model.data(model.index(5), ClipboardHistoryModel::PreviewRole).isValid()); // row out of range
    QVERIFY(!model.data(model.index(0), Qt::UserRole + 999).isValid()); // unknown role
}

void ClipboardHistoryModelTest::modelContractUnderQAbstractItemModelTester()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    QAbstractItemModelTester tester(&model);
    model.setMaxEntries(4);
    model.setSource(&source);

    source.pushText(utf8("one"));
    source.pushText(utf8("two"));
    source.pushText(utf8("three"));
    source.pushText(utf8("four"));
    source.pushText(utf8("five")); // cap eviction
    source.pushText(utf8("two")); // dedup move from tail to row 0
    source.pushText(utf8("two")); // dedup already at row 0

    QSignalSpy removeSpy(&model, &QAbstractListModel::rowsRemoved);
    model.setMaxEntries(1); // single batch removal of rows [1..3]
    QCOMPARE(removeSpy.count(), 1);
    QCOMPARE(model.rowCount(), 1);

    model.clear();
    QCOMPARE(model.rowCount(), 0);
}

void ClipboardHistoryModelTest::rowsMovedReentrantClearDoesNotEmitInvalidDataChanged()
{
    ReadyClipboardSource source;
    ClipboardHistoryModel model;
    model.setSource(&source);
    source.pushText(utf8("a"));
    source.pushText(utf8("b"));

    QSignalSpy dataChangedSpy(&model, &QAbstractListModel::dataChanged);
    connect(&model, &QAbstractListModel::rowsMoved, &model, [&model]() {
        model.clear();
    });

    // Re-copying "a" moves row 1 to row 0. The slot clears the model during endMoveRows().
    source.pushText(utf8("a"));
    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(dataChangedSpy.count(), 0);
}

QTEST_GUILESS_MAIN(ClipboardHistoryModelTest)
#include "test_historymodel.moc"
