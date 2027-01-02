// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// TemplateList, and FileActions::makeFromTemplate(): a new file with the content of a template.

#include "transfertest.h"

#include <PhosphorServiceFiles/FileName.h>
#include <PhosphorServiceFiles/TemplateList.h>

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QScopeGuard>

#include <sys/xattr.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

QByteArray home(const QByteArray& name)
{
    return QFile::encodeName(s_guard->home()) + '/' + name;
}

/// The path of an entry in the folder of the templates.
QByteArray in(const QByteArray& name)
{
    return home("Templates/" + name);
}

/// Another program sets the folder of the templates.
void setTemplates(const QByteArray& value)
{
    const QString path = s_guard->home() + QLatin1String("/.config/user-dirs.dirs");
    s_guard->check(path);
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("XDG_DESKTOP_DIR=\"$HOME/Desktop\"\nXDG_TEMPLATES_DIR=\"" + value + "\"\n");
}

bool isPart(const QByteArray& path)
{
    return path.startsWith(QByteArray(desktop() + "/.phosphor-"));
}

/// The disk cannot share blocks, so each part of the content is a call of its own.
int sharesNothing(const Call& call)
{
    return call.function == "ioctl" || call.function == "copy_file_range" ? EOPNOTSUPP : 0;
}

/// An access list as the kernel stores it: user::rwx, user:1:rwx, group::r-x, mask::rwx, other::r-x.
QByteArray accessList()
{
    struct Entry
    {
        quint16 tag;
        quint16 rights;
        quint32 id;
    };
    constexpr quint32 none = 0xffffffff;
    QByteArray list;
    QDataStream stream(&list, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint32(2);
    for (const Entry& entry :
         {Entry{0x01, 7, none}, Entry{0x02, 7, 1}, Entry{0x04, 5, none}, Entry{0x10, 7, none}, Entry{0x20, 5, none}}) {
        stream << entry.tag << entry.rights << entry.id;
    }
    return list;
}

/// The list has what the last request found.
void waitForTheScan()
{
    FileCalls::waitUntilThreadWaits("template-folder");
    QCoreApplication::processEvents();
}

} // namespace

class TemplatesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    quint64 start(const QByteArray& name)
    {
        return (*m_actions)->makeFromTemplate(in(name), FileCalls::idAt(in(name)));
    }
    FileActionResult make(const QByteArray& name)
    {
        return m_actions->actions.wait(start(name));
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(home("Templates"));
        clear(home("Other"));
        s_guard->resetDesktop();
        setTemplates("$HOME/Templates");
        QVERIFY(putFolder(home("Templates")));
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(home("Templates"));
        clear(home("Other"));
        clear(desktop());
    }

    // ── The list ───────────────────────────────────────────────────────────

    void theFilesInTheirOrder()
    {
        QVERIFY(put(in("letter 10.odt"), "x") && put(in("Letter 2.odt"), "x") && put(in("Invoice.ods"), "x")
                && put(in("Notes"), "x") && put(in("Site.tar.gz"), "x") && put(in("picture.png"), "x"));
        const TemplateList list;
        QCOMPARE(list.labels(), QStringList());
        QTRY_COMPARE_WITH_TIMEOUT(
            list.labels(),
            (QStringList{QStringLiteral("Invoice"), QStringLiteral("Letter 2"), QStringLiteral("letter 10"),
                         QStringLiteral("Notes"), QStringLiteral("picture"), QStringLiteral("Site")}),
            kTimeoutMs);
        const List files = {"Invoice.ods", "Letter 2.odt", "letter 10.odt", "Notes", "picture.png", "Site.tar.gz"};
        List paths;
        for (const QByteArray& file : files) {
            paths.append(in(file));
        }
        QCOMPARE(list.paths(), paths);
        QCOMPARE(list.fileIds(), FileCalls::idsIn(home("Templates"), files));
    }

    void whatIsNoTemplate()
    {
        QVERIFY(put(in("Letter.odt"), "x") && putFolder(in("Folder")) && putLink(in("Link.odt"), "Letter.odt")
                && putLink(in("Broken"), "gone") && put(in(".hidden"), "x") && put(in("Letter.odt~"), "x")
                && put(in("App.desktop"), "[Desktop Entry]\nType=Application\nName=A\nExec=true\n")
                && put(in("Place.desktop"), "[Desktop Entry]\nType=Link\nName=P\nURL=https://example.org/\n")
                && put(in("Broken.desktop"), "x"));
        QCOMPARE(::mkfifo(in("pipe").constData(), 0600), 0);
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList{QStringLiteral("Letter")}, kTimeoutMs);
    }

    /// Nobody can tell two equal labels apart.
    void equalLabelsShowTheirExtension()
    {
        // The full name of the first one is the short name of the last one.
        QVERIFY(put(in("a.odt"), "x") && put(in("a.ott"), "x") && put(in("a.odt.bak"), "x") && put(in("b.odt"), "x"));
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(),
                                  (QStringList{QStringLiteral("a.odt"), QStringLiteral("a.odt.bak"),
                                               QStringLiteral("a.ott"), QStringLiteral("b")}),
                                  kTimeoutMs);
    }

    /// The accent is a part of the letter in one name, and a character of its own in the other.
    void labelsThatLookEqual()
    {
        QVERIFY(put(in("Caf\xC3\xA9.odt"), "x") && put(in("Cafe\xCC\x81.ott"), "x"));
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), 2, kTimeoutMs);
        QVERIFY(list.labels()[0].endsWith(QLatin1String(".odt")) && list.labels()[1].endsWith(QLatin1String(".ott")));
    }

    void labelsAreSafeToShow()
    {
        // A letter of Latin-1, and the mark that turns the direction of the text.
        QVERIFY(put(in("a\xE9.txt"), "x") && put(in("b\xE2\x80\xAE.txt"), "x") && put(in("\xE2\x80\x8B.txt"), "x"));
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), 3, kTimeoutMs);
        const QStringList labels = list.labels();
        for (const QString& label : labels) {
            QCOMPARE(label, displayText(label));
            QVERIFY(hasVisibleText(label));
            QVERIFY(!label.contains(QChar(0x202E)));
        }
        QVERIFY(list.paths().contains(in("a\xE9.txt")));
        // The bytes lead to the file.
        const qsizetype index = list.paths().indexOf(in("a\xE9.txt"));
        ENDS(m_actions->actions.wait((*m_actions)->makeFromTemplate(list.paths()[index], list.fileIds()[index])),
             NoError);
        QCOMPARE(names(desktop()), List{"a\xE9.txt"});
    }

    void notMoreThanTheLimit()
    {
        for (int i = 1; i <= TemplateList::kMaxTemplates + 5; ++i) {
            QVERIFY(put(in("File " + QByteArray::number(i) + ".txt"), "x"));
        }
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), TemplateList::kMaxTemplates, kTimeoutMs);
        QCOMPARE(list.labels().constFirst(), QStringLiteral("File 1"));
        QCOMPARE(list.labels().constLast(), QStringLiteral("File 100"));
        QCOMPARE(list.paths().size(), TemplateList::kMaxTemplates);
        QCOMPARE(list.fileIds().size(), TemplateList::kMaxTemplates);
    }

    void theListFollowsTheFolder()
    {
        const TemplateList list;
        const QSignalSpy changes(&list, &TemplateList::changed);
        QVERIFY(put(in("Letter.odt"), "x"));
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList{QStringLiteral("Letter")}, kTimeoutMs);
        const QStringList before = list.fileIds();
        // A program saves it with a new file in its place.
        QVERIFY(putAnother(in("Letter.odt"), "new"));
        QTRY_VERIFY_WITH_TIMEOUT(list.fileIds() != before && list.labels().size() == 1, kTimeoutMs);
        QCOMPARE(list.fileIds(), FileCalls::idsIn(home("Templates"), {"Letter.odt"}));
        clear(in("Letter.odt"));
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList(), kTimeoutMs);
        QVERIFY(list.paths().isEmpty() && list.fileIds().isEmpty());
        QVERIFY(changes.size() >= 3);
    }

    /// A change that is not in the lists gives no signal.
    void noSignalWithNoChange()
    {
        QVERIFY(put(in("Letter.odt"), "x"));
        TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), 1, kTimeoutMs);
        const QSignalSpy changes(&list, &TemplateList::changed);
        QVERIFY(putFolder(in("Folder")));
        list.refresh();
        waitForTheScan();
        // Longer than the time in which the list collects the changes of a folder.
        QTest::qWait(500);
        waitForTheScan();
        QCOMPARE(changes.size(), 0);
        QVERIFY(put(in("Notes"), "x"));
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), 2, kTimeoutMs);
        QCOMPARE(changes.size(), 1);
    }

    void anotherFolder()
    {
        QVERIFY(put(in("Letter.odt"), "x") && putFolder(home("Other")) && put(home("Other/Plan.odt"), "x"));
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList{QStringLiteral("Letter")}, kTimeoutMs);
        setTemplates("$HOME/Other");
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList{QStringLiteral("Plan")}, kTimeoutMs);
        QCOMPARE(list.paths(), List{home("Other/Plan.odt")});
        // So a user tells that there are no templates.
        QVERIFY(put(home("private.txt"), "x"));
        const auto remove = qScopeGuard([] {
            clear(home("private.txt"));
        });
        setTemplates("$HOME/");
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList(), kTimeoutMs);
        waitForTheScan();
        QCOMPARE(list.labels(), QStringList());
    }

    void aFolderThatComesLater()
    {
        clear(home("Templates"));
        const TemplateList list;
        waitForTheScan();
        QCOMPARE(list.labels(), QStringList());
        QVERIFY(putFolder(home("Templates")) && put(in("Letter.odt"), "x"));
        QTRY_COMPARE_WITH_TIMEOUT(list.labels(), QStringList{QStringLiteral("Letter")}, kTimeoutMs);
    }

    // ── The new file ───────────────────────────────────────────────────────

    void theNewFile()
    {
        QByteArray text;
        while (text.size() < 3000000) {
            text += QByteArray::number(text.size()) + ' ';
        }
        QVERIFY(put(in("Letter.odt"), text) && put(in("Site.tar.gz"), "site") && put(in("Empty")));
        const FileActionResult result = make("Letter.odt");
        ENDS(result, NoError);
        QCOMPARE(result.action, FileAction::NewTextFile);
        QCOMPARE(result.fileName, QByteArray("Letter.odt"));
        QVERIFY(result.reason.isEmpty() && result.failures.isEmpty() && result.hiddenNames.isEmpty());
        QCOMPARE(content(at("Letter.odt")), text);
        // The number comes before the extension, and no file is replaced.
        QCOMPARE(make("Letter.odt").fileName, QByteArray("Letter 2.odt"));
        ENDS(make("Site.tar.gz"), NoError);
        QCOMPARE(make("Site.tar.gz").fileName, QByteArray("Site 2.tar.gz"));
        ENDS(make("Empty"), NoError);
        QCOMPARE(names(desktop()), (List{"Empty", "Letter 2.odt", "Letter.odt", "Site 2.tar.gz", "Site.tar.gz"}));
        QCOMPARE(content(at("Empty")), QByteArray());
        QCOMPARE(content(in("Letter.odt")), text);
        QVERIFY(m_actions->conflicts.isEmpty());
    }

    /// The file is new, and the user can write into it.
    void rightsAndTime_data()
    {
        QTest::addColumn<int>("before");
        QTest::addColumn<int>("after");
        QTest::newRow("for all") << 0644 << 0644;
        QTest::newRow("only for the user") << 0600 << 0600;
        QTest::newRow("no right to write") << 0444 << 0644;
        QTest::newRow("a program") << 0755 << 0644;
        QTest::newRow("only for the group") << 0640 << 0640;
    }

    void rightsAndTime()
    {
        QFETCH(int, before);
        QFETCH(int, after);
        const mode_t mask = ::umask(022);
        const auto reset = qScopeGuard([mask] {
            ::umask(mask);
        });
        QVERIFY(put(in("a"), "text") && ::chmod(in("a").constData(), mode_t(before)) == 0 && setTime(in("a"), 1000));
        const qint64 start = QDateTime::currentSecsSinceEpoch() - 5;
        ENDS(make("a"), NoError);
        QCOMPARE(modeOf(at("a")) & 07777, mode_t(after));
        QVERIFY(statOf(at("a")).st_mtime >= start);
        QCOMPARE(modeOf(in("a")) & 07777, mode_t(before));
    }

    /// The user closes the template while it is read.
    void aTemplateThatGetsPrivate()
    {
        const mode_t mask = ::umask(022);
        const auto reset = qScopeGuard([mask] {
            ::umask(mask);
        });
        QVERIFY(put(in("a"), QByteArray(3000000, 'x')) && ::chmod(in("a").constData(), 0644) == 0);
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "pread") {
                isDone = ::chmod(in("a").constData(), 0600) == 0;
            }
            return sharesNothing(call);
        });
        ENDS(make("a"), NoError);
        QCOMPARE(modeOf(in("a")) & 07777, mode_t(0600));
        QCOMPARE(modeOf(at("a")) & 07777, mode_t(0600));
    }

    /// The new file gets the default access list of the desktop folder. A template that is closed for other users stays
    /// closed for the users of this list.
    void aFolderWithAnAccessList_data()
    {
        QTest::addColumn<int>("before");
        QTest::addColumn<int>("after");
        QTest::newRow("closed") << 0640 << 0600;
        QTest::newRow("for all") << 0644 << 0644; // the bits of the group are the limit of the list
    }

    void aFolderWithAnAccessList()
    {
        QFETCH(int, before);
        QFETCH(int, after);
        constexpr const char* name = "system.posix_acl_default";
        QVERIFY(put(in("a"), "a") && ::chmod(in("a").constData(), mode_t(before)) == 0);
        const QByteArray list = accessList();
        if (::setxattr(desktop().constData(), name, list.constData(), size_t(list.size()), 0) != 0) {
            QVERIFY2(errno == EOPNOTSUPP || errno == EPERM, qPrintable(qt_error_string(errno)));
            QSKIP("no folder can get an access list here");
        }
        const auto reset = qScopeGuard([] {
            ::removexattr(desktop().constData(), name);
        });
        ENDS(make("a"), NoError);
        QVERIFY(::getxattr(at("a").constData(), "system.posix_acl_access", nullptr, 0) > 0);
        QCOMPARE(modeOf(at("a")) & 07777, mode_t(after));
    }

    void whatIsRefused_data()
    {
        QTest::addColumn<QByteArray>("path");
        QTest::addColumn<QString>("id");
        QTest::addColumn<FileActionError>("expected");
        const QString own = QStringLiteral("own");
        QTest::newRow("link") << in("link") << own << FileActionError::NotSupported;
        QTest::newRow("folder") << in("folder") << own << FileActionError::NotSupported;
        QTest::newRow("pipe") << in("pipe") << own << FileActionError::NotSupported;
        QTest::newRow("no id") << in("a") << QString() << FileActionError::ChangedSince;
        QTest::newRow("another id") << in("a") << QStringLiteral("other") << FileActionError::ChangedSince;
        QTest::newRow("missing") << in("gone") << QStringLiteral("other") << FileActionError::SourceMissing;
        QTest::newRow("missing folder") << in("gone/a") << QStringLiteral("other") << FileActionError::SourceMissing;
        QTest::newRow("no absolute path")
            << QByteArray("a") << QStringLiteral("other") << FileActionError::SourceMissing;
        QTest::newRow("no name") << in("") << own << FileActionError::InvalidName;
        QTest::newRow("no path") << QByteArray() << QString() << FileActionError::InvalidName;
    }

    void whatIsRefused()
    {
        QFETCH(QByteArray, path);
        QFETCH(QString, id);
        QFETCH(FileActionError, expected);
        QVERIFY(put(in("a"), "a") && put(in("b"), "b") && putFolder(in("folder")) && putLink(in("link"), "a"));
        QCOMPARE(::mkfifo(in("pipe").constData(), 0600), 0);
        if (id == QLatin1String("own")) {
            id = FileCalls::idAt(path);
        } else if (id == QLatin1String("other")) {
            id = FileCalls::idAt(in("b"));
        }
        const FileActionResult result = m_actions->actions.wait((*m_actions)->makeFromTemplate(path, id));
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QVERIFY(!result.reason.isEmpty() && result.failures.isEmpty());
        QVERIFY2(result.reason.count(QLatin1String("Nothing changed")) <= 1, qPrintable(result.reason));
        QVERIFY(result.fileName.isEmpty() && result.fileNames.isEmpty());
        QCOMPARE(names(desktop()), List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The folder of the program does not matter.
    void aRelativePath()
    {
        QVERIFY(put(in("a"), "a"));
        const QString before = QDir::currentPath();
        const auto reset = qScopeGuard([&before] {
            QDir::setCurrent(before);
        });
        QVERIFY(QDir::setCurrent(s_guard->home()));
        ENDS(m_actions->actions.wait((*m_actions)->makeFromTemplate("Templates/a", FileCalls::idAt(in("a")))),
             SourceMissing);
        QCOMPARE(names(desktop()), List());
    }

    /// An error of the folder of the template is not one of the desktop folder.
    void aFolderThatFails_data()
    {
        QTest::addColumn<QByteArray>("entry");
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("the disk of the folder") << QByteArray("Templates/") << EIO << FileActionError::OtherError;
        QTest::newRow("no right for the folder") << QByteArray("Templates/") << EACCES << FileActionError::NoPermission;
        QTest::newRow("the disk of the template") << QByteArray("a") << EIO << FileActionError::OtherError;
        QTest::newRow("no right") << QByteArray("a") << EACCES << FileActionError::NoPermission;
        QTest::newRow("an old handle of the folder")
            << QByteArray("Templates/") << ESTALE << FileActionError::SourceMissing;
        QTest::newRow("an old handle") << QByteArray("a") << ESTALE << FileActionError::SourceMissing;
    }

    void aFolderThatFails()
    {
        QFETCH(QByteArray, entry);
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(put(in("a"), "a"));
        bool isAsked = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == "openat" && (call.flags & O_PATH) != 0 && call.from.endsWith(entry);
            isAsked = isAsked || isIt;
            return isIt ? error : 0;
        });
        const FileActionResult result = make("a");
        QVERIFY(isAsked);
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QCOMPARE(names(desktop()), List());
    }

    /// The whole file or nothing.
    void aFaultLeavesNothing_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("full disk") << QByteArray("pwrite") << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("full disk at the end") << QByteArray("fsync") << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("the template") << QByteArray("pread") << EIO << FileActionError::OtherError;
        QTest::newRow("an old handle") << QByteArray("pread") << ESTALE << FileActionError::SourceMissing;
    }

    void aFaultLeavesNothing()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(put(in("a"), QByteArray(3000000, 'x')));
        bool isAsked = false;
        FileCalls::setHook([&](const Call& call) {
            const bool isIt = call.function == function;
            isAsked = isAsked || isIt;
            return isIt ? error : sharesNothing(call);
        });
        const FileActionResult result = make("a");
        QVERIFY(isAsked);
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QVERIFY2(result.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QCOMPARE(names(desktop()), List());
    }

    void aTemplateThatChangesDuringTheWork()
    {
        QVERIFY(put(in("a"), QByteArray(3000000, 'x')));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "pread") {
                isDone = true;
                // A later time, or the disk tells no change.
                if (!FileCalls::waitForALaterTime(home("Templates"), in("a")) || !put(in("a"), QByteArray(100, 'y'))) {
                    return EIO;
                }
            }
            return sharesNothing(call);
        });
        ENDS(make("a"), ChangedSince);
        QCOMPARE(names(desktop()), List());
    }

    void aStop()
    {
        QVERIFY(put(in("a"), QByteArray(3000000, 'x')));
        Gate gate;
        std::atomic<bool> isPrivate = false;
        gate.hold([&isPrivate](const Call& call) {
            if (call.function != "fsync" || !isPart(call.folder)) {
                return false;
            }
            isPrivate = true;
            return true;
        });
        const quint64 id = start("a");
        const bool isReached = waitFor(gate.reached);
        (*m_actions)->cancel(id);
        gate.goOn.release();
        QVERIFY(isReached && isPrivate);
        ENDS(m_actions->actions.wait(id), Canceled);
        QCOMPARE(names(desktop()), List());
    }

    /// Who opens a file can read it also after a change of its rights.
    void thePartIsPrivate()
    {
        const mode_t mask = ::umask(0);
        const auto reset = qScopeGuard([mask] {
            ::umask(mask);
        });
        QVERIFY(put(in("a"), "a") && ::chmod(in("a").constData(), 0644) == 0);
        QList<mode_t> modes;
        FileCalls::setHook([&modes](const Call& call) {
            if (call.function == "pwrite" && isPart(call.folder)) {
                modes.append(modeOf(call.folder) & 0777);
            }
            return sharesNothing(call);
        });
        ENDS(make("a"), NoError);
        QCOMPARE(modes, QList<mode_t>{0600});
    }

    void progressTellsTheBytes()
    {
        QVERIFY(put(in("a"), QByteArray(5000, 'x')));
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        const quint64 id = start("a");
        ENDS(m_actions->actions.wait(id), NoError);
        const auto last = progress.constLast().at(0).value<FileTransferProgress>();
        QVERIFY(last.id == id && last.isTotalKnown);
        QCOMPARE(last.bytesTotal, quint64(5000));
        QCOMPARE(last.bytesDone, quint64(5000));
        QCOMPARE(last.bytesCopied, quint64(5000));
        QCOMPARE(last.entriesTotal, quint64(1));
        QCOMPARE(last.entriesDone, quint64(1));
    }

    /// The bar gets to its end, and the rate does not count the hole.
    void progressOfAFileWithAHole()
    {
        constexpr quint64 size = 16 * 1024 * 1024;
        QVERIFY(put(in("a"), "x") && ::truncate(in("a").constData(), off_t(size)) == 0);
        FileCalls::setHook(sharesNothing);
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        ENDS(make("a"), NoError);
        const auto last = progress.constLast().at(0).value<FileTransferProgress>();
        QCOMPARE(last.bytesDone, size);
        QVERIFY(last.bytesCopied >= 1 && last.bytesCopied < 1024 * 1024);
    }

    void undoMovesItToTheTrash()
    {
        QVERIFY(put(in("a"), "text"));
        ENDS(make("a"), NoError);
        QCOMPARE((*m_actions)->undoAction(), FileAction::NewTextFile);
        const FileActionResult result = m_actions->actions.wait((*m_actions)->undo());
        ENDS(result, NoError);
        QVERIFY(result.isUndo);
        QCOMPARE(result.action, FileAction::NewTextFile);
        QCOMPARE(result.fileName, QByteArray("a"));
        QCOMPARE(names(desktop()), List());
        QCOMPARE(content(trashed("a")), QByteArray("text"));
        QCOMPARE(content(in("a")), QByteArray("text"));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The user has written his letter.
    void undoLeavesAChangedFile()
    {
        QVERIFY(put(in("a"), "text"));
        ENDS(make("a"), NoError);
        QVERIFY(put(at("a"), "Dear reader"));
        ENDS(m_actions->actions.wait((*m_actions)->undo()), ChangedSince);
        QCOMPARE(content(at("a")), QByteArray("Dear reader"));
    }

    /// The result has the form of `makeTextFile()` also after a failure: the file can be in the trash.
    void undoWithAFaultOfTheTrash()
    {
        QVERIFY(put(in("a"), "text"));
        ENDS(make("a"), NoError);
        bool isMoved = false;
        FileCalls::setHook([&isMoved](const Call& call) {
            if (call.function == "renameat2") {
                isMoved = true;
                ::rename(at("a").constData(), trashed("a").constData());
                return EIO;
            }
            return isMoved && call.function == "statx" && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = m_actions->actions.wait((*m_actions)->undo());
        FileCalls::setHook({});
        QVERIFY(isMoved);
        QVERIFY2(result.error != FileActionError::NoError, qPrintable(result.reason));
        QVERIFY2(result.canBeInTrash, qPrintable(result.reason));
        QVERIFY(result.failures.isEmpty());
        QCOMPARE(content(trashed("a")), QByteArray("text"));
    }

    /// The rename reports an error, and no look at the name is possible. The file can be there.
    void aNameThatNobodyCanSee()
    {
        QVERIFY(put(in("a"), "text"));
        bool isNamed = false;
        FileCalls::setRenameFault([&isNamed](const Call& call) {
            isNamed = isNamed || call.to == "a";
            return call.to == "a" ? EIO : 0;
        });
        FileCalls::setHook([&isNamed](const Call& call) {
            return isNamed && (call.function == "statx" || call.function == "openat") && call.from == "a" ? EIO : 0;
        });
        const FileActionResult result = make("a");
        FileCalls::setHook({});
        QVERIFY(isNamed);
        QVERIFY2(result.error != FileActionError::NoError, qPrintable(result.reason));
        QCOMPARE(result.fileName, QByteArray("a"));
        QVERIFY(result.failures.isEmpty() && !(*m_actions)->canUndo());
        QCOMPARE(content(at("a")), QByteArray("text"));
    }

    /// The list does not wait for a slow event of the disk after a refused call.
    void aRefusedCallReadsTheListAgain()
    {
        QVERIFY(put(in("a"), "text"));
        // Before the list, whose thread uses it in the hook.
        std::atomic<int> reads = 0;
        const TemplateList list;
        QTRY_COMPARE_WITH_TIMEOUT(list.labels().size(), 1, kTimeoutMs);
        FileCalls::setHook([&reads](const Call& call) {
            reads += call.function == "statx" && call.from == "a" ? 1 : 0;
            return 0;
        });
        ENDS(m_actions->actions.wait((*m_actions)->makeFromTemplate(in("gone"), list.fileIds().constFirst())),
             SourceMissing);
        QTRY_VERIFY_WITH_TIMEOUT(reads > 0, kTimeoutMs);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    TemplatesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_templates.moc"
