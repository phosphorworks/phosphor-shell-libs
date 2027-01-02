// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The type, the rights and the size for a dialog, and that an ended read says nothing any more.

#include "transfertest.h"

#include <PhosphorServiceFiles/FileProperties.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMimeDatabase>
#include <QMimeType>
#include <QScopeGuard>

#include <algorithm>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using namespace TransferTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

QString commentOf(const QString& type)
{
    return QMimeDatabase().mimeTypeForName(type).comment();
}

/// Before the first use of the MIME database, because Qt looks for new types only now and then.
bool addTypeWithNoName()
{
    const QString folder = qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/mime/packages");
    QFile file(folder + QStringLiteral("/no-name.xml"));
    const QByteArray xml =
        "<?xml version='1.0' encoding='UTF-8'?>"
        "<mime-info xmlns='http://www.freedesktop.org/standards/shared-mime-info'>"
        "<mime-type type='application/x-no-name'><glob pattern='*.noname'/></mime-type>"
        "</mime-info>";
    return QDir().mkpath(folder) && file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size();
}

/// Each thread has ended, and so each signal is here.
#define ALL_END() QTRY_VERIFY_WITH_TIMEOUT(!FileCalls::isBusy(), kTimeoutMs)

} // namespace

/// Holds each look at the entries with this name. Not in the unnamed namespace, because lambdas of the test class
/// capture its parts, and GCC warns then in a unity build.
struct Hold
{
    struct Stop
    {
        QSemaphore reached;
        QSemaphore goOn;
        /// The looks at the entry that counts.
        std::atomic<int> looks = 0;
    };
    const std::shared_ptr<Stop> stop = std::make_shared<Stop>();

    explicit Hold(const QByteArray& name, const QByteArray& counted = {})
    {
        FileCalls::setHook([stop = stop, name, counted](const Call& call) {
            if (call.function == "statx" && !counted.isEmpty() && call.from == counted) {
                ++stop->looks;
            }
            if (call.function == "statx" && call.from == name) {
                stop->reached.release();
                stop->goOn.acquire();
            }
            return 0;
        });
    }
    ~Hold()
    {
        letGo();
    }
    Q_DISABLE_COPY_MOVE(Hold)

    void letGo() const
    {
        stop->goOn.release(1000);
    }
    [[nodiscard]] bool isReached(int times = 1) const
    {
        return stop->reached.tryAcquire(times, kTimeoutMs);
    }
};

class FilePropertiesTest : public QObject
{
    Q_OBJECT

    /// The object, and all that it said.
    struct Reader
    {
        FileProperties files;
        QList<FilePropertiesResult> results;
        QList<std::pair<quint64, quint64>> sizes;
        QList<quint64> withNoSize;

        Reader()
        {
            files.setFolder(QFile::decodeName(desktop()));
            QObject::connect(&files, &FileProperties::found, &files, [this](const FilePropertiesResult& result) {
                results.append(result);
            });
            QObject::connect(&files, &FileProperties::sized, &files, [this](quint64 id, quint64 size) {
                sizes.append({id, size});
            });
            QObject::connect(&files, &FileProperties::unsized, &files, [this](quint64 id) {
                withNoSize.append(id);
            });
        }
        quint64 read(const List& names)
        {
            return files.read(names, idsOf(names));
        }
    };
    std::unique_ptr<Reader> m_reader;

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        clear(from());
        s_guard->resetDesktop();
        QVERIFY(putFolder(from()));
        m_reader = std::make_unique<Reader>();
    }
    void cleanup()
    {
        m_reader.reset();
        FileCalls::end();
        clear(from());
    }

    void theType_data()
    {
        QTest::addColumn<List>("names");
        QTest::addColumn<QString>("type");
        QTest::newRow("text") << List{"a.txt"} << QStringLiteral("text/plain");
        QTest::newRow("by its content") << List{"picture"} << QStringLiteral("image/png");
        QTest::newRow("folder") << List{"Folder"} << QStringLiteral("inode/directory");
        QTest::newRow("pipe") << List{"pipe"} << QStringLiteral("inode/fifo");
        QTest::newRow("link") << List{"link"} << QString();
        QTest::newRow("two of one type") << List{"a.txt", "b.txt"} << QStringLiteral("text/plain");
        QTest::newRow("two types") << List{"a.txt", "picture"} << QString();
        // The third one is as the first one, but they still have more than one type.
        QTest::newRow("two types of three") << List{"a.txt", "picture", "b.txt"} << QString();
    }
    void theType()
    {
        QFETCH(List, names);
        QFETCH(QString, type);
        QVERIFY(put(at("a.txt"), "a") && put(at("b.txt"), "b") && putFolder(at("Folder")));
        QVERIFY(put(at("picture"), QByteArray("\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16)) && putLink(at("link"), "a.txt"));
        QVERIFY(::mkfifo(at("pipe").constData(), 0600) == 0);
        const quint64 id = m_reader->read(names);
        QVERIFY(m_reader->results.isEmpty()); // not inside of the call
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        const FilePropertiesResult& result = m_reader->results.constFirst();
        QCOMPARE(result.id, id);
        QCOMPARE(result.error, FileActionError::NoError);
        QCOMPARE(result.typeText, type.isEmpty() ? QString() : commentOf(type));
        QVERIFY(type.isEmpty() || !result.typeText.isEmpty());
    }

    /// Qt gives the identifier of a type with no comment, and that is not a text for the user.
    void aTypeWithNoName()
    {
        const QMimeType type = QMimeDatabase().mimeTypeForName(QStringLiteral("application/x-no-name"));
        QVERIFY(type.isValid());
        QCOMPARE(type.comment(), type.name());
        QVERIFY(put(at("a.noname"), "a"));
        m_reader->read({"a.noname"});
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        QCOMPARE(m_reader->results.constFirst().error, FileActionError::NoError);
        QCOMPARE(m_reader->results.constFirst().typeText, QString());
    }

    void theRights_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<bool>("canRead");
        QTest::addColumn<bool>("canChange");
        QTest::newRow("file") << 0600 << false << true << true;
        QTest::newRow("file, read only") << 0400 << false << true << false;
        QTest::newRow("file, write only") << 0200 << false << false << true;
        QTest::newRow("file, none") << 0000 << false << false << false;
        QTest::newRow("folder") << 0700 << true << true << true;
        QTest::newRow("folder, read only") << 0500 << true << true << false;
        QTest::newRow("folder, no way in") << 0600 << true << false << false;
    }
    void theRights()
    {
        QFETCH(int, mode);
        QFETCH(bool, isFolder);
        QFETCH(bool, canRead);
        QFETCH(bool, canChange);
        if (::geteuid() == 0 && !(canRead && canChange)) {
            QSKIP("root has each right");
        }
        QVERIFY(isFolder ? putFolder(at("x")) : put(at("x"), "text"));
        QVERIFY(::chmod(at("x").constData(), mode_t(mode)) == 0);
        QVERIFY(put(at("free"), "text"));
        // Together with a file that the user can read and change, the weaker rights count.
        for (const List& names : {List{"x"}, List{"x", "free"}, List{"free", "x"}}) {
            m_reader->results.clear();
            m_reader->read(names);
            ALL_END();
            QCOMPARE(m_reader->results.size(), 1);
            const FilePropertiesResult& result = m_reader->results.constFirst();
            QVERIFY(result.isAccessKnown);
            QCOMPARE(result.canRead, canRead);
            QCOMPARE(result.canChange, canChange);
        }
        QVERIFY(::chmod(at("x").constData(), 0700) == 0);
    }

    /// The rights of a link are not those of its target, and nobody follows it.
    void aLinkHasNoRightsAndNoSize()
    {
        QVERIFY(put(at("a"), "text") && putLink(at("link"), "a") && putLink(at("gone"), "nothing"));
        for (const List& names : {List{"link"}, List{"gone"}, List{"a", "link"}, List{"link", "a"}}) {
            m_reader->results.clear();
            m_reader->withNoSize.clear();
            const quint64 id = m_reader->read(names);
            ALL_END();
            QCOMPARE(m_reader->results.size(), 1);
            QCOMPARE(m_reader->withNoSize, QList{id});
            QCOMPARE(m_reader->results.constFirst().error, FileActionError::NoError);
            QVERIFY(!m_reader->results.constFirst().isAccessKnown);
            QVERIFY(!m_reader->results.constFirst().canRead && !m_reader->results.constFirst().canChange);
        }
        QVERIFY(m_reader->sizes.isEmpty());
    }

    void theSize_data()
    {
        QTest::addColumn<List>("names");
        QTest::addColumn<quint64>("size");
        QTest::newRow("file") << List{"four"} << quint64(4);
        QTest::newRow("empty file") << List{"empty"} << quint64(0);
        QTest::newRow("empty folder") << List{"none"} << quint64(0);
        QTest::newRow("folder") << List{"Folder"} << quint64(1 + 22 + 333);
        QTest::newRow("several") << List{"four", "Folder", "none"} << quint64(4 + 1 + 22 + 333);
        QTest::newRow("two names in one folder") << List{"Names"} << quint64(5);
        QTest::newRow("two names in two entries") << List{"Names", "third name"} << quint64(5);
        QTest::newRow("one of the names") << List{"third name"} << quint64(5);
    }
    void theSize()
    {
        QFETCH(List, names);
        QFETCH(quint64, size);
        QVERIFY(put(at("four"), "1234") && put(at("empty")) && putFolder(at("none")));
        QVERIFY(putFolder(at("Folder/in/deep")) && put(at("Folder/one"), "1")
                && put(at("Folder/in/.hidden"), QByteArray(22, 'x'))
                && put(at("Folder/in/deep/more"), QByteArray(333, 'x')));
        QVERIFY(put(from("far"), QByteArray(9000, 'x')) && putLink(at("Folder/in/link"), from("far"))
                && putLink(at("Folder/link to a folder"), from()));
        QVERIFY(putFolder(at("Names")) && put(at("Names/first"), "12345"));
        QVERIFY(::link(at("Names/first").constData(), at("Names/second").constData()) == 0
                && ::link(at("Names/first").constData(), at("third name").constData()) == 0);
        const quint64 id = m_reader->read(names);
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        QCOMPARE(m_reader->sizes, (QList<std::pair<quint64, quint64>>{{id, size}}));
        QVERIFY(m_reader->withNoSize.isEmpty());
    }

    void noSizeOfAPart_data()
    {
        QTest::addColumn<List>("names");
        QTest::newRow("the folder alone") << List{"Folder"};
        QTest::newRow("the first one") << List{"Folder", "file"};
        QTest::newRow("the last one") << List{"file", "Folder"};
    }
    void noSizeOfAPart()
    {
        QFETCH(List, names);
        QVERIFY(putFolder(at("Folder/in")) && put(at("Folder/in/file"), "text") && put(at("file"), "text"));
        const auto hasNoSize = [&] {
            m_reader->results.clear();
            m_reader->withNoSize.clear();
            const quint64 id = m_reader->read(names);
            return QTest::qWaitFor(
                       [] {
                           return !FileCalls::isBusy();
                       },
                       kTimeoutMs)
                && m_reader->results.size() == 1 && m_reader->results.constFirst().error == FileActionError::NoError
                && m_reader->sizes.isEmpty() && m_reader->withNoSize == QList{id};
        };
        FileCalls::setHook([](const Call& call) {
            return call.function == "openat" && call.from == "in" ? EACCES : 0;
        });
        QVERIFY(hasNoSize());
        FileCalls::setHook({});
        FileCalls::setDisks({{at("Folder/in"), 77}});
        QVERIFY(hasNoSize());
        // A mount can be on a file too.
        FileCalls::setDisks({{at("Folder/in/file"), 77}});
        QVERIFY(hasNoSize());
        FileCalls::setDisks({});
        // A disk that the kernel mounts when somebody goes in. The look at it must not do that.
        FileCalls::setStat([](const QByteArray& path, struct statx& info) {
            if (path == at("Folder/in")) {
                info.stx_attributes |= STATX_ATTR_AUTOMOUNT;
            }
        });
        std::atomic<bool> isOpened = false;
        std::atomic<bool> canMount = false;
        FileCalls::setHook([&](const Call& call) {
            isOpened = isOpened || (call.function == "openat" && call.from == "in");
            canMount =
                canMount || (call.function == "statx" && call.from == "in" && (call.flags & AT_NO_AUTOMOUNT) == 0);
            return 0;
        });
        QVERIFY(hasNoSize());
        QVERIFY(!isOpened && !canMount);
    }

    void anotherEntry_data()
    {
        QTest::addColumn<List>("names");
        QTest::addColumn<QStringList>("ids");
        QTest::addColumn<FileActionError>("error");
        const QString other = QStringLiteral("other");
        QTest::newRow("another file") << List{"a"} << QStringList{other} << FileActionError::ChangedSince;
        QTest::newRow("the second one") << List{"b", "a"} << QStringList{{}, other} << FileActionError::ChangedSince;
        QTest::newRow("no id") << List{"a"} << QStringList() << FileActionError::ChangedSince;
        QTest::newRow("gone") << List{"gone"} << QStringList{other} << FileActionError::SourceMissing;
        QTest::newRow("a path") << List{"../a"} << QStringList{other} << FileActionError::InvalidName;
        QTest::newRow("none") << List() << QStringList() << FileActionError::SourceMissing;
    }
    void anotherEntry()
    {
        QFETCH(List, names);
        QFETCH(QStringList, ids);
        QFETCH(FileActionError, error);
        QVERIFY(put(at("a"), "text") && put(at("b"), "text"));
        for (QString& id : ids) {
            id = id.isEmpty() ? idOf("b") : idOf(names.contains("b") || names.contains("a") ? "b" : "a");
        }
        const quint64 id = m_reader->files.read(names, ids);
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        const FilePropertiesResult& result = m_reader->results.constFirst();
        QCOMPARE(result.id, id);
        QCOMPARE(result.error, error);
        QVERIFY(!result.reason.isEmpty());
        QVERIFY(result.typeText.isEmpty() && !result.isAccessKnown);
        QVERIFY(m_reader->sizes.isEmpty() && m_reader->withNoSize.isEmpty());
    }

    /// Another program exchanges the file between the look at it and the read of its type.
    void anotherFileDuringTheRead()
    {
        QVERIFY(put(at("a.txt"), "text"));
        const QStringList ids = idsOf({"a.txt"});
        FileCalls::setHook([isDone = false](const Call& call) mutable {
            if (!isDone && call.function == "statx" && call.from == "a.txt") {
                isDone = true;
                putAnother(at("a.txt"), "other");
            }
            return 0;
        });
        m_reader->files.read({"a.txt"}, ids);
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        QCOMPARE(m_reader->results.constFirst().error, FileActionError::ChangedSince);
        QVERIFY(m_reader->sizes.isEmpty());
    }

    /// A link that takes the place of the file is not followed for the type.
    void aLinkDuringTheRead()
    {
        QVERIFY(put(at("picture"), "text") && put(from("far"), "text"));
        const QStringList ids = idsOf({"picture"});
        std::atomic<bool> isFollowed = false;
        FileCalls::setHook([&isFollowed](const Call& call) {
            if (call.function == "openat" && call.from == "picture") {
                if ((call.flags & O_PATH) == 0 && ::unlink(at("picture").constData()) == 0) {
                    putLink(at("picture"), from("far"));
                }
                isFollowed = isFollowed || (call.flags & O_NOFOLLOW) == 0;
            }
            return 0;
        });
        m_reader->files.read({"picture"}, ids);
        ALL_END();
        QVERIFY(!isFollowed);
        QCOMPARE(m_reader->results.size(), 1);
        QCOMPARE(m_reader->results.constFirst().error, FileActionError::ChangedSince);
    }

    /// The count of many files ends at the next one.
    void aStopBetweenTwoFiles()
    {
        QVERIFY(put(at("a"), "1") && put(at("b"), "2"));
        const auto stop = std::make_shared<Hold::Stop>();
        const auto looks = std::make_shared<std::atomic<int>>(0);
        FileCalls::setHook([stop, looks](const Call& call) {
            if (call.function == "statx" && call.from == "b") {
                ++*looks;
            } else if (call.function == "statx" && call.from == "a" && *looks > 0) {
                stop->reached.release();
                stop->goOn.acquire();
            }
            return 0;
        });
        const auto letGo = qScopeGuard([stop] {
            stop->goOn.release(1000);
        });
        m_reader->read({"a", "b"});
        QVERIFY(stop->reached.tryAcquire(1, kTimeoutMs));
        const int before = *looks;
        m_reader->files.stop();
        stop->goOn.release(1000);
        ALL_END();
        QCOMPARE(looks->load(), before);
        QVERIFY(m_reader->sizes.isEmpty() && m_reader->withNoSize.isEmpty());
    }

    void theHomeFolder()
    {
        m_reader->files.setFolder(QFile::decodeName(qgetenv("HOME")));
        m_reader->read({"Desktop"});
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        QCOMPARE(m_reader->results.constFirst().error, FileActionError::FolderUnusable);
        QCOMPARE(m_reader->results.constFirst().folderState, FolderState::HomeFolder);
    }

    void anEndedReadSaysNothing_data()
    {
        QTest::addColumn<QByteArray>("end");
        QTest::newRow("stop") << QByteArray("stop");
        QTest::newRow("new read") << QByteArray("read");
        QTest::newRow("another folder") << QByteArray("folder");
    }
    /// The read ends while it counts.
    void anEndedReadSaysNothing()
    {
        QFETCH(QByteArray, end);
        QVERIFY(putFolder(at("Folder/deep")) && put(at("Folder/deep/file"), "text") && put(at("next"), "12"));
        const Hold hold("deep");
        m_reader->read({"Folder"});
        QTRY_COMPARE_WITH_TIMEOUT(m_reader->results.size(), 1, kTimeoutMs);
        QVERIFY(hold.isReached());
        QList<std::pair<quint64, quint64>> expected;
        if (end == "stop") {
            m_reader->files.stop();
        } else if (end == "folder") {
            m_reader->files.setFolder(QFile::decodeName(from()));
        } else {
            expected = {{m_reader->read({"next"}), 2}};
            // It does not wait for the one that hangs.
            QTRY_COMPARE_WITH_TIMEOUT(m_reader->sizes, expected, kTimeoutMs);
        }
        hold.letGo();
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1 + expected.size());
        QCOMPARE(m_reader->sizes, expected);
        QVERIFY(m_reader->withNoSize.isEmpty());
    }

    /// The thread is ready, and its signals are in the queue.
    void aSignalInTheQueueIsNotToldAnyMore_data()
    {
        anEndedReadSaysNothing_data();
    }
    void aSignalInTheQueueIsNotToldAnyMore()
    {
        QFETCH(QByteArray, end);
        QVERIFY(put(at("a"), "text") && put(at("next"), "12"));
        m_reader->read({"a"});
        FileCalls::waitUntilThreadWaits("file-properties");
        QVERIFY(m_reader->results.isEmpty());
        quint64 id = 0;
        if (end == "stop") {
            m_reader->files.stop();
        } else if (end == "folder") {
            m_reader->files.setFolder(QFile::decodeName(from()));
        } else {
            id = m_reader->read({"next"});
        }
        ALL_END();
        QCOMPARE(m_reader->results.size(), id != 0 ? 1 : 0);
        QCOMPARE(m_reader->sizes.size(), id != 0 ? 1 : 0);
        QVERIFY(m_reader->withNoSize.isEmpty());
        if (id != 0) {
            QCOMPARE(m_reader->results.constFirst().id, id);
            QCOMPARE(m_reader->sizes.constFirst().first, id);
        }
    }

    /// The user closes the dialog in the answer itself.
    void aStopInTheAnswer()
    {
        QVERIFY(put(at("a"), "text"));
        connect(&m_reader->files, &FileProperties::found, this, [this] {
            m_reader->files.stop();
        });
        m_reader->read({"a"});
        ALL_END();
        QCOMPARE(m_reader->results.size(), 1);
        QVERIFY(m_reader->sizes.isEmpty());
    }

    /// With so many disks that hang, the newest read waits for a thread, and each one between says nothing.
    void manyReadsThatHang()
    {
        QVERIFY(putFolder(at("Folder/deep")) && put(at("file"), "12"));
        const Hold hold("deep");
        for (int i = 0; i < 4; ++i) {
            m_reader->read({"Folder"});
            QVERIFY(hold.isReached());
            QTRY_COMPARE_WITH_TIMEOUT(m_reader->results.size(), i + 1, kTimeoutMs);
        }
        m_reader->read({"Folder"});
        const quint64 last = m_reader->read({"file"});
        QTest::qWait(50);
        QCOMPARE(m_reader->results.size(), 4);
        QVERIFY(!hold.stop->reached.tryAcquire());
        hold.letGo();
        // All four end. Their signals start the read that waits, and then that one ends too.
        for (int i = 0; i < 2; ++i) {
            ALL_END();
            QCoreApplication::processEvents();
        }
        QCOMPARE(m_reader->sizes, (QList<std::pair<quint64, quint64>>{{last, 2}}));
        QCOMPARE(m_reader->results.size(), 5);
        QCOMPARE(m_reader->results.constLast().id, last);
        QCOMPARE(m_reader->sizes.size(), 1);
    }

    /// A stopped read that waits for a thread never begins.
    void aStopWhileTheReadWaits()
    {
        QVERIFY(putFolder(at("Folder/deep")) && put(at("file"), "12"));
        const Hold hold("deep", "file");
        for (int i = 0; i < 4; ++i) {
            m_reader->read({"Folder"});
            QVERIFY(hold.isReached());
        }
        QTRY_COMPARE_WITH_TIMEOUT(m_reader->results.size(), 1, kTimeoutMs);
        m_reader->read({"file"});
        m_reader->files.stop();
        hold.letGo();
        ALL_END();
        // The end of a thread can start the next one.
        QCoreApplication::processEvents();
        ALL_END();
        QCOMPARE(hold.stop->looks.load(), 0);
        QCOMPARE(m_reader->results.size(), 1);
        QVERIFY(m_reader->sizes.isEmpty());
    }

    void theEndOfTheObjectDoesNotWaitForADisk()
    {
        QVERIFY(putFolder(at("Folder/deep")));
        const Hold hold("deep");
        m_reader->read({"Folder"});
        QVERIFY(hold.isReached());
        QElapsedTimer timer;
        timer.start();
        m_reader.reset();
        const qint64 waited = timer.elapsed();
        hold.letGo();
        QVERIFY(FileCalls::waitForThreads());
        QVERIFY2(waited < 30000, qPrintable(QString::number(waited)));
    }

    void theFolder()
    {
        QSignalSpy changes(&m_reader->files, &FileProperties::folderChanged);
        m_reader->files.setFolder(QFile::decodeName(desktop()));
        QCOMPARE(changes.size(), 0);
        m_reader->files.setFolder(QFile::decodeName(from()));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(m_reader->files.folder(), QFile::decodeName(from()));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    if (!addTypeWithNoName()) {
        return 1;
    }
    QCoreApplication app(argc, argv);
    FilePropertiesTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_fileproperties.moc"
