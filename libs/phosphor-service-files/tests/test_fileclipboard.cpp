// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Cut, copy and paste of files. The clipboard is an object of the test.

#include "replacetest.h"
#include "transfertest.h"

#include <PhosphorServiceFiles/ClipboardFiles.h>
#include <PhosphorServiceFiles/FileClipboard.h>

#include <QCoreApplication>
#include <QDir>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;
using namespace Qt::StringLiterals;

namespace ClipboardTest {

const FileTestGuard* s_guard = nullptr;

QVariantMap asMap(const ClipboardContents& contents)
{
    QVariantMap map;
    for (auto it = contents.cbegin(); it != contents.cend(); ++it) {
        map.insert(it.key(), *it);
    }
    return map;
}

/// The actions of a desktop with its clipboard.
struct Desk
{
    Session session;
    FileClipboard files;
    QVariantMap contents;
    quint64 number = 0;
    QList<bool> updates;
    /// False while the clipboard gives nothing back.
    bool gives = true;

    Desk()
    {
        files.setActions(&*session.actions);
        QObject::connect(&files, &FileClipboard::offered, &files, [this](const QVariantMap& offered, bool isUpdate) {
            updates.append(isUpdate);
            contents = offered;
            if (gives) {
                give();
            }
        });
    }
    void give()
    {
        ++number;
        files.setContents(number, {});
        files.setContents(number, contents);
    }
    /// Another program takes the clipboard.
    void take(const List& paths, bool isCut)
    {
        contents = asMap(writeClipboardFiles({paths, isCut}));
        give();
    }
    [[nodiscard]] bool cut(const List& names)
    {
        return files.cut(names, idsOf(names));
    }
    /// Pastes into a folder on the desktop.
    FilePaste into(const QByteArray& folder)
    {
        return files.pasteInto(folder, idOf(folder));
    }
    [[nodiscard]] FileActionResult wait(const FilePaste& paste) const
    {
        if (paste.id != 0) {
            return session.actions.wait(paste.id);
        }
        FileActionResult nothing;
        nothing.error = FileActionError::OtherError;
        return nothing;
    }
    /// The files that another program reads now.
    [[nodiscard]] List offered() const
    {
        ClipboardContents bytes;
        for (auto it = contents.cbegin(); it != contents.cend(); ++it) {
            bytes.insert(it.key(), it->toByteArray());
        }
        return readClipboardFiles(bytes).value_or(ClipboardFiles{}).paths;
    }
};

} // namespace ClipboardTest

using namespace ClipboardTest;

#define REFUSED(paste, expected) QCOMPARE(paste, (FilePaste{0, FilePasteError::expected}))

class FileClipboardTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Desk> m_desk;

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        m_desk = std::make_unique<Desk>();
    }
    void cleanup()
    {
        m_desk.reset();
        FileCalls::end();
        clear(from());
        clear(desktop());
    }

    void nothingToPaste()
    {
        QVERIFY(!m_desk->files.canPaste());
        REFUSED(m_desk->files.paste(), NoFiles);
        m_desk->contents = {{QStringLiteral("text/uri-list"), QByteArray("https://example.org/a")}};
        m_desk->give();
        QVERIFY(!m_desk->files.canPaste());
        REFUSED(m_desk->files.paste(), NotLocal);
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        QVERIFY(m_desk->files.canPaste());
        m_desk->files.setActions(nullptr);
        QVERIFY(!m_desk->files.canPaste());
        REFUSED(m_desk->files.paste(), NoFolder);
        QCOMPARE(content(from("a")), "a");
    }

    void aCopyOfAnotherProgram()
    {
        QVERIFY(put(from("a"), "a") && putFolder(from("b/in")));
        m_desk->take(pathsOf({"a", "b"}), false);
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QCOMPARE(names(from()), (List{"a", "b"}));
        // A copy works again. The name is taken, so there is a question.
        const FilePaste again = m_desk->files.paste();
        QVERIFY(!again.isMove);
        QCOMPARE(again.entries, pathsOf({"a", "b"}));
        QCOMPARE(m_desk->session.conflict(again.id).fileName, "a");
        m_desk->session->cancel(again.id);
        ENDS(m_desk->wait(again), Canceled);
    }

    void aCutOfAnotherProgram()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b"));
        m_desk->take(pathsOf({"a", "b"}), true);
        QVERIFY(m_desk->files.cutNames().isEmpty()); // these are not on the desktop
        const FilePaste paste = m_desk->files.paste();
        // No second move starts while this one runs, and also not after it.
        QVERIFY(!m_desk->files.canPaste());
        REFUSED(m_desk->files.paste(), CutIsUsed);
        ENDS(m_desk->wait(paste), NoError);
        QCOMPARE(names(desktop()), (List{"a", "b"}));
        QCOMPARE(names(from()), List{});
        REFUSED(m_desk->files.paste(), CutIsUsed);
        // The clipboard of the other program is not touched.
        QCOMPARE(m_desk->offered(), pathsOf({"a", "b"}));
    }

    // The same files again are a new cut. The same number is not.
    void aNewCutOfTheSameFiles()
    {
        QVERIFY(put(from("a"), "first"));
        m_desk->take({from("a")}, true);
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QVERIFY(put(from("a"), "second"));
        m_desk->files.setContents(m_desk->number, m_desk->contents);
        REFUSED(m_desk->files.paste(), CutIsUsed);
        QVERIFY(::unlink(at("a").constData()) == 0);
        m_desk->take({from("a")}, true);
        QVERIFY(m_desk->files.canPaste());
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(content(at("a")), "second");
    }

    // Only the files that stayed can go in the second paste.
    void aSecondPasteAfterAFailure()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && put(from("c"), "c"));
        m_desk->take(pathsOf({"a", "gone", "b", "c"}), true);
        FileCalls::setHook([](const Call& call) {
            return call.function == "renameat2" && call.from == "b" ? EACCES : 0;
        });
        const FileActionResult result = m_desk->wait(m_desk->files.paste());
        QCOMPARE(result.failures.size(), 2);
        FileCalls::reset();
        QCOMPARE(names(from()), List{"b"});
        QVERIFY(m_desk->files.canPaste());
        // Another program makes new files at the old paths. They are no part of the cut.
        QVERIFY(put(from("a"), "new") && put(from("gone"), "new"));
        const FileActionResult second = m_desk->wait(m_desk->files.paste());
        QCOMPARE(second.error, FileActionError::NoError);
        QCOMPARE(second.fileNames, List{"b"});
        QCOMPARE(names(from()), (List{"a", "gone"}));
        REFUSED(m_desk->files.paste(), CutIsUsed);
    }

    void aSecondPasteAfterAStop()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && put(from("c"), "c") && put(at("b"), "old"));
        m_desk->take(pathsOf({"a", "b", "c"}), true);
        const FilePaste paste = m_desk->files.paste();
        QCOMPARE(m_desk->session.conflict(paste.id).fileName, "b");
        m_desk->session->cancel(paste.id);
        ENDS(m_desk->wait(paste), Canceled);
        QCOMPARE(names(from()), (List{"b", "c"}));
        QVERIFY(put(from("a"), "new"));
        const FilePaste again = m_desk->files.paste();
        QVERIFY(again.isMove);
        QCOMPARE(again.entries, pathsOf({"b", "c"})); // "a" went in the first paste
        m_desk->session->answer(m_desk->session.conflict(again.id).question, FileConflictAnswer::Skip);
        const FileActionResult result = m_desk->wait(again);
        QCOMPARE(result.fileNames, List{"c"});
        QCOMPARE(result.skipped, List{from("b")});
        // The user skipped it here, so it can still go to another place.
        QVERIFY(m_desk->files.canPaste());
        QCOMPARE(names(from()), (List{"a", "b"}));
    }

    // The old file goes to the trash, and the cut is over.
    void aReplace()
    {
        QVERIFY(put(from("a"), "new") && put(at("a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        m_desk->session->answer(m_desk->session.conflict(paste.id).question, FileConflictAnswer::Replace);
        ENDS(m_desk->wait(paste), NoError);
        QCOMPARE(content(at("a")), "new");
        QCOMPARE(content(trashed("a")), "old");
        REFUSED(m_desk->files.paste(), CutIsUsed);
    }

    void aSecondPasteAfterAReplace_data()
    {
        QTest::addColumn<QByteArray>("why");
        QTest::addColumn<bool>("isAgain");
        QTest::newRow("no trash") << QByteArray("no trash") << true;
        QTest::newRow("old one in the trash") << QByteArray("old one in the trash") << true;
        // The error is ChangedSince, so the user must cut it again.
        QTest::newRow("old one gone") << QByteArray("old one gone") << false;
        QTest::newRow("other file in the trash") << QByteArray("other file in the trash") << false;
    }

    // The old file had the fault, and the cut one is still at its place.
    void aSecondPasteAfterAReplace()
    {
        QFETCH(const QByteArray, why);
        QFETCH(const bool, isAgain);
        QVERIFY(put(from("a"), "new") && put(at("a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        const quint64 question = m_desk->session.conflict(paste.id).question;
        QVERIFY(why != "no trash" || blockTrash());
        FileCalls::setHook([why](const Call& call) {
            if (ReplaceTest::takesTheOld(call) && why == "old one gone") {
                ::unlink(at("a").constData());
            } else if (ReplaceTest::takesTheOld(call) && why == "other file in the trash") {
                putAnother(at("a"), "precious");
            } else if (ReplaceTest::bringsBack(call)) {
                return EIO;
            }
            return ReplaceTest::givesTheName(call) && why == "old one in the trash" ? EIO : 0;
        });
        m_desk->session->answer(question, FileConflictAnswer::Replace);
        const FileActionResult result = m_desk->wait(paste);
        FileCalls::setHook({});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QCOMPARE(content(from("a")), "new");
        QCOMPARE(m_desk->files.canPaste(), isAgain);
        if (!isAgain) {
            QCOMPARE(result.failures[0].error, FileActionError::ChangedSince);
            return;
        }
        const FilePaste again = m_desk->files.paste();
        if (exists(at("a"))) {
            m_desk->session->answer(m_desk->session.conflict(again.id).question, FileConflictAnswer::KeepBoth);
        }
        ENDS(m_desk->wait(again), NoError);
        QCOMPARE(names(from()), List{});
    }

    // The cut file did not move, because a later one of the same cut is in the old folder.
    void aCutThatNeedsTheOldFolder()
    {
        QVERIFY(put(from("a"), "new") && putFolder(at("a")) && put(at("a/b"), "b"));
        m_desk->take({from("a"), at("a/b")}, true);
        const FilePaste paste = m_desk->files.paste();
        m_desk->session->answer(m_desk->session.conflict(paste.id).question, FileConflictAnswer::Replace);
        ENDS(m_desk->wait(paste), NeedsReplaced);
        QCOMPARE(content(from("a")), "new");
        QCOMPARE(content(at("b")), "b");
        // The other one is not in the old folder any more.
        const FilePaste again = m_desk->files.paste();
        m_desk->session->answer(m_desk->session.conflict(again.id).question, FileConflictAnswer::Replace);
        ENDS(m_desk->wait(again), NoError);
        QCOMPARE(content(at("a")), "new");
        REFUSED(m_desk->files.paste(), CutIsUsed);
    }

    // The move could not begin.
    void aSecondPasteAfterNoStart()
    {
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        m_desk->session->setFolder(QDir::homePath());
        const FileActionResult result = m_desk->wait(m_desk->files.paste());
        QCOMPARE(result.error, FileActionError::FolderUnusable);
        QVERIFY(m_desk->files.canPaste());
        QCOMPARE(content(from("a")), "a");
    }

    // To another disk, the copy got its name and the original stays. A second move would make a second copy.
    void aFileWithACompleteCopy()
    {
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        FileCalls::setDisks({{from(), 77}});
        FileCalls::setHook([](const Call& call) {
            const bool isRemoval = call.function == "renameat2" || call.function == "unlinkat";
            return isRemoval && call.folder == from() && content(at("a")) == "a" ? EACCES : 0;
        });
        const FileActionResult result = m_desk->wait(m_desk->files.paste());
        QCOMPARE(result.error, FileActionError::SourceKept);
        QCOMPARE(content(from("a")), "a");
        QCOMPARE(content(at("a")), "a");
        REFUSED(m_desk->files.paste(), CutIsUsed);
    }

    // The copy is complete, but the disk gives it no name, and the original changed.
    void aFileWithAHiddenCopy()
    {
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        FileCalls::setDisks({{from(), 77}});
        FileCalls::setHook([](const Call& call) {
            if (call.function != "renameat2" || call.folder != desktop() || call.to != "a") {
                return 0;
            }
            put(from("a"), "changed");
            return EIO;
        });
        const FileActionResult result = m_desk->wait(m_desk->files.paste());
        FileCalls::setHook({});
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures[0].outcome, FileOutcome::Unchanged);
        QVERIFY(result.failures[0].hasHiddenCopy);
        QCOMPARE(content(from("a")), "changed");
        REFUSED(m_desk->files.paste(), CutIsUsed);
    }

    // The clipboard changes while the paste runs. Its end tells nothing about the new content.
    void anotherContentDuringThePaste()
    {
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && put(at("a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        const quint64 question = m_desk->session.conflict(paste.id).question;
        QVERIFY(question != 0);
        m_desk->take({from("b")}, false);
        QVERIFY(m_desk->files.canPaste());
        m_desk->session->answer(question, FileConflictAnswer::KeepBoth);
        ENDS(m_desk->wait(paste), NoError);
        QVERIFY(m_desk->files.canPaste());
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(names(from()), List{"b"});
    }

    void aCutOfTheDesktop()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && putFolder(at("folder")));
        QVERIFY(m_desk->cut({"a", "b"}));
        QCOMPARE(m_desk->files.cutNames(), (List{"a", "b"}));
        QCOMPARE(m_desk->files.cutIds(), idsOf({"a", "b"}));
        QCOMPARE(m_desk->offered(), (List{at("a"), at("b")}));
        QCOMPARE(names(desktop()), (List{"a", "b", "folder"}));
        QVERIFY(m_desk->files.canPaste());
        const FilePaste paste = m_desk->into("folder");
        QVERIFY(m_desk->files.cutNames().isEmpty() && !m_desk->files.canPaste());
        ENDS(m_desk->wait(paste), NoError);
        QCOMPARE(names(at("folder")), (List{"a", "b"}));
        // Other programs do not see the old paths any more.
        QVERIFY(m_desk->contents.isEmpty());
        REFUSED(m_desk->into("folder"), NoFiles);
    }

    // Another file has the name now, and the user did not cut that one.
    void aCutFileThatIsReplaced()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && putFolder(at("folder")));
        QVERIFY(m_desk->cut({"a", "b"}));
        QVERIFY(putAnother(at("a"), "precious"));
        const FileActionResult result = m_desk->wait(m_desk->into("folder"));
        QCOMPARE(result.error, FileActionError::ChangedSince);
        QCOMPARE(result.fileNames, List{"b"});
        QCOMPARE(content(at("a")), "precious");
        // The same try can never work, so the cut is over.
        QVERIFY(!m_desk->files.canPaste() && m_desk->contents.isEmpty());
    }

    void whatStaysOfACutOfTheDesktop()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && putFolder(at("folder")) && put(at("folder/b"), "old"));
        QVERIFY(m_desk->cut({"a", "b"}));
        const QString id = idOf("b");
        const FilePaste paste = m_desk->into("folder");
        m_desk->session->answer(m_desk->session.conflict(paste.id).question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(paste), NoError);
        QCOMPARE(m_desk->files.cutNames(), List{"b"});
        QCOMPARE(m_desk->files.cutIds(), QStringList{id});
        QCOMPARE(m_desk->offered(), List{at("b")});
        QVERIFY(m_desk->files.canPaste());
    }

    void aCutIntoItsOwnFolder()
    {
        QVERIFY(put(at("a"), "a"));
        QVERIFY(m_desk->cut({"a"}));
        REFUSED(m_desk->files.paste(), NoError); // nothing to do
        QVERIFY(m_desk->files.cutNames().isEmpty() && !m_desk->files.canPaste() && m_desk->contents.isEmpty());
        QCOMPARE(content(at("a")), "a");
    }

    void aCopyOfTheDesktop()
    {
        QVERIFY(put(at("a.txt"), "a") && putFolder(at("folder")));
        QVERIFY(m_desk->files.copy({"a.txt"}));
        QVERIFY(m_desk->files.cutNames().isEmpty());
        ENDS(m_desk->wait(m_desk->into("folder")), NoError);
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(names(desktop()), (List{"a 2.txt", "a.txt", "folder"}));
        QCOMPARE(names(at("folder")), List{"a.txt"});
        QVERIFY(m_desk->files.canPaste());
    }

    void otherFilesIntoAFolder_data()
    {
        QTest::addColumn<bool>("isCut");
        QTest::newRow("cut") << true;
        QTest::newRow("copy") << false;
    }
    void otherFilesIntoAFolder()
    {
        QFETCH(const bool, isCut);
        QVERIFY(put(from("a"), "a") && put(from("b"), "b") && putFolder(at("folder")) && put(at("folder/b"), "old"));
        m_desk->take({from("a"), from("b")}, isCut);
        REFUSED(m_desk->files.pasteInto({}, idOf("folder")), NoFolder);
        const FilePaste paste = m_desk->into("folder");
        QCOMPARE(m_desk->files.canPaste(), !isCut);
        m_desk->session->answer(m_desk->session.conflict(paste.id).question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(paste), NoError);
        QCOMPARE(names(at("folder")), (List{"a", "b"}));
        QCOMPARE(content(at("folder/b")), "old");
        QCOMPARE(names(from()), isCut ? List{"b"} : (List{"a", "b"}));
        QVERIFY(m_desk->files.canPaste()); // for a cut, only the one that stayed
    }

    // Another program replaces the file of its cut while the question waits.
    void anotherFileOfACutIntoAFolder()
    {
        QVERIFY(put(from("a"), "a") && putFolder(at("folder")) && put(at("folder/a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->into("folder");
        const quint64 question = m_desk->session.conflict(paste.id).question;
        QVERIFY(question != 0 && putAnother(from("a"), "precious"));
        m_desk->session->answer(question, FileConflictAnswer::KeepBoth);
        ENDS(m_desk->wait(paste), ChangedSince);
        QCOMPARE(content(from("a")), "precious");
        QCOMPARE(names(at("folder")), List{"a"});
    }

    void anotherFolderAtTheName_data()
    {
        QTest::addColumn<bool>("isOwn");
        QTest::addColumn<bool>("isCut");
        QTest::newRow("own cut") << true << true;
        QTest::newRow("own copy") << true << false;
        QTest::newRow("cut of another program") << false << true;
        QTest::newRow("copy of another program") << false << false;
    }
    // Nothing moved, so the same files can be pasted again.
    void anotherFolderAtTheName()
    {
        QFETCH(const bool, isOwn);
        QFETCH(const bool, isCut);
        const QByteArray file = isOwn ? at("a") : from("a");
        QVERIFY(put(file, "a") && putFolder(at("folder")));
        const QString old = idOf("folder");
        QVERIFY(::rename(at("folder").constData(), at("moved").constData()) == 0 && putFolder(at("folder")));
        if (isOwn) {
            QVERIFY(isCut ? m_desk->cut({"a"}) : m_desk->files.copy({"a"}));
        } else {
            m_desk->take({file}, isCut);
        }
        ENDS(m_desk->wait(m_desk->files.pasteInto("folder", old)), ChangedSince);
        QVERIFY(names(at("folder")).isEmpty() && names(at("moved")).isEmpty());
        QCOMPARE(content(file), "a");
        QVERIFY(m_desk->files.canPaste());
        ENDS(m_desk->wait(m_desk->into("folder")), NoError);
        QCOMPARE(names(at("folder")), List{"a"});
    }

    void aFolderIntoItself_data()
    {
        anotherFolderAtTheName_data();
    }
    // Through a link, so no path shows it.
    void aFolderIntoItself()
    {
        QFETCH(const bool, isOwn);
        QFETCH(const bool, isCut);
        QVERIFY(putFolder(at("top/in")) && putLink(at("link"), at("top/in")) && putLink(from("desk"), desktop()));
        if (isOwn) {
            QVERIFY(isCut ? m_desk->cut({"top"}) : m_desk->files.copy({"top"}));
        } else {
            m_desk->take({from("desk/top")}, isCut);
        }
        ENDS(m_desk->wait(m_desk->into("link")), IntoItself);
        QCOMPARE(names(at("top")), List{"in"});
        QCOMPARE(names(at("top/in")), List{});
        QVERIFY(m_desk->files.canPaste());
    }

    // The user cuts here while the paste of another cut still runs, and the clipboard is slow.
    void anOwnCutDuringAnotherPaste()
    {
        QVERIFY(put(from("a"), "a") && put(at("a"), "old") && put(at("b"), "b"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        const quint64 question = m_desk->session.conflict(paste.id).question;
        m_desk->gives = false;
        QVERIFY(m_desk->cut({"b"}));
        m_desk->session->answer(question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(paste), NoError);
        REFUSED(m_desk->files.paste(), NoFiles);
        m_desk->give();
        QCOMPARE(m_desk->files.cutNames(), List{"b"});
        QCOMPARE(content(from("a")), "a");
    }

    // A history of the clipboard gives the same bytes again. That is no new cut.
    void anOwnCutThatComesBack()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && putFolder(at("folder")) && put(at("folder/a"), "old"));
        QVERIFY(m_desk->cut({"a", "b"}));
        const QVariantMap cut = m_desk->contents;
        const FilePaste paste = m_desk->into("folder");
        const quint64 question = m_desk->session.conflict(paste.id).question;
        m_desk->give();
        REFUSED(m_desk->into("folder"), CutIsUsed);
        QVERIFY(m_desk->files.cutNames().isEmpty());
        m_desk->contents = {};
        m_desk->give(); // a text
        m_desk->session->answer(question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(paste), NoError);
        QVERIFY(m_desk->contents.isEmpty()); // the text stays
        m_desk->contents = cut;
        m_desk->give();
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
        QCOMPARE(m_desk->offered(), List{at("a")});
        m_desk->contents = cut;
        m_desk->give();
        REFUSED(m_desk->into("folder"), NoFiles);
    }

    void aContentThatCameTooLate()
    {
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        const quint64 old = m_desk->number;
        const QVariantMap cut = std::exchange(m_desk->contents, {});
        m_desk->give(); // a text
        m_desk->files.setContents(old, cut);
        REFUSED(m_desk->files.paste(), NoFiles);
        QCOMPARE(content(from("a")), "a");
    }

    void aCopyWithAnotherFolderBeforeItIsThere()
    {
        QVERIFY(put(at("a"), "a"));
        m_desk->gives = false;
        QVERIFY(m_desk->files.copy({"a"}));
        m_desk->session->setFolder(QFile::decodeName(from()));
        m_desk->give();
        QVERIFY(m_desk->files.canPaste());
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(content(from("a")), "a");
        QCOMPARE(content(at("a")), "a");
    }

    // The cut changes before the clipboard has it.
    void aCutThatChangesOnItsWay_data()
    {
        QTest::addColumn<bool>("changesFolder");
        QTest::addColumn<QByteArrayList>("left");
        QTest::newRow("a new name") << false << List{"b"};
        QTest::newRow("another folder") << true << List{};
    }
    void aCutThatChangesOnItsWay()
    {
        QFETCH(const bool, changesFolder);
        QFETCH(const QByteArrayList, left);
        QVERIFY(put(at("a"), "a") && put(at("b"), "b"));
        m_desk->gives = false;
        QVERIFY(m_desk->cut({"a", "b"}));
        if (changesFolder) {
            m_desk->session->setFolder(QFile::decodeName(from()));
        } else {
            ENDS(m_desk->session.actions.wait((*m_desk->session.actions).rename("a", idOf("a"), QStringLiteral("x"))),
                 NoError);
        }
        m_desk->gives = true;
        m_desk->give();
        QCOMPARE(m_desk->files.cutNames(), left);
        QCOMPARE(m_desk->offered(), left.isEmpty() ? List{} : List{at("b")});
    }

    // Another program cuts the same files. That is its own cut, and it has no ids.
    void theSameFilesOfAnotherProgram()
    {
        QVERIFY(put(at("a"), "a") && putFolder(at("folder")));
        QVERIFY(m_desk->cut({"a"}));
        m_desk->take({at("a")}, true);
        QVERIFY(m_desk->files.canPaste());
        QVERIFY(m_desk->files.cutNames().isEmpty());
        ENDS(m_desk->wait(m_desk->into("folder")), NoError);
        QCOMPARE(names(at("folder")), List{"a"});
    }

    // The view cut the file before it saw that the file went to the trash.
    void theUndoOfTheTrashKeepsTheCut()
    {
        QVERIFY(put(at("a"), "a"));
        const QString id = idOf("a");
        FileActions& actions = *m_desk->session.actions;
        ENDS(m_desk->session.actions.wait(actions.moveToTrash({"a"}, {id})), NoError);
        QVERIFY(m_desk->files.cut({"a"}, {id}));
        ENDS(m_desk->session.actions.wait(actions.undo()), NoError);
        QCOMPARE(content(at("a")), "a");
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
    }

    // Another program gives the token of this object with files of its own.
    void aTokenWithOtherFiles()
    {
        QVERIFY(put(at("a"), "a") && put(from("b"), "b") && putFolder(at("folder")));
        QVERIFY(m_desk->cut({"a"}));
        const QVariantMap others = asMap(writeClipboardFiles({{from("b")}, true}));
        for (auto it = others.cbegin(); it != others.cend(); ++it) {
            m_desk->contents.insert(it.key(), *it);
        }
        m_desk->give();
        QVERIFY(m_desk->files.cutNames().isEmpty());
        REFUSED(m_desk->files.paste(), NoFiles);
        QCOMPARE(content(from("b")), "b");

        QVERIFY(m_desk->files.copy({"a"}));
        const QVariantMap lies = asMap(writeClipboardFiles({{at("a")}, true}));
        for (auto it = lies.cbegin(); it != lies.cend(); ++it) {
            m_desk->contents.insert(it.key(), *it);
        }
        m_desk->give();
        QVERIFY(!m_desk->files.canPaste());
        QCOMPARE(content(at("a")), "a");
    }

    // The view hears of the end of the paste, and starts the next one from there.
    void aPasteFromTheSignal()
    {
        QVERIFY(put(from("a"), "a"));
        m_desk->take({from("a")}, true);
        int starts = 0;
        const auto again = connect(&m_desk->files, &FileClipboard::changed, this, [this, &starts] {
            starts += m_desk->files.paste().id != 0 ? 1 : 0;
        });
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(starts, 0);
        disconnect(again);
        QCOMPARE(names(desktop()), List{"a"});
    }

    // The files are there already, so the move skips them, and the cut stays.
    void aLinkToTheOwnFolder()
    {
        QVERIFY(put(at("a"), "a") && putLink(at("link"), desktop()));
        QVERIFY(m_desk->cut({"a"}));
        const FileActionResult result = m_desk->wait(m_desk->into("link"));
        ENDS(result, NoError);
        QCOMPARE(result.skipped, List{"a"});
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
        QCOMPARE(content(at("a")), "a");
    }

    // The files go on moving, and their content stays used.
    void otherActionsDuringThePaste()
    {
        QVERIFY(put(from("a"), "a") && put(at("a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        const quint64 question = m_desk->session.conflict(paste.id).question;
        FileActions others;
        others.setFolder(QFile::decodeName(desktop()));
        m_desk->files.setActions(&others);
        REFUSED(m_desk->files.paste(), CutIsUsed);
        m_desk->session->answer(question, FileConflictAnswer::KeepBoth);
        ENDS(m_desk->wait(paste), NoError);
        REFUSED(m_desk->files.paste(), CutIsUsed);
        m_desk->files.setActions(&*m_desk->session.actions);
    }

    void changesDuringAnOwnPaste_data()
    {
        QTest::addColumn<QString>("change");
        QTest::addColumn<QByteArrayList>("left");
        QTest::addColumn<QByteArrayList>("there");
        QTest::addColumn<FileActionError>("error");
        QTest::newRow("rename") << u"rename"_s << List{"b"} << List{"a", "b"} << FileActionError::SourceMissing;
        QTest::newRow("trash") << u"trash"_s << List{"b"} << List{"a", "b"} << FileActionError::SourceMissing;
        QTest::newRow("rename and cancel")
            << u"rename, cancel"_s << List{"b"} << List{"a", "b"} << FileActionError::Canceled;
        QTest::newRow("cancel") << u"cancel"_s << List{"b", "c"} << List{"a", "b"} << FileActionError::Canceled;
        QTest::newRow("folder") << u"folder"_s << List{} << List{"a", "b", "c"} << FileActionError::NoError;
    }
    void changesDuringAnOwnPaste()
    {
        QFETCH(const QString, change);
        QFETCH(const QByteArrayList, left);
        QFETCH(const QByteArrayList, there);
        QFETCH(const FileActionError, error);
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && put(at("c"), "c") && putFolder(at("folder"))
                && put(at("folder/b"), "old"));
        QVERIFY(m_desk->cut({"a", "b", "c"}));
        const QStringList ids = idsOf(left);
        const FilePaste paste = m_desk->into("folder");
        const quint64 question = m_desk->session.conflict(paste.id).question;
        QVERIFY(question != 0);
        if (change == u"cancel") {
            m_desk->session->cancel(paste.id);
        } else {
            if (change == u"folder") {
                m_desk->session->setFolder(QFile::decodeName(from()));
                QVERIFY(m_desk->contents.isEmpty());
            } else {
                const quint64 id = change == u"trash" ? m_desk->session->moveToTrash({"c"}, {idOf("c")})
                                                      : m_desk->session->rename("c", idOf("c"), QStringLiteral("x"));
                ENDS(m_desk->session.actions.wait(id), NoError);
            }
            if (change == u"rename, cancel") {
                m_desk->session->cancel(paste.id);
            } else {
                m_desk->session->answer(question, FileConflictAnswer::Skip);
            }
        }
        // Not before the end: the move still needs the content.
        QCOMPARE(m_desk->updates.size(), change == u"folder" ? 2 : 1);
        QCOMPARE(m_desk->wait(paste).error, error);
        QCOMPARE(m_desk->updates, (QList<bool>{false, true}));
        QCOMPARE(m_desk->files.cutNames(), left);
        QCOMPARE(m_desk->files.cutIds(), ids);
        QCOMPARE(names(at("folder")), there);
    }

    void whatCannotBeOffered()
    {
        QVERIFY(put(at("a"), "a"));
        QVERIFY(!m_desk->files.cut({"a"}, {}));
        for (const List& wrong : {List{}, List{"a", "a"}, List{"../a"}, List{".."}, List{""}, List{"a", "x/y"}}) {
            QVERIFY(!m_desk->files.copy(wrong));
            QVERIFY(!m_desk->files.cut(wrong, QStringList(wrong.size(), idOf("a"))));
        }
        QCOMPARE(m_desk->number, 0U);
        m_desk->files.setActions(nullptr);
        QVERIFY(!m_desk->files.copy({"a"}));
    }

    // Until the clipboard has the new content, nothing can be pasted. The files of an old one never move with only
    // their paths.
    void anOldContentThatComesLate()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && put(from("c"), "c"));
        m_desk->take({from("c")}, true);
        m_desk->gives = false;
        QVERIFY(m_desk->cut({"a"}));
        const QVariantMap first = m_desk->contents;
        QVERIFY(!m_desk->files.canPaste() && m_desk->files.cutNames().isEmpty());
        REFUSED(m_desk->files.paste(), NoFiles);
        QVERIFY(m_desk->cut({"b"}));
        const QVariantMap second = std::exchange(m_desk->contents, first);
        m_desk->give();
        QVERIFY(!m_desk->files.canPaste() && m_desk->files.cutNames().isEmpty());
        REFUSED(m_desk->files.paste(), NoFiles);
        m_desk->contents = second;
        m_desk->give();
        QCOMPARE(m_desk->files.cutNames(), List{"b"});
    }

    // The bytes of the content before the cut come after it, with their right number.
    void bytesThatComeAfterTheCut()
    {
        QVERIFY(put(at("a"), "a") && put(from("c"), "c"));
        m_desk->gives = false;
        m_desk->files.setContents(7, {});
        QVERIFY(m_desk->cut({"a"}));
        const QVariantMap cut = m_desk->contents;
        m_desk->files.setContents(7, asMap(writeClipboardFiles({{from("c")}, true})));
        REFUSED(m_desk->files.paste(), NoFiles);
        QCOMPARE(content(from("c")), "c");
        m_desk->files.setContents(8, cut);
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
    }

    // Two pastes run. The end of the first one must not be lost.
    void anotherPasteDuringAnOwnOne()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && putFolder(at("folder")) && put(at("folder/a"), "old")
                && put(from("c"), "c"));
        QVERIFY(m_desk->cut({"a", "b"}));
        const QVariantMap cut = m_desk->contents;
        const FilePaste first = m_desk->into("folder");
        const quint64 question = m_desk->session.conflict(first.id).question;
        QVERIFY(question != 0);
        m_desk->take({from("c")}, true);
        const FilePaste second = m_desk->files.paste();
        QVERIFY(second.id != 0);
        m_desk->session->answer(question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(first), NoError);
        ENDS(m_desk->wait(second), NoError);
        REFUSED(m_desk->files.paste(), CutIsUsed);
        QCOMPARE(content(at("c")), "c");
        m_desk->contents = cut;
        m_desk->give();
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
        QCOMPARE(m_desk->offered(), List{at("a")});
    }

    // The actions go away during the paste. Its files can have moved, so the cut stays used.
    void noActionsDuringThePaste_data()
    {
        QTest::addColumn<bool>("isOwn");
        QTest::addColumn<bool>("isDestroyed");
        QTest::newRow("own, destroyed") << true << true;
        QTest::newRow("own, other actions") << true << false;
        QTest::newRow("of another program, destroyed") << false << true;
        QTest::newRow("of another program, other actions") << false << false;
    }
    void noActionsDuringThePaste()
    {
        QFETCH(const bool, isOwn);
        QFETCH(const bool, isDestroyed);
        QVERIFY(put(at("a"), "a") && putFolder(at("folder")) && put(at("folder/a"), "old") && put(from("a"), "a"));
        auto actions = std::make_unique<FileActions>();
        actions->setFolder(QFile::decodeName(desktop()));
        m_desk->files.setActions(actions.get());
        QSignalSpy questions(actions.get(), &FileActions::conflict);
        QSignalSpy ends(actions.get(), &FileActions::finished);
        if (isOwn) {
            QVERIFY(m_desk->cut({"a"}));
        } else {
            m_desk->take({from("a")}, true);
        }
        const FilePaste paste = m_desk->into("folder");
        QVERIFY(paste.id != 0);
        QTRY_COMPARE_WITH_TIMEOUT(questions.size(), 1, kTimeoutMs);
        FileActions others;
        others.setFolder(QFile::decodeName(desktop()));
        if (isDestroyed) {
            actions.reset();
            QVERIFY(!m_desk->files.canPaste());
        } else {
            m_desk->files.setActions(&others);
            REFUSED(m_desk->into("folder"), CutIsUsed);
            const auto question = questions.constFirst().constFirst().value<FileConflict>().question;
            actions->answer(question, FileConflictAnswer::Skip);
            QTRY_COMPARE_WITH_TIMEOUT(ends.size(), 1, kTimeoutMs);
        }
        m_desk->files.setActions(&others);
        QVERIFY(m_desk->files.cutNames().isEmpty() && !m_desk->files.canPaste());
        QCOMPARE(content(at("a")), "a");
        QCOMPARE(content(from("a")), "a");
        m_desk->files.setActions(&*m_desk->session.actions);
    }

    // A binding takes the actions away for a moment, and the paste goes on.
    void theSameActionsAgainDuringThePaste()
    {
        QVERIFY(put(from("a"), "a") && put(at("a"), "old"));
        m_desk->take({from("a")}, true);
        const FilePaste paste = m_desk->files.paste();
        const quint64 question = m_desk->session.conflict(paste.id).question;
        m_desk->files.setActions(nullptr);
        m_desk->files.setActions(&*m_desk->session.actions);
        REFUSED(m_desk->files.paste(), CutIsUsed);
        m_desk->session->answer(question, FileConflictAnswer::Skip);
        ENDS(m_desk->wait(paste), NoError);
        QVERIFY(m_desk->files.canPaste());
    }

    void aHardLinkOfACutFile_data()
    {
        QTest::addColumn<bool>("isOne");
        QTest::newRow("rename") << true;
        QTest::newRow("renameAll") << false;
    }
    void aHardLinkOfACutFile()
    {
        QFETCH(const bool, isOne);
        QVERIFY(put(at("a"), "a") && ::link(at("a").constData(), at("b").constData()) == 0);
        QVERIFY(m_desk->cut({"a", "b"}));
        FileActions& actions = *m_desk->session.actions;
        ENDS(m_desk->session.actions.wait(actions.rename("b", idOf("b"), QStringLiteral("b"))), NoError);
        QCOMPARE(m_desk->files.cutNames(), (List{"a", "b"}));
        ENDS(m_desk->session.actions.wait(isOne ? actions.rename("b", idOf("b"), QStringLiteral("x"))
                                                : actions.renameAll({"b"}, {idOf("b")}, QStringLiteral("x"))),
             NoError);
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
        // The undo gives a name that nobody cut its old name back.
        const FileActionResult undone = m_desk->session.actions.wait(actions.undo());
        QCOMPARE(undone.oldNames, List{isOne ? "x" : "x 1"});
        QCOMPARE(m_desk->files.cutNames(), List{"a"});
    }

    // The clipboard has something else. A change of the files of an old cut does not touch it.
    void theContentOfAnotherProgramStays_data()
    {
        QTest::addColumn<QVariantMap>("others");
        QTest::newRow("files") << asMap(writeClipboardFiles({{from("c")}, true}));
        QTest::newRow("a text") << QVariantMap{};
    }
    void theContentOfAnotherProgramStays()
    {
        QFETCH(const QVariantMap, others);
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && put(from("c"), "c"));
        QVERIFY(m_desk->cut({"a", "b"}));
        m_desk->contents = others;
        m_desk->give();
        QVERIFY(m_desk->files.cutNames().isEmpty());
        int offers = 0;
        const auto counter = connect(&m_desk->files, &FileClipboard::offered, this, [&offers] {
            ++offers;
        });
        ENDS(m_desk->session.actions.wait((*m_desk->session.actions).rename("a", idOf("a"), QStringLiteral("x"))),
             NoError);
        ENDS(m_desk->session.actions.wait(m_desk->session->moveToTrash({"b"}, {idOf("b")})), NoError);
        m_desk->session->setFolder(QFile::decodeName(from()));
        m_desk->files.setActions(nullptr);
        QCOMPARE(offers, 0);
        disconnect(counter);
    }

    void aCutFileWithANewName()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b") && put(at("c"), "c"));
        QVERIFY(m_desk->cut({"a", "b", "c"}));
        // The same name again is no change.
        ENDS(m_desk->session.actions.wait((*m_desk->session.actions).rename("a", idOf("a"), QStringLiteral("a"))),
             NoError);
        QCOMPARE(m_desk->files.cutNames(), (List{"a", "b", "c"}));
        ENDS(m_desk->session.actions.wait((*m_desk->session.actions).rename("a", idOf("a"), QStringLiteral("x"))),
             NoError);
        QCOMPARE(m_desk->files.cutNames(), (List{"b", "c"}));
        QCOMPARE(m_desk->offered(), (List{at("b"), at("c")}));
        ENDS(m_desk->session.actions.wait(m_desk->session->moveToTrash({"b"}, {idOf("b")})), NoError);
        QCOMPARE(m_desk->files.cutNames(), List{"c"});
        ENDS(m_desk->session.actions.wait(
                 m_desk->session->renameAll({"c", "x"}, idsOf({"c", "x"}), QStringLiteral("Trip"))),
             NoError);
        QVERIFY(m_desk->files.cutNames().isEmpty() && m_desk->contents.isEmpty());
    }

    void anotherFolder()
    {
        QVERIFY(put(at("a"), "a") && put(from("a"), "other"));
        QVERIFY(m_desk->cut({"a"}));
        m_desk->session->setFolder(QFile::decodeName(from()));
        QVERIFY(m_desk->files.cutNames().isEmpty() && !m_desk->files.canPaste() && m_desk->contents.isEmpty());
        // A copy has all that it needs in its paths.
        QVERIFY(m_desk->files.copy({"a"}));
        m_desk->session->setFolder(QFile::decodeName(desktop()));
        QVERIFY(m_desk->files.canPaste());
        ENDS(m_desk->session.actions.wait(m_desk->session->moveToTrash({"a"}, {idOf("a")})), NoError);
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(content(at("a")), "other");
    }

    // An app link from outside arrives as a file that nobody allowed. A paste starts nothing.
    void anAppLinkIsOnlyAFile()
    {
        const QByteArray link = "[Desktop Entry]\nType=Application\nName=x\nExec=touch " + from("started") + "\n";
        QVERIFY(put(from("x.desktop"), link) && ::chmod(from("x.desktop").constData(), 0755) == 0);
        m_desk->take({from("x.desktop")}, true);
        ENDS(m_desk->wait(m_desk->files.paste()), NoError);
        QCOMPARE(content(at("x.desktop")), link);
        QCOMPARE(names(from()), List{});
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    FileClipboardTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileclipboard.moc"
