// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The store of the allowed apps, in the temporary folder of FileTestGuard.

#include "approvalstore.h"
#include "filetestguard.h"
#include "systemcalls.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTest>

#include <atomic>
#include <csignal>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;

/// The key of an approval has the form of a SHA-256.
QByteArray digestOf(const QByteArray& text)
{
    return QCryptographicHash::hash(text, QCryptographicHash::Sha256);
}

QString storePath()
{
    return s_guard->home() + QLatin1String("/.local/state/test/apps/allowed.json");
}

void put(const QByteArray& content)
{
    s_guard->check(storePath());
    QVERIFY(QDir().mkpath(QFileInfo(storePath()).path()));
    QFile file(storePath());
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(content), content.size());
    QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
}

QByteArray content()
{
    QFile file(storePath());
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

} // namespace

class ApprovalStoreTest : public QObject
{
    Q_OBJECT

    const QByteArray m_a = digestOf("a");
    const QByteArray m_b = digestOf("b");

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        SystemCalls::reset();
        const QString folder = QFileInfo(storePath()).path();
        s_guard->check(folder);
        QDir(folder).removeRecursively();
    }

    void missingStoreAllowsNothing()
    {
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList());
        QCOMPARE(readApprovals(QString()).value(), QByteArrayList());
        QVERIFY(!QFile::exists(storePath()));
    }

    void givesAndTakes()
    {
        const mode_t before = ::umask(0);
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        ::umask(before);
        struct stat info{};
        QCOMPARE(::stat(QFile::encodeName(storePath()).constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, mode_t(0600));
        QCOMPARE(::stat(QFile::encodeName(QFileInfo(storePath()).path()).constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, mode_t(0700));

        QVERIFY(changeApproval(storePath(), m_b, Approval::Give));
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        QCOMPARE(readApprovals(storePath()).value(), (QByteArrayList{m_b, m_a})); // the newest is the last
        QVERIFY(changeApproval(storePath(), m_a, Approval::Take));
        QVERIFY(changeApproval(storePath(), m_a, Approval::Take));
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_b});
    }

    void storeThatOthersCanWriteAllowsNothing()
    {
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray before = content();
        const QByteArray name = QFile::encodeName(storePath());
        for (const mode_t mode : {0620, 0602, 0666}) {
            QCOMPARE(::chmod(name.constData(), mode), 0);
            const auto read = readApprovals(storePath());
            QVERIFY(!read);
            QVERIFY2(read.error().reason.contains(QLatin1String("others can write")), qPrintable(read.error().reason));
            QVERIFY(!changeApproval(storePath(), m_b, Approval::Give));
            QVERIFY(!changeApproval(storePath(), m_a, Approval::Take));
            struct stat info{};
            QCOMPARE(::stat(name.constData(), &info), 0);
            QCOMPARE(info.st_mode & 07777, mode);
            QCOMPARE(content(), before);
        }
        // Others may read it.
        QCOMPARE(::chmod(name.constData(), 0644), 0);
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_a});
    }

    void storeOfSomebodyElseAllowsNothing()
    {
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray before = content();
        SystemCalls::setUser(1234);
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_a});
        for (const uid_t owner : {uid_t(1235), uid_t(0)}) {
            SystemCalls::setFileOwner(owner);
            const auto read = readApprovals(storePath());
            const auto given = changeApproval(storePath(), m_b, Approval::Give);
            QVERIFY(!read);
            QVERIFY2(read.error().reason.contains(QLatin1String("another user")), qPrintable(read.error().reason));
            QVERIFY(!given);
            QCOMPARE(content(), before);
        }
    }

    /// Some disks give each file another owner. The first save works there, and
    /// the store then does not count.
    void savedStoreThatDoesNotCount()
    {
        SystemCalls::setFileOwner(4242);
        const auto given = changeApproval(storePath(), m_a, Approval::Give);
        QVERIFY(!content().isEmpty());
        QVERIFY(!readApprovals(storePath()));
        QVERIFY(!given);
        QVERIFY2(given.error().reason.contains(QLatin1String("another user")), qPrintable(given.error().reason));
    }

    void badStoreAllowsNothingAndStays_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("reason");
        const QByteArray digest = m_a.toHex();
        const QString damaged = QStringLiteral("damaged");
        QTest::newRow("empty") << QByteArray() << damaged;
        QTest::newRow("no JSON") << QByteArray("hello") << damaged;
        QTest::newRow("cut") << QByteArray("{\"version\": 1, \"sha256\": [\"" + digest) << damaged;
        QTest::newRow("no version") << QByteArray("{\"sha256\": [\"" + digest + "\"]}") << damaged;
        QTest::newRow("version 0") << QByteArray("{\"version\": 0, \"sha256\": [\"" + digest + "\"]}") << damaged;
        QTest::newRow("version as text") << QByteArray("{\"version\": \"1\", \"sha256\": [\"" + digest + "\"]}")
                                         << damaged;
        QTest::newRow("no list") << QByteArray("{\"version\": 1}") << damaged;
        QTest::newRow("number in the list") << QByteArray("{\"version\": 1, \"sha256\": [5]}") << damaged;
        QTest::newRow("short digest") << QByteArray("{\"version\": 1, \"sha256\": [\"" + digest + "\", \"ab\"]}")
                                      << damaged;
        QTest::newRow("digest with spaces")
            << QByteArray("{\"version\": 1, \"sha256\": [\" " + digest + "\"]}") << damaged;
        QTest::newRow("newer") << QByteArray("{\"version\": 2, \"sha256\": [\"" + digest + "\"]}")
                               << QStringLiteral("newer version");
        QTest::newRow("too large") << QByteArray("{\"version\": 1, \"sha256\": [\"" + digest + "\"]}"
                                                 + QByteArray(1024 * 1024, ' '))
                                   << QStringLiteral("cannot be read");
    }

    void badStoreAllowsNothingAndStays()
    {
        QFETCH(QByteArray, text);
        QFETCH(QString, reason);
        put(text);
        const auto read = readApprovals(storePath());
        QVERIFY(!read);
        QVERIFY2(read.error().reason.contains(reason), qPrintable(read.error().reason));
        QVERIFY(!changeApproval(storePath(), m_b, Approval::Give));
        QVERIFY(!changeApproval(storePath(), m_a, Approval::Take));
        QCOMPARE(content(), text);
    }

    void unreadableStore()
    {
        if (::geteuid() == 0) {
            QSKIP("root can read each file");
        }
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray before = content();
        const QByteArray name = QFile::encodeName(storePath());
        QCOMPARE(::chmod(name.constData(), 0), 0);
        QVERIFY(!readApprovals(storePath()));
        QVERIFY(!changeApproval(storePath(), m_b, Approval::Give));
        QCOMPARE(::chmod(name.constData(), 0600), 0);
        QCOMPARE(content(), before);
    }

    /// The number of the system is for the text that the user sees.
    void theErrorTellsTheCause()
    {
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        // The fakes act only in another thread.
        const auto later = [](auto&& call) {
            decltype(call()) result;
            std::thread([&] {
                result = call();
            }).join();
            return result;
        };
        SystemCalls::setWriteError(ENOSPC);
        const auto full = later([this] {
            return changeApproval(storePath(), m_a, Approval::Take);
        });
        SystemCalls::setWriteError(0);
        QVERIFY(!full);
        QCOMPARE(full.error().error, ENOSPC);
        SystemCalls::setOpenError(QFile::encodeName(storePath()), EACCES);
        const auto closed = later([] {
            return readApprovals(storePath());
        });
        QVERIFY(!closed);
        QCOMPARE(closed.error().error, EACCES);
        SystemCalls::reset();
        put("damaged");
        QCOMPARE(readApprovals(storePath()).error().error, 0);
    }

    void folderThatCannotBeWritten()
    {
        if (::geteuid() == 0) {
            QSKIP("root can write into each folder");
        }
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray folder = QFile::encodeName(QFileInfo(storePath()).path());
        QCOMPARE(::chmod(folder.constData(), 0500), 0);
        const auto taken = changeApproval(storePath(), m_a, Approval::Take);
        const auto made = changeApproval(QFile::decodeName(folder + "/new/store.json"), m_a, Approval::Give);
        QCOMPARE(::chmod(folder.constData(), 0700), 0);
        QVERIFY(!taken);
        QCOMPARE(taken.error().error, EACCES);
        QVERIFY(!made);
        QCOMPARE(made.error().error, EACCES);
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_a});
    }

    void storeThatIsNoFile()
    {
        QVERIFY(QDir().mkpath(storePath()));
        QVERIFY(!readApprovals(storePath()));
        QVERIFY(!changeApproval(storePath(), m_a, Approval::Give));
        QVERIFY(QDir().rmdir(storePath()));
        QCOMPARE(::mkfifo(QFile::encodeName(storePath()).constData(), 0600), 0);
        QVERIFY(!readApprovals(storePath())); // and it does not wait
    }

    void relativePathIsRefused()
    {
        QVERIFY(!changeApproval(QStringLiteral("allowed.json"), m_a, Approval::Give));
        QVERIFY(!changeApproval(QString(), m_a, Approval::Give));
        // Not even a good store in the working folder counts.
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(QFileInfo(storePath()).path()));
        const auto digests = readApprovals(QFileInfo(storePath()).fileName());
        QVERIFY(QDir::setCurrent(before));
        QVERIFY(!digests);
        QVERIFY(digests.error().reason.contains(QLatin1String("absolute")));
    }

    void fullDiskKeepsTheOldStore()
    {
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray before = content();
        rlimit old{};
        QCOMPARE(::getrlimit(RLIMIT_FSIZE, &old), 0);
        const auto handler = std::signal(SIGXFSZ, SIG_IGN);
        const rlimit none{.rlim_cur = 10, .rlim_max = old.rlim_max};
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &none), 0);
        const bool saved = changeApproval(storePath(), m_b, Approval::Give).has_value();
        ::setrlimit(RLIMIT_FSIZE, &old);
        std::signal(SIGXFSZ, handler);
        QVERIFY(!saved);
        QCOMPARE(content(), before);
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_a});
    }

    void fullStoreDropsTheOldest()
    {
        QByteArray text = "{\"version\": 1, \"sha256\": [";
        for (int i = 0; i < kMaxApprovals; ++i) {
            text += (i > 0 ? ", \"" : "\"") + digestOf(QByteArray::number(i)).toHex() + '"';
        }
        put(text + "]}");
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const auto digests = readApprovals(storePath());
        QVERIFY(digests);
        QCOMPARE(digests->size(), kMaxApprovals);
        QVERIFY(!digests->contains(digestOf("0")));
        QVERIFY(digests->contains(digestOf("1")));
        QCOMPARE(digests->constLast(), m_a);

        // An app that the user allows again is not the oldest any more.
        QVERIFY(changeApproval(storePath(), digestOf("1"), Approval::Give));
        QVERIFY(changeApproval(storePath(), m_b, Approval::Give));
        const auto later = readApprovals(storePath());
        QVERIFY(later);
        QCOMPARE(later->size(), kMaxApprovals);
        QVERIFY(later->contains(digestOf("1")));
        QVERIFY(!later->contains(digestOf("2")));
    }

    void manyWritersLoseNothing()
    {
        constexpr int writers = 4;
        constexpr int each = 15;
        std::vector<std::thread> threads;
        std::atomic<int> failures = 0;
        for (int writer = 0; writer < writers; ++writer) {
            threads.emplace_back([writer, &failures] {
                for (int i = 0; i < each; ++i) {
                    const QByteArray digest = digestOf(QByteArray::number(writer * 100 + i));
                    auto done = changeApproval(storePath(), digest, Approval::Give);
                    // On a slow disk, the others can hold the lock for too long.
                    for (int again = 0; !done && done.error().reason.contains(QLatin1String("locked")) && again < 10;
                         ++again) {
                        done = changeApproval(storePath(), digest, Approval::Give);
                    }
                    failures += done ? 0 : 1;
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
        QCOMPARE(failures.load(), 0);
        QCOMPARE(readApprovals(storePath()).value().size(), writers * each);
    }

    void lockThatStaysGivesAnError()
    {
        QVERIFY(changeApproval(storePath(), m_a, Approval::Give));
        const QByteArray name = QFile::encodeName(storePath()) + ".lock";
        const int lock = ::open(name.constData(), O_RDWR | O_CLOEXEC);
        QVERIFY(lock >= 0);
        QCOMPARE(::flock(lock, LOCK_EX), 0);
        const auto done = changeApproval(storePath(), m_b, Approval::Give);
        ::close(lock);
        QVERIFY(!done);
        QVERIFY(done.error().reason.contains(QLatin1String("locked")));
        QCOMPARE(readApprovals(storePath()).value(), QByteArrayList{m_a});
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    ApprovalStoreTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_approvalstore.moc"
