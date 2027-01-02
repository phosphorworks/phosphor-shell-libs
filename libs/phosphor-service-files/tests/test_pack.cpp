// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// FileActions::pack(): a new zip archive of entries of the desktop. Another program reads each
// archive: the zip reader of Python (readzip.py).

#include "transfertest.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QThread>

#include <algorithm>
#include <clocale>
#include <filesystem>

#include <sys/syscall.h>
#include <sys/xattr.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

const QString kZip = QStringLiteral("Projects.zip");

/// Bytes that no archive makes smaller.
QByteArray noise(int size)
{
    QRandomGenerator random(7);
    QByteArray bytes(size, Qt::Uninitialized);
    for (char& byte : bytes) {
        byte = char(random.bounded(256));
    }
    return bytes;
}

struct ZipEntry
{
    QByteArray name;
    bool isUtf8 = false;
    mode_t mode = 0;
    qint64 size = 0;
    QByteArray content;
    /// The number of the kind and the bytes of each extra field in the list of the archive.
    QHash<int, QByteArray> extra;
};

struct Zip
{
    bool isOk = false;
    qint64 count = 0;
    QJsonObject json;
    QList<ZipEntry> entries;

    [[nodiscard]] List names() const
    {
        List list;
        for (const ZipEntry& entry : entries) {
            list.append(entry.name);
        }
        std::ranges::sort(list);
        return list;
    }
    [[nodiscard]] ZipEntry entry(const QByteArray& name) const
    {
        const auto found = std::ranges::find(entries, name, &ZipEntry::name);
        return found != entries.end() ? *found : ZipEntry{};
    }
};

QByteArray fromHex(const QJsonValue& value)
{
    return QByteArray::fromHex(value.toString().toLatin1());
}

QHash<int, QByteArray> extraFields(const QByteArray& bytes)
{
    const auto number = [&bytes](qsizetype at) {
        return int(uchar(bytes[at])) | int(uchar(bytes[at + 1])) << 8;
    };
    QHash<int, QByteArray> fields;
    for (qsizetype at = 0; at + 4 <= bytes.size();) {
        const int size = number(at + 2);
        fields.insert(number(at), bytes.mid(at + 4, size));
        at += 4 + size;
    }
    return fields;
}

Zip readZip(const QByteArray& path)
{
    const QString file = QFile::decodeName(path);
    s_guard->check(file);
    QProcess reader;
    reader.start(QStringLiteral(READER_PYTHON),
                 {QStringLiteral("-I"), QStringLiteral("-B"), QStringLiteral(READER_SCRIPT), file});
    if (!reader.waitForFinished(kTimeoutMs * 2)) {
        qWarning("The reader did not end");
        return {};
    }
    const QByteArray errors = reader.readAllStandardError();
    if (!errors.isEmpty()) {
        qWarning("%s", errors.constData());
    }
    Zip zip;
    zip.json = QJsonDocument::fromJson(reader.readAllStandardOutput()).object();
    zip.isOk = zip.json[QLatin1String("ok")].toBool();
    zip.count = zip.json[QLatin1String("count")].toInteger();
    const QJsonArray entries = zip.json[QLatin1String("entries")].toArray();
    for (const QJsonValue& value : entries) {
        zip.entries.append({fromHex(value[QLatin1String("name")]), value[QLatin1String("isUtf8")].toBool(),
                            mode_t(value[QLatin1String("mode")].toInt()), value[QLatin1String("size")].toInteger(),
                            fromHex(value[QLatin1String("content")]),
                            extraFields(fromHex(value[QLatin1String("extra")]))});
    }
    return zip;
}

/// The path of the hidden archive on the desktop.
bool isPart(const QByteArray& path)
{
    return path.startsWith(QByteArray(desktop() + "/.phosphor-"));
}

/// The call that makes the hidden archive. The count of the files comes before it, and the read of
/// them after it.
bool makesPart(const Call& call)
{
    return call.function == "openat" && isHidden(call.to);
}

/// Only such a file tells the rights of a new file. NFS and some others have none.
bool hasNamelessFiles()
{
    const int file = ::open(desktop().constData(), O_WRONLY | O_TMPFILE | O_CLOEXEC, 0600);
    return file >= 0 && ::close(file) == 0;
}

/// The default access list of a folder, as the kernel stores it: user::rwx, user:1:rwx, group::r-x,
/// mask::rwx, other::r-x.
QByteArray defaultAccessList()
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

} // namespace

class PackTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Session> m_actions;

    quint64 start(const List& list, const QString& name = kZip)
    {
        return (*m_actions)->pack(list, idsOf(list), name);
    }
    FileActionResult wait(quint64 id)
    {
        return m_actions->actions.wait(id);
    }
    FileActionResult pack(const List& list, const QString& name = kZip)
    {
        return wait(start(list, name));
    }
    /// "Projects" with a large file and a small one.
    static bool putProjects(const QByteArray& large = noise(3000000))
    {
        return putFolder(at("Projects")) && put(at("Projects/large"), large) && put(at("Projects/small"), "small");
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->setDisks({});
        clear(trash());
        clear(from());
        clear(root() + "/gone");
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        m_actions = std::make_unique<Session>();
    }

    void cleanup()
    {
        m_actions.reset();
        FileCalls::end();
        clear(trash());
        clear(from());
        clear(root() + "/gone");
        clear(desktop());
    }

    // ── What is in the archive ─────────────────────────────────────────────

    void aFolderAndAFile()
    {
        QVERIFY(putFolder(at("Projects/sub")) && putFolder(at("Projects/empty")) && put(at("Projects/a.txt"), "text a")
                && put(at("Projects/sub/b"), "b") && put(at("Projects/nothing")) && put(at("run.sh"), "#!/bin/sh"));
        const FileActionResult result = pack({"Projects", "run.sh"}, QStringLiteral("Archive.zip"));
        ENDS(result, NoError);
        QCOMPARE(result.action, FileAction::Pack);
        QCOMPARE(result.fileNames, List{"Archive.zip"});
        QCOMPARE(result.count, quint64(1));
        QVERIFY(result.reason.isEmpty() && result.failures.isEmpty() && result.hiddenNames.isEmpty());
        const Zip zip = readZip(at("Archive.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.names(),
                 (List{"Projects/", "Projects/a.txt", "Projects/empty/", "Projects/nothing", "Projects/sub/",
                       "Projects/sub/b", "run.sh"}));
        QCOMPARE(zip.entry("Projects/a.txt").content, QByteArray("text a"));
        QCOMPARE(zip.entry("Projects/sub/b").content, QByteArray("b"));
        QCOMPARE(zip.entry("Projects/nothing").size, 0);
        // The entries stay as they are.
        QCOMPARE(names(desktop()), (List{"Archive.zip", "Projects", "run.sh"}));
        QCOMPARE(content(at("Projects/a.txt")), QByteArray("text a"));
        QVERIFY(m_actions->conflicts.isEmpty());
    }

    void aLargeFileIsWhole()
    {
        const QByteArray large = noise(5000000);
        QVERIFY(putProjects(large));
        ENDS(pack({"Projects"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QVERIFY(zip.isOk); // the reader checks the sum of each content
        QCOMPARE(zip.entry("Projects/large").size, qint64(large.size()));
        QVERIFY(statOf(at("Projects.zip")).st_size > large.size());
    }

    /// Nothing comes after the end of the archive, because some programs refuse that.
    void theEndIsTheEnd()
    {
        QVERIFY(put(at("a"), "a"));
        ENDS(pack({"a"}), NoError);
        const QByteArray bytes = content(at("Projects.zip"));
        QCOMPARE(bytes.lastIndexOf("PK\x05\x06"), bytes.size() - 22);
    }

    /// The names are the same bytes, and the flag tells that they are UTF-8. It does not depend on
    /// the language of the program.
    void namesAreUtf8_data()
    {
        QTest::addColumn<QByteArray>("language");
        QTest::newRow("no language") << QByteArray("C");
        QTest::newRow("UTF-8") << QByteArray("C.UTF-8");
    }

    void namesAreUtf8()
    {
        QFETCH(QByteArray, language);
        const QByteArray before = std::setlocale(LC_ALL, nullptr);
        const auto reset = qScopeGuard([&before] {
            std::setlocale(LC_ALL, before.constData());
        });
        QVERIFY(std::setlocale(LC_ALL, language.constData()));
        // One accent in one letter, one as a mark of its own, and a letter of four bytes.
        const List all = {"F\xc3\xa4hre", "Fa\xcc\x88hre", "\xf0\x9f\x8e\x84", "\xe6\x9d\xb1\xe4\xba\xac"};
        QVERIFY(putFolder(at("Projects")));
        List expected = {"Projects/"};
        for (const QByteArray& name : all) {
            QVERIFY(put(at("Projects/" + name), name));
            expected.append("Projects/" + name);
        }
        std::ranges::sort(expected);
        ENDS(pack({"Projects"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.names(), expected);
        for (const QByteArray& name : all) {
            const ZipEntry entry = zip.entry("Projects/" + name);
            QVERIFY(entry.isUtf8);
            QCOMPARE(entry.content, name);
        }
    }

    /// The right to execute stays.
    void rightsStay()
    {
        QVERIFY(put(at("run"), "x") && put(at("plain"), "x") && putFolder(at("folder")));
        QVERIFY(::chmod(at("run").constData(), 0755) == 0 && ::chmod(at("plain").constData(), 0640) == 0
                && ::chmod(at("folder").constData(), 0750) == 0);
        ENDS(pack({"folder", "plain", "run"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QCOMPARE(zip.entry("run").mode, mode_t(S_IFREG | 0755));
        QCOMPARE(zip.entry("plain").mode, mode_t(S_IFREG | 0640));
        QCOMPARE(zip.entry("folder/").mode, mode_t(S_IFDIR | 0750));
    }

    /// The rights that change the user do not go in. The sandbox of Nix refuses these bits.
    void setuidIsNotInIt()
    {
        QVERIFY(put(at("special"), "x"));
        if (::chmod(at("special").constData(), 06755) != 0) {
            QCOMPARE(errno, EPERM);
            QSKIP("no file can get setuid here");
        }
        ENDS(pack({"special"}), NoError);
        QCOMPARE(readZip(at("Projects.zip")).entry("special").mode, mode_t(S_IFREG | 0755));
    }

    void noNumbersOfTheUser()
    {
        QVERIFY(put(at("a"), "a") && putFolder(at("b")) && putLink(at("c"), "a"));
        // Numbers that are in the archive only when somebody writes them.
        FileCalls::setStat([](const QByteArray&, struct statx& info) {
            info.stx_uid = 0x12345678;
            info.stx_gid = 0x23456789;
        });
        ENDS(pack({"a", "b", "c"}), NoError);
        QCOMPARE(readZip(at("Projects.zip")).entries.size(), 3);
        const QByteArray bytes = content(at("Projects.zip"));
        QVERIFY(!bytes.contains("\x78\x56\x34\x12") && !bytes.contains("\x89\x67\x45\x23"));
    }

    void timesStay()
    {
        QVERIFY(put(at("a"), "a") && setTime(at("a"), 1'000'000'000));
        ENDS(pack({"a"}), NoError);
        // The field "UT": one byte, and then the seconds with the last byte first.
        const QByteArray time = readZip(at("Projects.zip")).entry("a").extra.value(0x5455);
        QCOMPARE(time.mid(1, 4), QByteArray::fromHex("00ca9a3b"));
    }

    void aLinkStaysALink_data()
    {
        QTest::addColumn<QByteArray>("target");
        QTest::newRow("file") << QByteArray("secret");
        QTest::newRow("folder") << from();
        QTest::newRow("nothing") << QByteArray("../no \xc3\xa4");
    }

    void aLinkStaysALink()
    {
        QFETCH(QByteArray, target);
        QVERIFY(put(at("secret"), "the text of the file") && put(from("inside"), "x") && putFolder(at("Projects"))
                && putLink(at("Projects/link"), target) && putLink(at("top"), target));
        ENDS(pack({"Projects", "top"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QCOMPARE(zip.names(), (List{"Projects/", "Projects/link", "top"}));
        for (const char* const name : {"Projects/link", "top"}) {
            QCOMPARE(zip.entry(name).mode & S_IFMT, mode_t(S_IFLNK));
            QCOMPARE(zip.entry(name).content, target);
        }
    }

    /// The file is one hole, so the test needs no real gigabytes.
    void aFileOfMoreThan4GiB()
    {
        constexpr qint64 size = 0x1'0000'0000 + 5;
        QVERIFY(put(at("large")) && ::truncate(at("large").constData(), size) == 0 && put(at("next"), "after it"));
        ENDS(pack({"large", "next"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.entry("large").size, size);
        QCOMPARE(zip.entry("next").content, QByteArray("after it"));
        QVERIFY(statOf(at("Projects.zip")).st_size < 100'000'000);
    }

    void moreThan65535Entries()
    {
        constexpr int count = 66000;
        QVERIFY(putFolder(at("Projects")));
        for (int i = 0; i < count; ++i) {
            QVERIFY(put(at("Projects/" + QByteArray::number(i))));
        }
        ENDS(pack({"Projects"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.count, qint64(count + 1));
        QCOMPARE(zip.json[QLatin1String("names")].toInt(), count + 1);
        QCOMPARE(zip.json[QLatin1String("bad")].toString(), QString());
    }

    // ── What is not in the archive ─────────────────────────────────────────

    /// An older archive goes in as each other file. The new one does not.
    void theArchiveIsNotInItself()
    {
        QVERIFY(put(at("a"), "a"));
        ENDS(pack({"a"}), NoError);
        const FileActionResult result = pack({"a", "Projects.zip"});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"Projects 2.zip"});
        const Zip zip = readZip(at("Projects 2.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.names(), (List{"Projects.zip", "a"}));
    }

    /// A folder in the entry is the desktop itself, as with a bind mount. The hidden part would then
    /// go into itself.
    void aFolderThatIsTheDesktop()
    {
        QVERIFY(putFolder(at("Projects/desktop")) && put(at("a"), "a"));
        struct statx own{};
        QVERIFY(::syscall(SYS_statx, AT_FDCWD, desktop().constData(), 0, STATX_BASIC_STATS | STATX_BTIME, &own) == 0);
        FileCalls::setStat([&own, inner = at("Projects/desktop")](const QByteArray& path, struct statx& info) {
            if (path == inner) {
                info.stx_ino = own.stx_ino;
                info.stx_btime = own.stx_btime;
            }
        });
        const FileActionResult result = pack({"Projects"});
        ENDS(result, IntoItself);
        QCOMPARE(names(desktop()), (List{"Projects", "a"}));
    }

    /// The hidden part of a copy that runs is no file of the user.
    void aPartOfACopyIsNotInIt()
    {
        QVERIFY(putFolder(at("Projects")) && put(at("Projects/z"), "z") && put(from("a"), QByteArray(3000000, 'x')));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<bool> isHeld = false;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "copy_file_range" && !isHeld.exchange(true)) {
                reached.release();
                goOn.acquire();
            }
            return call.function == "ioctl" ? EOPNOTSUPP : 0; // no clone, which has no "during"
        });
        Actions other;
        other->setFolder(QFile::decodeName(from()));
        const quint64 id = other->copyTo({"a"}, at("Projects"));
        const bool isReached = waitFor(reached);
        const List during = names(at("Projects"));
        const FileActionResult result = pack({"Projects"});
        goOn.release();
        QVERIFY(isReached);
        QCOMPARE(during.size(), 2);
        ENDS(result, NoError);
        QCOMPARE(other.wait(id).error, FileActionError::NoError);
        QCOMPARE(readZip(at("Projects.zip")).names(), (List{"Projects/", "Projects/z"}));
    }

    // ── The name of the archive ────────────────────────────────────────────

    void aTakenNameGetsANumber()
    {
        QVERIFY(put(at("a"), "a") && put(at("Projects.zip"), "mine") && put(at("Projects 2.zip"), "mine too"));
        const FileActionResult result = pack({"a"});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"Projects 3.zip"});
        QVERIFY(readZip(at("Projects 3.zip")).isOk);
        QCOMPARE(content(at("Projects.zip")), QByteArray("mine"));
        QCOMPARE(content(at("Projects 2.zip")), QByteArray("mine too"));
    }

    /// Another program takes the name just before the archive gets it. The disk can have a rename
    /// that never replaces an entry, or only a second hard link.
    void aNameTakenJustNow_data()
    {
        QTest::addColumn<bool>("hasRename");
        QTest::newRow("rename") << true;
        QTest::newRow("link") << false;
    }

    void aNameTakenJustNow()
    {
        QFETCH(bool, hasRename);
        QVERIFY(put(at("a"), "a"));
        FileCalls::setHook([hasRename, isDone = false](const Call& call) mutable {
            if (!isDone && call.to == "Projects.zip" && (call.function == "renameat2" || call.function == "linkat")) {
                isDone = put(at("Projects.zip"), "precious");
            }
            return call.function == "renameat2" && !hasRename ? EINVAL : 0;
        });
        const FileActionResult result = pack({"a"});
        FileCalls::setHook({});
        ENDS(result, NoError);
        QCOMPARE(result.fileNames, List{"Projects 2.zip"});
        QCOMPARE(content(at("Projects.zip")), QByteArray("precious"));
        QCOMPARE(readZip(at("Projects 2.zip")).names(), List{"a"});
        QCOMPARE(names(desktop()), (List{"Projects 2.zip", "Projects.zip", "a"}));
    }

    /// Another program puts its own file in the place of the hidden part, just before the last rename.
    /// That file then gets the name.
    void aPartThatIsReplaced()
    {
        QVERIFY(put(at("a"), "a"));
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "renameat2" && call.to == "Projects.zip") {
                isDone = putAnother(call.folder + '/' + call.from, "precious");
            }
            return 0;
        });
        const FileActionResult result = pack({"a"});
        ENDS(result, ChangedSince);
        QVERIFY2(!result.reason.contains(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QVERIFY2(result.reason.contains(QLatin1String("Projects.zip")), qPrintable(result.reason));
        QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
        QCOMPARE(names(desktop()), (List{"Projects.zip", "a"}));
        QCOMPARE(content(at("Projects.zip")), QByteArray("precious"));
    }

    /// The disk does the rename, reports an error for it, and then refuses the look at the name.
    void aNameThatNobodySees()
    {
        QVERIFY(put(at("a"), "a"));
        std::atomic<bool> isRenamed = false;
        FileCalls::setHook([&isRenamed](const Call& call) {
            return isRenamed && call.function == "statx" && call.from == "Projects.zip" ? EIO : 0;
        });
        FileCalls::setRenameFault([&isRenamed](const Call& call) {
            isRenamed = isRenamed || call.to == "Projects.zip";
            return isRenamed ? EIO : 0;
        });
        const FileActionResult result = pack({"a"});
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        ENDS(result, OtherError);
        QCOMPARE(result.failures.value(0).newName, QByteArray("Projects.zip"));
        QVERIFY2(result.reason.contains(QLatin1String("does not tell if it is there")), qPrintable(result.reason));
        QVERIFY2(!result.reason.contains(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QVERIFY(readZip(at("Projects.zip")).isOk);
        QCOMPARE(names(desktop()), (List{"Projects.zip", "a"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The folder moves away after the rename, with the archive in it.
    void aNameThatNobodySeesInAMovedFolder()
    {
        QVERIFY(put(at("a"), "a"));
        std::atomic<bool> isRenamed = false;
        std::atomic<bool> isMoved = false;
        const QByteArray gone = root() + "/gone-with-it";
        FileCalls::setHook([&](const Call& call) {
            if (!isRenamed || call.function != "statx" || call.from != "Projects.zip") {
                return 0;
            }
            if (!isMoved) {
                isMoved = ::rename(desktop().constData(), gone.constData()) == 0 && putFolder(desktop());
            }
            return EIO;
        });
        FileCalls::setRenameFault([&isRenamed](const Call& call) {
            isRenamed = isRenamed || call.to == "Projects.zip";
            return isRenamed ? EIO : 0;
        });
        const FileActionResult result = pack({"a"});
        FileCalls::setHook({});
        FileCalls::setRenameFault({});
        QVERIFY(isMoved);
        QCOMPARE(result.failures.value(0).newName, QByteArray("Projects.zip"));
        QCOMPARE(result.failures.value(0).targetFolder, TargetFolder::Moved);
        QCOMPARE(names(gone), (List{"Projects.zip", "a"}));
    }

    void aLongNameGetsShorter()
    {
        QVERIFY(put(at("a"), "a"));
        const FileActionResult result = pack({"a"}, QString(300, u'n') + QLatin1String(".zip"));
        ENDS(result, NoError);
        QCOMPARE(result.fileNames.value(0), QByteArray(251, 'n') + ".zip");
    }

    void aWrongName_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("empty") << QString();
        QTest::newRow("path") << QStringLiteral("../a.zip");
        QTest::newRow("dots") << QStringLiteral("..");
    }

    void aWrongName()
    {
        QFETCH(QString, name);
        QVERIFY(put(at("a"), "a"));
        const FileActionResult result = pack({"a"}, name);
        ENDS(result, InvalidName);
        QVERIFY(result.failures.isEmpty());
        QCOMPARE(names(desktop()), List{"a"});
    }

    // ── All or nothing ─────────────────────────────────────────────────────

    /// The programs would show such a name in different ways. Nothing is written before that is known.
    void aNameThatNoArchiveCanHold_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::newRow("not UTF-8") << QByteArray("caf\xe9.txt");
        QTest::newRow("backslash") << QByteArray("a\\b");
        QTest::newRow("line break") << QByteArray("a\nb\xff");
    }

    void aNameThatNoArchiveCanHold()
    {
        QFETCH(QByteArray, name);
        QVERIFY(putFolder(at("Projects/sub")) && put(at("Projects/sub/" + name), "x") && put(at("a"), "a")
                && put(at(name), "x"));
        const List before = names(desktop());
        std::atomic<bool> isMade = false;
        FileCalls::setHook([&isMade](const Call& call) {
            isMade = isMade || makesPart(call);
            return 0;
        });
        for (const QByteArray& entry : {QByteArray("Projects"), name}) {
            const FileActionResult result = pack({"a", entry});
            ENDS(result, NameNotPackable);
            QCOMPARE(result.failures.size(), 1);
            const FileActionFailure& failure = result.failures.constFirst();
            QCOMPARE(failure.fileName, entry);
            QCOMPARE(failure.error, FileActionError::NameNotPackable);
            QCOMPARE(failure.refusedName, name);
            QVERIFY2(failure.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(failure.reason));
            QVERIFY(!failure.reason.contains(u'\n'));
        }
        QVERIFY(!isMade);
        QCOMPARE(names(desktop()), before);
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// A zip archive has 16 bits for the length of a path. AppArmor, which confines the containers of Docker on some
    /// systems, refuses a path of more than 8192 bytes, also for a call that takes a descriptor.
    void aPathThatIsTooLong()
    {
        constexpr int levels = 262;
        const QByteArray name(250, 'n'); // with its slash, 251 bytes for each level
        static_assert(levels * 251 > 0xffff);
        QVERIFY(putFolder(at("Projects")));
        // clear() works with whole paths, and those are too long here.
        const auto tidy = qScopeGuard([top = at("Projects")] {
            std::error_code error;
            s_guard->check(QFile::decodeName(desktop())); // it ends the test for a folder that is not of the test
            std::filesystem::remove_all(top.toStdString(), error);
            QVERIFY(!exists(top));
        });
        int folder = ::open(at("Projects").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        int error = 0;
        for (int i = 0; i < levels && error == 0; ++i) {
            const int next = ::mkdirat(folder, name.constData(), 0700) == 0
                ? ::openat(folder, name.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)
                : -1;
            error = next < 0 ? errno : 0;
            ::close(folder);
            folder = next;
        }
        ::close(folder);
        if (error == ENAMETOOLONG) {
            QSKIP("this system refuses such a path");
        }
        QCOMPARE(error, 0);
        const FileActionResult result = pack({"Projects"});
        ENDS(result, NameNotPackable);
        QCOMPARE(result.failures.value(0).refusedName, name);
        QCOMPARE(names(desktop()), List{"Projects"});
    }

    /// The file with the bad name comes after the count.
    void aBadNameThatComesLater()
    {
        QVERIFY(putProjects());
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && makesPart(call)) {
                isDone = put(at("Projects/z\\z"), "x");
            }
            return 0;
        });
        const FileActionResult result = pack({"Projects"});
        ENDS(result, NameNotPackable);
        QCOMPARE(result.failures.value(0).refusedName, QByteArray("z\\z"));
        QCOMPARE(names(desktop()), List{"Projects"});
    }

    void aPipe()
    {
        QVERIFY(put(at("a"), "a") && putFolder(at("Projects/sub"))
                && ::mkfifo(at("Projects/sub/pipe").constData(), 0600) == 0);
        const FileActionResult result = pack({"a", "Projects"});
        ENDS(result, SpecialFile);
        QCOMPARE(result.failures.value(0).fileName, QByteArray("Projects"));
        QVERIFY2(result.reason.contains(QLatin1String("Projects/sub/pipe")), qPrintable(result.reason));
        QCOMPARE(names(desktop()), (List{"Projects", "a"}));
    }

    void aFileWithNoRight()
    {
        QVERIFY(putProjects());
        // A mode is not enough when root runs the test.
        FileCalls::setHook([](const Call& call) {
            const bool reads = (call.flags & O_PATH) == 0 && call.from.startsWith("/proc/self/fd/");
            return call.function == "openat" && reads ? EACCES : 0;
        });
        const FileActionResult result = pack({"Projects"});
        ENDS(result, NoPermission);
        QCOMPARE(result.failures.value(0).fileName, QByteArray("Projects"));
        QCOMPARE(names(desktop()), List{"Projects"});
    }

    /// Another program changes the file while the archive reads it. The archive would then have a
    /// file that never was.
    void aFileThatChanges_data()
    {
        QTest::addColumn<QByteArray>("how");
        QTest::addColumn<QByteArray>("before");
        const QByteArray large = noise(3000000);
        for (const char* const how : {"shorter", "longer", "other text", "other text, old time", "replaced"}) {
            QTest::newRow(how) << QByteArray(how) << large;
        }
        QTest::newRow("longer, was empty") << QByteArray("longer") << QByteArray();
    }

    void aFileThatChanges()
    {
        QFETCH(QByteArray, how);
        QFETCH(QByteArray, before);
        const QByteArray file = at("Projects/file");
        QVERIFY(putFolder(at("Projects")) && put(file, before) && setTime(file, 1'000'000'000));
        std::atomic<bool> isChanged = false;
        // Before the last part. The archive has the others already.
        FileCalls::setHook([&, reads = 0](const Call& call) mutable {
            if (call.function != "pread" || call.folder != file || isChanged
                || ++reads * qint64(1024 * 1024) < before.size()) {
                return 0;
            }
            if (how == "shorter") {
                isChanged = ::truncate(file.constData(), before.size() - 100) == 0;
            } else if (how == "longer") {
                isChanged = put(file, before + "more");
            } else if (how == "replaced") {
                isChanged = putAnother(file, before);
            } else {
                const int open = ::open(file.constData(), O_WRONLY | O_CLOEXEC);
                isChanged = ::pwrite(open, "other", 5, 0) == 5;
                ::close(open);
                if (how.endsWith("old time")) {
                    isChanged = isChanged && setTime(file, 1'000'000'000);
                }
            }
            return 0;
        });
        QVERIFY(FileCalls::waitForALaterTime(from(), file));
        const FileActionResult result = pack({"Projects"});
        QVERIFY(isChanged);
        ENDS(result, ChangedSince);
        QCOMPARE(result.failures.value(0).fileName, QByteArray("Projects"));
        QVERIFY2(result.reason.contains(QLatin1String("Projects/file")), qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"Projects"});
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// Some file systems tell a size that is too small. The archive would then have only a part.
    void aFileThatIsLongerThanItsSize_data()
    {
        QTest::addColumn<quint64>("size");
        QTest::newRow("no size") << quint64(0);
        QTest::newRow("too small") << quint64(4);
    }

    void aFileThatIsLongerThanItsSize()
    {
        QFETCH(quint64, size);
        QVERIFY(put(at("a"), "content"));
        FileCalls::setStat([size, file = at("a")](const QByteArray& path, struct statx& info) {
            if (path == file) {
                info.stx_size = size;
            }
        });
        ENDS(pack({"a"}), ChangedSince);
        QCOMPARE(names(desktop()), List{"a"});
    }

    void aFileThatGoes_data()
    {
        QTest::addColumn<bool>("isSeen");
        QTest::newRow("the disk shows the folder") << true;
        QTest::newRow("the disk does not show it") << false; // it can be there
    }

    void aFileThatGoes()
    {
        QFETCH(const bool, isSeen);
        QVERIFY(putFolder(at("Projects")) && put(at("Projects/a"), "a") && put(at("Projects/b"), "b"));
        // The list of the folder has both names, and nobody knows their order.
        FileCalls::setHook([isSeen, isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "pread") {
                isDone = ::unlink(at(call.folder.endsWith("/a") ? "Projects/b" : "Projects/a").constData()) == 0;
            }
            return isDone && !isSeen && call.function == "statx" && call.from == "Projects" ? EIO : 0;
        });
        // The user still sees the folder, so it is not the entry that is missing.
        const FileActionResult result = pack({"Projects"});
        ENDS(result, ChangedSince);
        QCOMPARE(result.failures.value(0).fileName, QByteArray("Projects"));
        QVERIFY2(result.reason.contains(QLatin1String("another program changed \"Projects/")),
                 qPrintable(result.reason));
        QCOMPARE(names(desktop()), List{"Projects"});
    }

    /// Each call that brings the archive to the disk can fail. The disk is full, or it is broken.
    void aDiskThatFails_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("before");
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("no new file") << QByteArray("openat") << 0 << EROFS << FileActionError::ReadOnlyDisk;
        QTest::newRow("first write") << QByteArray("write") << 0 << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("a later write") << QByteArray("write") << 4 << EDQUOT << FileActionError::DiskFull;
        QTest::newRow("last write") << QByteArray("write") << -1 << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("to the disk") << QByteArray("fsync") << 0 << EIO << FileActionError::OtherError;
        QTest::newRow("to the full disk") << QByteArray("fsync") << 0 << ENOSPC << FileActionError::DiskFull;
        QTest::newRow("close") << QByteArray("close") << 0 << EDQUOT << FileActionError::DiskFull;
    }

    void aDiskThatFails()
    {
        QFETCH(QByteArray, function);
        QFETCH(int, before);
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(putProjects());
        std::atomic<int> calls = 0;
        std::atomic<int> failsAt = before;
        std::atomic<bool> hasFailed = false;
        std::atomic<bool> hasName = false;
        std::atomic<int> laterWrites = 0;
        FileCalls::setHook([&](const Call& call) {
            hasName = hasName || call.to == "Projects.zip";
            laterWrites += hasFailed && call.function == "write" && isPart(call.folder) ? 1 : 0;
            const bool isIt =
                call.function == function && (function == "openat" ? makesPart(call) : isPart(call.folder));
            if (isIt && calls++ == failsAt) {
                hasFailed = true;
                return error;
            }
            return 0;
        });
        if (before < 0) { // the first archive tells how many calls there are
            ENDS(pack({"Projects"}), NoError);
            clear(at("Projects.zip"));
            failsAt = calls - 1;
            calls = 0;
            hasName = false;
            m_actions = std::make_unique<Session>(); // with no undo step
        }
        const FileActionResult result = pack({"Projects"});
        QVERIFY(hasFailed);
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        QVERIFY(!hasName); // it never had the name, also not for a moment
        QCOMPARE(laterWrites.load(), 0);
        QCOMPARE(result.failures.size(), 1);
        QCOMPARE(result.failures.constFirst().fileName, QByteArray("Projects.zip"));
        QVERIFY2(result.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(result.reason));
        QVERIFY(result.fileNames.isEmpty() && result.hiddenNames.isEmpty());
        QCOMPARE(names(desktop()), List{"Projects"});
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// The content is on the disk before the name is there. Else a power cut could leave an empty
    /// "Projects.zip".
    void theNameComesLast()
    {
        QVERIFY(putProjects());
        List steps;
        FileCalls::setHook([&steps](const Call& call) {
            const bool isFile = (call.function == "write" || call.function == "fsync" || call.function == "close")
                && isPart(call.folder);
            if ((isFile || call.to == "Projects.zip") && (steps.isEmpty() || steps.constLast() != call.function)) {
                steps.append(call.function);
            }
            return 0;
        });
        ENDS(pack({"Projects"}), NoError);
        QCOMPARE(steps, (List{"write", "fsync", "close", "renameat2"}));
    }

    /// During the work, there is only a hidden part, which no other user can read. A crash leaves
    /// just that, and no program takes it for an archive.
    void stoppedOrEnded_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<bool>("isEnd");
        for (const char* const function : {"pread", "write", "fsync"}) {
            QTest::addRow("cancel at %s", function) << QByteArray(function) << false;
            QTest::addRow("end of the program at %s", function) << QByteArray(function) << true;
        }
    }

    void stoppedOrEnded()
    {
        QFETCH(QByteArray, function);
        QFETCH(bool, isEnd);
        QVERIFY(putProjects());
        Gate gate;
        gate.hold([function](const Call& call) {
            return call.function == function && (function == "pread" || isPart(call.folder));
        });
        const quint64 id = start({"Projects"});
        const bool isReached = waitFor(gate.reached);
        const List during = names(desktop());
        // At fsync(), all of it is written.
        const bool isIncomplete = function != "fsync";
        const mode_t mode = modeOf(at(during.value(0))) & 0777;
        const bool isArchive = isIncomplete && readZip(at(during.value(0))).isOk;
        if (isEnd) {
            m_actions.reset(); // waits 500 ms for the held one
        } else {
            (*m_actions)->cancel(id);
        }
        gate.goOn.release();
        QVERIFY(isReached);
        QCOMPARE(during.size(), 2);
        QVERIFY(isHidden(during.constFirst()) && !isArchive);
        QVERIFY(!isIncomplete || mode == 0600);
        if (isEnd) {
            QVERIFY(FileCalls::waitForThreads());
        } else {
            const FileActionResult result = wait(id);
            ENDS(result, Canceled);
            QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
        }
        QCOMPARE(names(desktop()), List{"Projects"});
    }

    /// A stop waits for one part of a file, and not for the file. After it, the hidden part gets nothing
    /// more, so it never has the list that makes it an archive.
    void aStopIsAtOnce()
    {
        QVERIFY(put(at("large"), QByteArray(8 * 1024 * 1024, 'x')));
        QSemaphore reached;
        QSemaphore goOn;
        std::atomic<int> reads = 0;
        std::atomic<int> writes = 0;
        FileCalls::setHook([&](const Call& call) {
            if (call.function == "pread" && ++reads == 1) {
                reached.release();
                goOn.acquire();
            }
            writes += call.function == "write" && isPart(call.folder) ? 1 : 0;
            return 0;
        });
        const quint64 id = start({"large"});
        const bool isReached = waitFor(reached);
        (*m_actions)->cancel(id);
        goOn.release();
        const FileActionResult result = wait(id);
        FileCalls::setHook({});
        QVERIFY(isReached);
        ENDS(result, Canceled);
        QCOMPARE(reads.load(), 1);
        QCOMPARE(writes.load(), 0);
        QCOMPARE(names(desktop()), List{"large"});
    }

    void theDesktopGoesAway()
    {
        QVERIFY(putProjects());
        std::atomic<bool> isMoved = false;
        FileCalls::setHook([&isMoved](const Call& call) {
            if (!isMoved && call.function == "fsync") {
                isMoved = ::rename(desktop().constData(), QByteArray(root() + "/gone").constData()) == 0
                    && putFolder(desktop());
            }
            return 0;
        });
        const FileActionResult result = pack({"Projects"});
        QVERIFY(isMoved);
        ENDS(result, FolderUnusable);
        QCOMPARE(result.failures.value(0).targetFolder, TargetFolder::Moved);
        QCOMPARE(names(desktop()), List());
        QCOMPARE(names(root() + "/gone"), List{"Projects"});
    }

    /// The disk refuses to take the part away, so the result names it.
    void aPartThatStays()
    {
        QVERIFY(putProjects());
        FileCalls::setHook([](const Call& call) {
            return call.function == "fsync" ? EIO : call.function == "unlinkat" ? EACCES : 0;
        });
        const FileActionResult result = pack({"Projects"});
        ENDS(result, OtherError);
        QCOMPARE(result.hiddenNames.size(), 1);
        QCOMPARE(result.failures.value(0).hiddenNames, result.hiddenNames);
        QVERIFY(!result.reason.contains(QLatin1String("Nothing changed")));
        QCOMPARE(names(desktop()), (List{result.hiddenNames.constFirst(), "Projects"}));
    }

    // ── The files that the user saw ────────────────────────────────────────

    void anotherFile_data()
    {
        QTest::addColumn<QByteArray>("when");
        QTest::newRow("before the call") << QByteArray("before");
        QTest::newRow("after the count") << QByteArray("later");
        QTest::newRow("no id") << QByteArray("no id");
    }

    void anotherFile()
    {
        QFETCH(QByteArray, when);
        QVERIFY(put(at("a"), "a") && put(at("b"), "b"));
        const List list = {"a", "b"};
        const QStringList ids = when == "no id" ? QStringList() : idsOf(list);
        if (when == "before") {
            QVERIFY(putAnother(at("b"), "secret"));
        }
        std::atomic<bool> isMade = false;
        FileCalls::setHook([&isMade, when](const Call& call) {
            if (makesPart(call) && !isMade.exchange(true) && when == "later") {
                putAnother(at("b"), "secret");
            }
            return 0;
        });
        const FileActionResult result = wait((*m_actions)->pack(list, ids, kZip));
        ENDS(result, ChangedSince);
        QCOMPARE(isMade.load(), when == "later"); // else nothing is written before the answer
        QCOMPARE(result.failures.value(0).fileName, QByteArray(when == "no id" ? "a" : "b"));
        QCOMPARE(names(desktop()), list);
    }

    void aMissingFile()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b"));
        const QStringList ids = idsOf({"a", "b"});
        clear(at("b"));
        const FileActionResult result = wait((*m_actions)->pack({"a", "b"}, ids, kZip));
        ENDS(result, SourceMissing);
        QCOMPARE(result.failures.value(0).fileName, QByteArray("b"));
        QCOMPARE(names(desktop()), List{"a"});
    }

    /// A line break or a direction mark in a name cannot change how the reason looks.
    void aReasonShowsNamesSafely()
    {
        const QString name = QStringLiteral("a\u202e\n.zip");
        const QByteArray missing("b\xe2\x80\xae\n");
        const FileActionResult result = pack({missing}, name);
        ENDS(result, SourceMissing);
        QVERIFY2(!result.reason.contains(QChar(0x202E)) && !result.reason.contains(u'\n'), qPrintable(result.reason));
        QCOMPARE(result.failures.value(0).fileName, missing);
    }

    void aPathIsNoName()
    {
        QVERIFY(put(from("a"), "a"));
        ENDS(pack({from("a")}), InvalidName);
        ENDS(pack({".."}), InvalidName);
        QCOMPARE(names(desktop()), List());
    }

    void aNameThatComesTwice()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b"));
        ENDS(pack({"a", "b", "a"}), NoError);
        const Zip zip = readZip(at("Projects.zip"));
        QVERIFY(zip.isOk);
        QCOMPARE(zip.count, qint64(2));
        QCOMPARE(zip.names(), (List{"a", "b"}));
    }

    /// Nobody knows which of the two files the user saw.
    void aNameWithTwoIds()
    {
        QVERIFY(put(at("a"), "a") && put(at("b"), "b"));
        const QString a = idOf("a");
        const QString b = idOf("b");
        for (const QStringList& ids : {QStringList{a, b, b}, QStringList{b, b, a}}) {
            const FileActionResult result = wait((*m_actions)->pack({"a", "b", "a"}, ids, kZip));
            ENDS(result, ChangedSince);
            QCOMPARE(result.failures.value(0).fileName, QByteArray("a"));
            QCOMPARE(names(desktop()), (List{"a", "b"}));
        }
    }

    void nothingToPack()
    {
        const FileActionResult result = pack({});
        ENDS(result, NoError);
        QVERIFY(result.fileNames.isEmpty() && !(*m_actions)->canUndo());
        QCOMPARE(names(desktop()), List());
    }

    // ── The rights of the archive ──────────────────────────────────────────

    /// Nobody can read in the archive what he cannot read in its place.
    void whoCanReadTheArchive_data()
    {
        QTest::addColumn<int>("folder");
        QTest::addColumn<int>("file");
        QTest::addColumn<int>("archive");
        QTest::newRow("all") << 0755 << 0644 << 0644;
        QTest::newRow("private file") << 0755 << 0600 << 0600;
        QTest::newRow("private folder") << 0700 << 0644 << 0600;
        QTest::newRow("no right to write") << 0555 << 0444 << 0644;
        QTest::newRow("no right to search the folder") << 0744 << 0644 << 0600;
        QTest::newRow("no right to list the folder") << 0711 << 0644 << 0600;
        QTest::newRow("only the group") << 0750 << 0644 << 0640;
    }

    void whoCanReadTheArchive()
    {
        QFETCH(int, folder);
        QFETCH(int, file);
        QFETCH(int, archive);
        const mode_t before = ::umask(022);
        const auto reset = qScopeGuard([before] {
            ::umask(before);
        });
        QVERIFY(putFolder(at("Projects")) && put(at("Projects/a"), "a"));
        QVERIFY(::chmod(at("Projects/a").constData(), mode_t(file)) == 0
                && ::chmod(at("Projects").constData(), mode_t(folder)) == 0);
        ENDS(pack({"Projects"}), NoError);
        QCOMPARE(modeOf(at("Projects.zip")) & 07777, mode_t(hasNamelessFiles() ? archive : 0600));
    }

    /// The user takes the rights away while a file in the folder is read.
    void aFolderThatGetsPrivate()
    {
        const mode_t before = ::umask(022);
        const auto reset = qScopeGuard([before] {
            ::umask(before);
        });
        QVERIFY(putFolder(at("Projects/sub"), 0755) && put(at("Projects/sub/a"), "a"));
        QVERIFY(::chmod(at("Projects").constData(), 0755) == 0 && ::chmod(at("Projects/sub/a").constData(), 0644) == 0);
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "pread") {
                isDone = ::chmod(at("Projects/sub").constData(), 0700) == 0;
            }
            return 0;
        });
        ENDS(pack({"Projects"}), NoError);
        QCOMPARE(modeOf(at("Projects/sub")) & 0777, mode_t(0700));
        QCOMPARE(modeOf(at("Projects.zip")) & 07777, mode_t(0600));
    }

    /// Who opens a file can read it also after a change of its rights. So the part is private from its
    /// first moment, and not only when it gets its content.
    void thePartIsPrivateAtOnce()
    {
        const mode_t before = ::umask(0);
        const auto reset = qScopeGuard([before] {
            ::umask(before);
        });
        QVERIFY(put(at("a"), "a") && ::chmod(at("a").constData(), 0666) == 0);
        QList<mode_t> modes;
        FileCalls::setHook([&modes](const Call& call) {
            if (isHidden(call.from) || isPart(call.folder)) {
                const QByteArray path = isPart(call.folder) ? call.folder : call.folder + '/' + call.from;
                modes.append(modeOf(path) & 0777);
            }
            return call.function == "write" ? EIO : 0; // before the archive gets its rights
        });
        const FileActionResult failed = pack({"a"});
        FileCalls::setHook({});
        ENDS(failed, OtherError);
        QVERIFY2(failed.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(failed.reason));
        QVERIFY(modes.size() > 1);
        for (const mode_t mode : std::as_const(modes)) {
            QVERIFY(mode == 0600 || mode == 0); // 0 after its removal
        }
        ENDS(pack({"a"}), NoError);
        QCOMPARE(modeOf(at("Projects.zip")) & 07777, mode_t(hasNamelessFiles() ? 0666 : 0600));
    }

    /// A file that was moved into the folder has no access list, and so it is closed for a user of the
    /// list of the folder. The archive gets that list, and it must not open the file for that user.
    void aFolderWithADefaultAccessList()
    {
        constexpr const char* name = "system.posix_acl_default";
        QVERIFY(put(at("a"), "a") && ::chmod(at("a").constData(), 0640) == 0);
        const QByteArray list = defaultAccessList();
        if (::setxattr(desktop().constData(), name, list.constData(), size_t(list.size()), 0) != 0) {
            QVERIFY2(errno == EOPNOTSUPP, qPrintable(qt_error_string(errno)));
            QSKIP("this disk has no access lists");
        }
        const auto reset = qScopeGuard([] {
            ::removexattr(desktop().constData(), name);
        });
        ENDS(pack({"a"}), NoError);
        QVERIFY(::getxattr(at("Projects.zip").constData(), "system.posix_acl_access", nullptr, 0) > 0);
        QCOMPARE(modeOf(at("Projects.zip")) & 07777, mode_t(0600)); // the bits of the group limit the list
    }

    /// Nothing tells the rights of a new file there.
    void aDiskWithNoNamelessFiles()
    {
        QVERIFY(put(at("a"), "a") && ::chmod(at("a").constData(), 0644) == 0);
        bool isAsked = false;
        FileCalls::setHook([&isAsked](const Call& call) {
            const bool isIt = call.function == "openat" && (call.flags & O_TMPFILE) == O_TMPFILE;
            isAsked = isAsked || isIt;
            return isIt ? EOPNOTSUPP : 0;
        });
        ENDS(pack({"a"}), NoError);
        QVERIFY(isAsked);
        QCOMPARE(modeOf(at("Projects.zip")) & 07777, mode_t(0600));
    }

    void aFaultOfTheRights_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<FileActionError>("expected");
        QTest::newRow("a disk with no rights") << EPERM << FileActionError::NoError;
        QTest::newRow("a fault") << EIO << FileActionError::OtherError;
    }

    void aFaultOfTheRights()
    {
        QFETCH(int, error);
        QFETCH(FileActionError, expected);
        QVERIFY(put(at("a"), "a"));
        bool isAsked = false;
        FileCalls::setHook([&isAsked, error](const Call& call) {
            const bool isIt = call.function == "fchmod" && isPart(call.folder);
            isAsked = isAsked || isIt;
            return isIt ? error : 0;
        });
        const FileActionResult result = pack({"a"});
        QVERIFY(isAsked);
        QVERIFY2(result.error == expected, qPrintable(result.reason));
        if (expected != FileActionError::NoError) {
            QVERIFY2(result.reason.endsWith(QLatin1String("Nothing changed")), qPrintable(result.reason));
        }
        QCOMPARE(names(desktop()), expected == FileActionError::NoError ? (List{"Projects.zip", "a"}) : List{"a"});
    }

    // ── Undo and progress ──────────────────────────────────────────────────

    void undoMovesItToTheTrash()
    {
        QVERIFY(put(at("a"), "a"));
        ENDS(pack({"a"}), NoError);
        QCOMPARE((*m_actions)->undoAction(), FileAction::Pack);
        const FileActionResult result = wait((*m_actions)->undo());
        ENDS(result, NoError);
        QVERIFY(result.isUndo);
        QCOMPARE(result.action, FileAction::Pack);
        QCOMPARE(result.fileNames, List{"Projects.zip"});
        QCOMPARE(names(desktop()), List{"a"});
        QVERIFY(readZip(trashed("Projects.zip")).isOk);
        QVERIFY(!(*m_actions)->canUndo());
    }

    void undoLeavesAChangedArchive_data()
    {
        QTest::addColumn<bool>("isAnother");
        QTest::newRow("changed") << false;
        QTest::newRow("another file") << true;
    }

    void undoLeavesAChangedArchive()
    {
        QFETCH(bool, isAnother);
        QVERIFY(put(at("a"), "a"));
        ENDS(pack({"a"}), NoError);
        const QByteArray text = content(at("Projects.zip")) + "more";
        QVERIFY(isAnother ? putAnother(at("Projects.zip"), text) : put(at("Projects.zip"), text));
        ENDS(wait((*m_actions)->undo()), ChangedSince);
        QCOMPARE(content(at("Projects.zip")), text);
        QCOMPARE(names(trash() + "/files"), List());
    }

    void progressTellsBytesAndEntries()
    {
        QVERIFY(putFolder(at("Projects")) && put(at("Projects/x\n"), QByteArray(5000, 'x'))
                && putLink(at("Projects/l"), "x") && put(at("a"), QByteArray(700, 'a')));
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        const quint64 id = start({"Projects", "a"});
        ENDS(wait(id), NoError);
        QVERIFY(progress.size() >= 2);
        const auto first = progress.first().at(0).value<FileTransferProgress>();
        QVERIFY(first.id == id && !first.isTotalKnown);
        const auto last = progress.last().at(0).value<FileTransferProgress>();
        QVERIFY(last.isTotalKnown);
        QCOMPARE(last.bytesTotal, quint64(5700));
        QCOMPARE(last.bytesDone, quint64(5700));
        QCOMPARE(last.bytesCopied, quint64(5700));
        QCOMPARE(last.entriesTotal, quint64(4));
        QCOMPARE(last.entriesDone, quint64(4));
    }

    /// A large file tells its bytes during the work, and not only at its end.
    void progressGoesOnInAFile()
    {
        constexpr quint64 size = 4 * 1024 * 1024;
        QVERIFY(put(at("large"), QByteArray(size, 'x')));
        FileCalls::setHook([reads = 0](const Call& call) mutable {
            if (call.function == "pread" && ++reads == 2) {
                QThread::msleep(150); // more than the shortest time between two signals
            }
            return 0;
        });
        QSignalSpy progress(&*m_actions->actions, &FileActions::transferProgress);
        ENDS(pack({"large"}), NoError);
        const bool isBetween = std::ranges::any_of(progress, [](const QVariantList& signal) {
            const quint64 done = signal.at(0).value<FileTransferProgress>().bytesDone;
            return done > 0 && done < size;
        });
        QVERIFY(isBetween);
    }

    /// The main thread and the other actions go on during the work.
    void otherActionsGoOn()
    {
        QVERIFY(putProjects());
        Gate gate;
        gate.hold([](const Call& call) {
            return call.function == "write" && isPart(call.folder);
        });
        const quint64 id = start({"Projects"});
        const bool isReached = waitFor(gate.reached);
        const FileActionResult other = wait((*m_actions)->makeFolder(QStringLiteral("New")));
        const bool isEarly = !m_actions->actions.hasEnded(id);
        gate.goOn.release();
        QVERIFY(isReached && isEarly);
        ENDS(other, NoError);
        ENDS(wait(id), NoError);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    QCoreApplication app(argc, argv);
    PackTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_pack.moc"
