// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The model against real folders in the temporary folder of FileTestGuard.

#include "filetestguard.h"

#include <PhosphorServiceFiles/DesktopFolderModel.h>
#include <PhosphorServiceFiles/FileType.h>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMutex>
#include <QPersistentModelIndex>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <memory>
#include <system_error>
#include <utility>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;

/// Runs in the thread of the scan, before each fstatat() with this name.
std::atomic<void (*)(const char*)> s_beforeStat = nullptr;

/// The system refuses fstatat() for this name, as for a mount of another user.
std::atomic<const char*> s_refused = nullptr;

/// The scans that looked at the file "marker".
std::atomic<int> s_scans = 0;

/// Gives the scan times in whole seconds, as some file systems do.
std::atomic<bool> s_wholeSeconds = false;

/// The warnings of each thread, for a test that waits for one.
class Warnings
{
public:
    Warnings()
    {
        take();
        m_before = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
            if (type == QtWarningMsg) {
                const QMutexLocker lock(&s_mutex);
                s_text += text + u'\n';
            }
        });
    }
    ~Warnings()
    {
        qInstallMessageHandler(m_before);
    }
    Q_DISABLE_COPY_MOVE(Warnings)

    /// What came since the last call.
    static QString take()
    {
        const QMutexLocker lock(&s_mutex);
        return std::exchange(s_text, QString());
    }

private:
    QtMessageHandler m_before = nullptr;
    inline static QMutex s_mutex;
    inline static QString s_text;
};

/// The thread that made a folder last.
std::atomic<pid_t> s_makerOfFolder = 0;

constexpr int kTimeoutMs = 30000;

/// Long enough for a scan that a change starts.
constexpr int kQuietMs = 1500;

} // namespace

// The scan of the library calls this function in place of the one of the C
// library. Thus a test can change the folder between the listing and the stat,
// or hold the scan as a dead network folder does.
extern "C" __attribute__((visibility("default"))) int fstatat(int folder, const char* __restrict name,
                                                              struct stat* __restrict info, int flags) noexcept
{
#ifdef __USE_FILE_OFFSET64
    constexpr const char* symbol = "fstatat64";
#else
    constexpr const char* symbol = "fstatat";
#endif
    static const auto real = reinterpret_cast<int (*)(int, const char*, struct stat*, int)>(::dlsym(RTLD_NEXT, symbol));
    if (const auto hook = s_beforeStat.load()) {
        hook(name);
    }
    if (const char* const refused = s_refused.load(); refused && qstrcmp(name, refused) == 0) {
        errno = EACCES;
        return -1;
    }
    const int result = real(folder, name, info, flags);
    if (result == 0 && s_wholeSeconds) {
        info->st_mtim.tv_nsec = 0;
        info->st_ctim.tv_nsec = 0;
    }
    return result;
}

extern "C" __attribute__((visibility("default"))) int mkdir(const char* path, mode_t mode) noexcept
{
    static const auto real = reinterpret_cast<int (*)(const char*, mode_t)>(::dlsym(RTLD_NEXT, "mkdir"));
    s_makerOfFolder = ::gettid();
    return real(path, mode);
}

class DesktopFolderModelTest : public QObject
{
    Q_OBJECT

private:
    /// A model with the checks that each test wants: valid row signals, and
    /// never a reset.
    struct Watched
    {
        DesktopFolderModel model;
        QAbstractItemModelTester tester{&model, QAbstractItemModelTester::FailureReportingMode::QtTest};
        QSignalSpy resets{&model, &QAbstractItemModel::modelReset};
        QSignalSpy inserts{&model, &QAbstractItemModel::rowsInserted};
        QSignalSpy removes{&model, &QAbstractItemModel::rowsRemoved};
        QSignalSpy moves{&model, &QAbstractItemModel::rowsMoved};
        QSignalSpy changes{&model, &QAbstractItemModel::dataChanged};
        QSignalSpy layouts{&model, &QAbstractItemModel::layoutChanged};

        [[nodiscard]] bool waitFor(FolderState state)
        {
            return QTest::qWaitFor(
                [this, state] {
                    return model.state() == state;
                },
                kTimeoutMs);
        }
        [[nodiscard]] QStringList labels() const
        {
            QStringList list;
            for (const FileEntry& entry : model.entries()) {
                list.append(entry.label);
            }
            return list;
        }
        [[nodiscard]] FileEntry entry(const QByteArray& name) const
        {
            const int row = model.rowOf(name);
            return row < 0 ? FileEntry() : model.entries()[std::size_t(row)];
        }
        void clearSpies()
        {
            for (QSignalSpy* spy : {&inserts, &removes, &moves, &changes, &layouts}) {
                spy->clear();
            }
        }
    };

    static QString at(const QString& name)
    {
        return s_guard->desktop() + u'/' + name;
    }
    static void write(const QString& name, const QByteArray& content = {})
    {
        s_guard->check(at(name));
        QFile file(at(name));
        QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
        QCOMPARE(file.write(content), content.size());
    }
    static void setTime(const QString& name, qint64 seconds)
    {
        const timespec times[2] = {{seconds, 0}, {seconds, 0}};
        QCOMPARE(::utimensat(AT_FDCWD, QFile::encodeName(at(name)).constData(), times, 0), 0);
    }
    /// Makes a file beside the desktop folder.
    static void churn(int number)
    {
        const QString path = s_guard->home() + QLatin1String("/churn") + QString::number(number);
        s_guard->check(path);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    static void remove(const QString& name)
    {
        s_guard->check(s_guard->desktop());
        QVERIFY(QFile::remove(at(name)));
    }

private Q_SLOTS:
    void init()
    {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        qputenv("LC_ALL", "en_US.UTF-8");
        qunsetenv("LANGUAGE");
        s_guard->resetDesktop();
        s_guard->checkEnvironment();
    }

    void cleanup()
    {
        s_beforeStat = nullptr;
        s_wholeSeconds = false;
        s_refused = nullptr;
    }

    // --- The folder ---

    void startsWithoutAWait()
    {
        write(QStringLiteral("a.txt"));
        Watched watched;
        QCOMPARE(watched.model.state(), FolderState::Loading);
        QCOMPARE(watched.model.rowCount(), 0);
        QCOMPARE(watched.model.folder(), s_guard->desktop());
        QVERIFY(watched.waitFor(FolderState::Ready));
        QVERIFY(watched.model.reason().isEmpty());
        QCOMPARE(watched.labels(), QStringList{QStringLiteral("a.txt")});
    }

    void folderComesFromUserDirs_data()
    {
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<QString>("folder");
        QTest::addColumn<FolderState>("state");
        QTest::newRow("in home") << QByteArray("$HOME/Desktop") << QStringLiteral("/home/Desktop")
                                 << FolderState::Ready;
        QTest::newRow("no file") << QByteArray() << QStringLiteral("/home/Desktop") << FolderState::Ready;
        QTest::newRow("home with a slash")
            << QByteArray("$HOME/") << QStringLiteral("/home") << FolderState::HomeFolder;
        QTest::newRow("home") << QByteArray("$HOME") << QStringLiteral("/home") << FolderState::HomeFolder;
        QTest::newRow("home by a longer path")
            << QByteArray("$HOME/Desktop/..") << QStringLiteral("/home") << FolderState::HomeFolder;
        QTest::newRow("home through a link") << QByteArray("$HOME/Desktop/home-link")
                                             << QStringLiteral("/home/Desktop/home-link") << FolderState::HomeFolder;
        QTest::newRow("missing") << QByteArray("$HOME/none") << QStringLiteral("/home/none") << FolderState::Missing;
        QTest::newRow("file") << QByteArray("$HOME/Desktop/file") << QStringLiteral("/home/Desktop/file")
                              << FolderState::NotAFolder;
        QTest::newRow("below a file") << QByteArray("$HOME/Desktop/file/x") << QStringLiteral("/home/Desktop/file/x")
                                      << FolderState::Missing;
        QTest::newRow("link to itself") << QByteArray("$HOME/Desktop/loop") << QStringLiteral("/home/Desktop/loop")
                                        << FolderState::Missing;
    }

    void folderComesFromUserDirs()
    {
        QFETCH(QByteArray, value);
        QFETCH(QString, folder);
        QFETCH(FolderState, state);
        write(QStringLiteral("file"));
        QVERIFY(QFile::link(s_guard->home(), at(QStringLiteral("home-link"))));
        QVERIFY(QFile::link(QStringLiteral("loop"), at(QStringLiteral("loop"))));
        s_guard->setDesktopValue(value.isEmpty() ? std::nullopt : std::optional(value));
        if (!value.endsWith("loop")) { // the guard refuses a loop
            s_guard->checkEnvironment();
        }

        Watched watched;
        QVERIFY(watched.waitFor(state));
        QCOMPARE(watched.model.folder(), s_guard->root() + folder);
        QCOMPARE(watched.model.reason().isEmpty(), state == FolderState::Ready);
        QCOMPARE(watched.model.rowCount() == 0, state != FolderState::Ready);
        if (state != FolderState::Ready) {
            QVERIFY(watched.model.reason().contains(watched.model.folder()));
        }
    }

    void makesTheMissingFolder()
    {
        const QString parent = s_guard->desktop() + QLatin1String("/new");
        s_guard->setDesktopValue("$HOME/Desktop/new/folder");
        s_guard->checkEnvironment();
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Missing));
        QVERIFY(!QFileInfo::exists(parent)); // the model alone makes nothing
        s_makerOfFolder = 0;
        watched.model.makeFolder();
        QVERIFY(watched.waitFor(FolderState::Ready));
        QVERIFY(s_makerOfFolder != 0);
        QVERIFY(s_makerOfFolder != ::gettid()); // the interface never waits for the disk
        QVERIFY(QFileInfo(parent + QLatin1String("/folder")).isDir());
        write(QStringLiteral("new/folder/a.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), QStringList{QStringLiteral("a.txt")}, kTimeoutMs);
    }

    void folderThatCannotBeMade_data()
    {
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<int>("error");
        QTest::newRow("below a file") << QByteArray("$HOME/Desktop/file/x") << ENOTDIR;
        QTest::newRow("relative") << QByteArray("made/here") << EINVAL;
        QTest::newRow("resource of Qt") << QByteArray(":/made") << EINVAL;
    }

    void folderThatCannotBeMade()
    {
        QFETCH(const QByteArray, value);
        QFETCH(const int, error);
        write(QStringLiteral("file"));
        // A relative path leads to the working folder.
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(s_guard->desktop()));
        const auto restore = qScopeGuard([&before] {
            QDir::setCurrent(before);
        });
        const Warnings warnings;
        s_guard->setDesktopValue(value);
        Watched watched;
        QVERIFY(QTest::qWaitFor(
            [&watched] {
                return watched.model.state() != FolderState::Loading;
            },
            kTimeoutMs));
        QCOMPARE(watched.model.state(), FolderState::Missing);
        watched.model.makeFolder();
        QString text;
        QTRY_VERIFY_WITH_TIMEOUT((text += Warnings::take()).contains(QLatin1String("cannot be made: ")), kTimeoutMs);
        QVERIFY2(text.contains(QString::fromStdString(std::generic_category().message(error))), qPrintable(text));
        QCOMPARE(watched.model.state(), FolderState::Missing);
        QCOMPARE(QDir(s_guard->desktop()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList{QStringLiteral("file")});
    }

    void onlyAMissingFolderIsMade()
    {
        write(QStringLiteral("file"));
        s_guard->setDesktopValue("$HOME/Desktop/file");
        const Warnings warnings;
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::NotAFolder));
        watched.model.makeFolder();
        // A fault of the call would come with this result, or before it.
        remove(QStringLiteral("file"));
        watched.model.refresh();
        QVERIFY(watched.waitFor(FolderState::Missing));
        QVERIFY(!Warnings::take().contains(QLatin1String("cannot be made")));
        QVERIFY(!QFileInfo::exists(at(QStringLiteral("file"))));
    }

    void relativeFolderIsNotRead()
    {
        // The guard refuses a relative path, so nothing checks the environment
        // before the end of this test.
        s_guard->setDesktopValue("Desktop");
        Watched watched;
        QVERIFY(QTest::qWaitFor(
            [&watched] {
                return watched.model.state() != FolderState::Loading;
            },
            kTimeoutMs));
        QCOMPARE(watched.model.state(), FolderState::Missing);
        QCOMPARE(watched.model.rowCount(), 0);
    }

    void homeFolderShowsNoFileThatComesLater()
    {
        s_guard->setDesktopValue("$HOME/");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::HomeFolder));
        const QString path = s_guard->home() + QLatin1String("/secret.txt");
        s_guard->check(path);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QTest::qWait(kQuietMs);
        QVERIFY(file.remove());
        QCOMPARE(watched.model.rowCount(), 0);
        QCOMPARE(watched.inserts.size(), 0);
        QCOMPARE(watched.model.state(), FolderState::HomeFolder);
    }

    void followsUserDirs()
    {
        write(QStringLiteral("old.txt"));
        QVERIFY(QDir().mkpath(at(QStringLiteral("Other"))));
        write(QStringLiteral("Other/new.txt"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QSignalSpy folders(&watched.model, &DesktopFolderModel::folderChanged);
        s_guard->setDesktopValue("$HOME/Desktop/Other");
        s_guard->checkEnvironment();
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), QStringList{QStringLiteral("new.txt")}, kTimeoutMs);
        QCOMPARE(watched.model.folder(), at(QStringLiteral("Other")));
        QCOMPARE(folders.size(), 1);
        // The old folder does not count any more, and the new one does.
        write(QStringLiteral("old-2.txt"));
        write(QStringLiteral("Other/new-2.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(),
                                  (QStringList{QStringLiteral("new-2.txt"), QStringLiteral("new.txt")}), kTimeoutMs);
        QCOMPARE(watched.resets.size(), 0);
    }

    void userDirsChangesDuringTheStart()
    {
        QVERIFY(QDir().mkpath(at(QStringLiteral("Other"))));
        // The model has read the old value, and its thread watches the file
        // only a moment later.
        Watched watched;
        s_guard->setDesktopValue("$HOME/Desktop/Other");
        s_guard->checkEnvironment();
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.folder(), at(QStringLiteral("Other")), 5000);
        QVERIFY(watched.waitFor(FolderState::Ready));
    }

    void folderComesBackAtOnce()
    {
        const QString aside = s_guard->home() + QLatin1String("/aside");
        s_guard->check(aside);
        for (int round = 0; round < 3; ++round) {
            Watched watched;
            QVERIFY(watched.waitFor(FolderState::Ready));
            QTest::qWait(400);
            QVERIFY(QDir().rename(s_guard->desktop(), aside));
            // A change beside the folder makes the watch of the path wait
            // longer than the watch of the content.
            QTest::qWait(60);
            churn(round);
            QVERIFY(watched.waitFor(FolderState::Missing));
            QVERIFY(QDir().rename(aside, s_guard->desktop()));
            QTRY_COMPARE_WITH_TIMEOUT(watched.model.state(), FolderState::Ready, 5000);
        }
    }

    void rightComesBackAtOnce()
    {
        if (::geteuid() == 0) {
            QSKIP("root can read each folder");
        }
        write(QStringLiteral("a.txt"));
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        // No right to list, and no right to look at a file.
        int number = 0;
        for (const mode_t mode : {0300, 0600, 0300, 0600, 0300, 0600}) {
            Watched watched;
            QVERIFY(watched.waitFor(FolderState::Ready));
            QTest::qWait(400);
            QCOMPARE(::chmod(folder.constData(), mode), 0);
            // At different times, because two timers of the watch run.
            QTest::qWait(20 + 15 * number);
            churn(number++);
            QVERIFY(watched.waitFor(FolderState::Unreadable));
            QCOMPARE(::chmod(folder.constData(), 0700), 0);
            QTRY_COMPARE_WITH_TIMEOUT(watched.model.state(), FolderState::Ready, 5000);
            QCOMPARE(watched.model.rowCount(), 1);
        }
    }

    void folderGoesAndComesBack()
    {
        write(QStringLiteral("a.txt"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        for (int round = 0; round < 3; ++round) {
            s_guard->check(s_guard->desktop());
            QVERIFY(QDir(s_guard->desktop()).removeRecursively());
            QVERIFY(watched.waitFor(FolderState::Missing));
            QCOMPARE(watched.model.rowCount(), 0);
            QVERIFY(QDir().mkpath(s_guard->desktop()));
            QVERIFY(watched.waitFor(FolderState::Ready));
            write(QStringLiteral("b.txt"));
            QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), QStringList{QStringLiteral("b.txt")}, kTimeoutMs);
        }
        QCOMPARE(watched.resets.size(), 0);
    }

    void folderIsReplacedByRename()
    {
        write(QStringLiteral("old.txt"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const QString aside = s_guard->home() + QLatin1String("/aside");
        s_guard->check(aside);
        QVERIFY(QDir().rename(s_guard->desktop(), aside));
        QVERIFY(QDir().mkpath(s_guard->desktop()));
        write(QStringLiteral("new.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), QStringList{QStringLiteral("new.txt")}, kTimeoutMs);
        write(QStringLiteral("newer.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 2, kTimeoutMs);
        QVERIFY(QDir(aside).removeRecursively());
    }

    void unreadableFolder()
    {
        if (::geteuid() == 0) {
            QSKIP("root can read each folder");
        }
        write(QStringLiteral("a.txt"));
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        // No right to list, and no right to look at a file.
        for (const mode_t mode : {0300, 0600}) {
            QCOMPARE(::chmod(folder.constData(), mode), 0);
            Watched watched;
            QVERIFY(watched.waitFor(FolderState::Unreadable));
            QCOMPARE(watched.model.rowCount(), 0);
            QVERIFY(!watched.model.reason().isEmpty());
            QCOMPARE(::chmod(folder.constData(), 0700), 0);
            QVERIFY(watched.waitFor(FolderState::Ready));
            QCOMPARE(watched.model.rowCount(), 1);
        }
    }

    // --- The entries ---

    void archivesHaveAKind_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<bool>("isArchive");
        const QByteArray zip = "PK\x03\x04\x14" + QByteArray(40, '\0');
        const auto row = [](const char* name, bool isArchive, const QByteArray& content = "x") {
            QTest::newRow(name) << content << isArchive;
        };
        for (const char* name : {"a.zip", "A.ZIP", "a.7z", "a.rar", "a.tar", "a.tar.gz", "a.tgz", "a.tar.bz2", "a.tbz",
                                 "a.tar.xz", "a.tar.zst", "a.cab"}) {
            row(name, true);
        }
        row("without-suffix", true, zip);
        row("unknown.suffix-of-nobody", true, zip);
        row("tool-1.0-1-x86_64.pkg.tar.zst", true); // no type of its own
        // A package for an app, a document, a comic book and a disk image are no archive.
        for (const char* name : {"a.rpm", "a.deb", "a.jar", "a.apk", "a.odt", "a.docx", "a.epub", "a.cbz", "a.cbr"}) {
            row(name, false, zip);
        }
        row("a.iso", false, QByteArray(0x8001, '\0') + "CD001");
        // One compressed file is a file.
        for (const char* name : {"a.txt.gz", "a.gz", "a.xz", "a.bz2", "a.zst"}) {
            row(name, false);
        }
        row("a.svgz", false);
        row("liba.a", false);
        row("zip.txt", false);
    }

    void archivesHaveAKind()
    {
        QFETCH(const QByteArray, content);
        QFETCH(const bool, isArchive);
        const QByteArray name = QTest::currentDataTag();
        write(QString::fromLatin1(name), content);
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const FileEntry entry = watched.entry(name);
        QCOMPARE(entry.fileName, name);
        QVERIFY2((entry.kind == EntryKind::Archive) == isArchive, qPrintable(entry.mimeType));
        QCOMPARE(isArchiveType(entry.mimeType), isArchive);
    }

    void onlyAFileIsAnArchive()
    {
        QVERIFY(QDir().mkpath(at(QStringLiteral("folder.zip"))));
        write(QStringLiteral("real.zip"), "PK\x03\x04\x14" + QByteArray(40, '\0'));
        QVERIFY(QFile::link(QStringLiteral("real.zip"), at(QStringLiteral("link"))));
        QVERIFY(QFile::link(QStringLiteral("nowhere"), at(QStringLiteral("dangling.zip"))));
        write(QStringLiteral("app.zip.desktop"), "[Desktop Entry]\nType=Application\nName=App\n");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.entry("folder.zip").kind, EntryKind::Folder);
        QCOMPARE(watched.entry("dangling.zip").kind, EntryKind::File);
        QCOMPARE(watched.entry("app.zip.desktop").kind, EntryKind::AppLink);
        QCOMPARE(watched.entry("real.zip").kind, EntryKind::Archive);
        QCOMPARE(watched.entry("link").kind, EntryKind::Archive);
    }

    void kindsAndTypes()
    {
        QVERIFY(QDir().mkpath(at(QStringLiteral("folder"))));
        write(QStringLiteral("note.txt"), "text");
        write(QStringLiteral("photo.png"), "x");
        write(QStringLiteral("picture-without-suffix"), "\x89PNG\r\n\x1a\n");
        write(QStringLiteral("app.desktop"), "[Desktop Entry]\nType=Application\nName=App\n");
        write(QStringLiteral("place.desktop"),
              "# comment\n[Desktop Entry]\nType=Link\nName=Place\nIcon=folder\nURL=https://example.org/?a=b\n");
        write(QStringLiteral("bad.desktop"), "Type=Application\n");
        write(QStringLiteral("no-url.desktop"), "[Desktop Entry]\nType=Link\n");
        write(QStringLiteral("other-group.desktop"), "[Desktop Entry]\nType=Service\n[X]\nType=Application\n");
        write(QStringLiteral("empty.desktop"));
        setTime(QStringLiteral("note.txt"), 1'000'000'000);

        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.model.rowCount(), 10);
        const FileEntry folder = watched.entry("folder");
        QCOMPARE(folder.kind, EntryKind::Folder);
        QCOMPARE(folder.mimeType, QStringLiteral("inode/directory"));
        QCOMPARE(folder.size, 0);

        const FileEntry note = watched.entry("note.txt");
        QCOMPARE(note.kind, EntryKind::File);
        QCOMPARE(note.mimeType, QStringLiteral("text/plain"));
        QCOMPARE(note.size, 4);
        QCOMPARE(note.modified, 1'000'000'000'000'000'000);
        QCOMPARE(note.path, at(QStringLiteral("note.txt")));
        QCOMPARE(note.name, QStringLiteral("note.txt"));
        QVERIFY(!note.isSymlink && !note.isDangling && !note.isHidden && !note.mayLaunch && note.nameIsUtf8);
        struct stat info{};
        QCOMPARE(::lstat(QFile::encodeName(note.path).constData(), &info), 0);
        QCOMPARE(quint64(makedev(note.id.deviceMajor, note.id.deviceMinor)), quint64(info.st_dev));
        QCOMPARE(note.id.inode, quint64(info.st_ino));

        QCOMPARE(watched.entry("photo.png").kind, EntryKind::Picture);
        QCOMPARE(watched.entry("picture-without-suffix").mimeType, QStringLiteral("image/png"));
        QCOMPARE(watched.entry("picture-without-suffix").kind, EntryKind::Picture);
        QCOMPARE(watched.entry("app.desktop").kind, EntryKind::AppLink);
        const FileEntry place = watched.entry("place.desktop");
        QCOMPARE(place.kind, EntryKind::LocationLink);
        QCOMPARE(place.label, QStringLiteral("Place"));
        QCOMPARE(place.icon, QStringLiteral("folder"));
        QCOMPARE(place.url, QStringLiteral("https://example.org/?a=b"));
        for (const char* name : {"bad.desktop", "no-url.desktop", "other-group.desktop", "empty.desktop"}) {
            QCOMPARE(watched.entry(name).kind, EntryKind::File);
            QCOMPARE(watched.entry(name).label, QString::fromLatin1(name));
        }
        // The roles have the same data.
        const QModelIndex row = watched.model.index(watched.model.rowOf("place.desktop"));
        QCOMPARE(row.data(DesktopFolderModel::KindRole).value<EntryKind>(), EntryKind::LocationLink);
        QCOMPARE(row.data(DesktopFolderModel::UrlRole).toString(), place.url);
        QCOMPARE(row.data(Qt::DisplayRole).toString(), place.label);
    }

    /// test_applinks.cpp has the tests with an approval.
    void executableBitDoesNotCount()
    {
        const QString name = QStringLiteral("app.desktop");
        write(name, "[Desktop Entry]\nType=Application\nName=Photo.png\nIcon=x\n");
        QCOMPARE(::chmod(QFile::encodeName(at(name)).constData(), 0777), 0);
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        // A file that may not launch does not get the name that it asks for.
        QVERIFY(!watched.entry("app.desktop").mayLaunch);
        QCOMPARE(watched.entry("app.desktop").label, name);
        QCOMPARE(watched.entry("app.desktop").appName, QStringLiteral("Photo.png"));
    }

    void nameInTheLanguageOfTheUser_data()
    {
        QTest::addColumn<QByteArray>("locale");
        QTest::addColumn<QByteArray>("language");
        QTest::addColumn<QString>("label");
        QTest::newRow("country") << QByteArray("de_AT.UTF-8") << QByteArray() << QStringLiteral("AT");
        QTest::newRow("language") << QByteArray("de_CH.UTF-8") << QByteArray() << QStringLiteral("DE");
        QTest::newRow("modifier") << QByteArray("sr_RS@latin") << QByteArray() << QStringLiteral("Latin");
        QTest::newRow("no translation") << QByteArray("fr_FR.UTF-8") << QByteArray() << QStringLiteral("Plain");
        QTest::newRow("C") << QByteArray("C") << QByteArray("de") << QStringLiteral("Plain");
        QTest::newRow("LANGUAGE") << QByteArray("fr_FR.UTF-8") << QByteArray("it:de") << QStringLiteral("DE");
    }

    void nameInTheLanguageOfTheUser()
    {
        QFETCH(QByteArray, locale);
        QFETCH(QByteArray, language);
        QFETCH(QString, label);
        write(QStringLiteral("place.desktop"),
              "[Desktop Entry]\nType=Link\nURL=file:///\nName[de]=DE\nName=Plain\nName[de_AT]=AT\n"
              "Name[sr@latin]=Latin\nNameless=x\n[Other]\nName=No\n");
        qputenv("LC_ALL", locale);
        qputenv("LANGUAGE", language);
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.labels(), QStringList{label});
    }

    void labelIsSafeToShow()
    {
        write(QStringLiteral("evil\u202Egnp.exe"));
        write(QStringLiteral("blank.desktop"), "[Desktop Entry]\nType=Link\nURL=a:b\nName=\\s\\s\n");
        write(QStringLiteral("x.desktop"), "[Desktop Entry]\nType=Link\nURL=a:b\nName=two\\nlines\u202E\n");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const FileEntry evil = watched.entry(QStringLiteral("evil\u202Egnp.exe").toUtf8());
        QCOMPARE(evil.label, QStringLiteral("evil\uFFFDgnp.exe"));
        QCOMPARE(evil.name, QStringLiteral("evil\u202Egnp.exe"));
        QCOMPARE(watched.entry("blank.desktop").label, QStringLiteral("blank.desktop"));
        QCOMPARE(watched.entry("x.desktop").label, QStringLiteral("two\uFFFDlines\uFFFD"));
    }

    void nameThatIsNotUtf8()
    {
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        for (const char* name : {"/bad-\xff.txt", "/bad-\xfe.txt"}) {
            const int file = ::open(QByteArray(folder + name).constData(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
            if (file < 0) {
                QSKIP("the file system takes only UTF-8 names");
            }
            ::close(file);
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        // Both are there with their own bytes, and no path names another file.
        QCOMPARE(watched.model.rowCount(), 2);
        for (const char* name : {"bad-\xff.txt", "bad-\xfe.txt"}) {
            const FileEntry entry = watched.entry(name);
            QCOMPARE(entry.fileName, QByteArray(name));
            QVERIFY(!entry.nameIsUtf8);
            QCOMPARE(entry.label, QStringLiteral("bad-\uFFFD.txt"));
            QCOMPARE(entry.path, QString());
            QCOMPARE(entry.mimeType, QStringLiteral("text/plain"));
            QVERIFY(entry.id.inode != 0);
        }
        QCOMPARE(::unlink(QByteArray(folder + "/bad-\xff.txt").constData()), 0);
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 1, kTimeoutMs);
        QVERIFY(watched.model.rowOf("bad-\xfe.txt") >= 0);
    }

    void nameWithAByteOrderMark()
    {
        // The mark is a part of the name. Without it, the path would be the one
        // of the other file.
        const QByteArray marked =
            "\xEF\xBB\xBF"
            "a.txt";
        write(QStringLiteral("a.txt"), "1");
        write(QString(QChar(0xFEFF)) + QStringLiteral("a.txt"), "22");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.model.rowCount(), 2);
        QCOMPARE(watched.entry("a.txt").path, at(QStringLiteral("a.txt")));
        const FileEntry entry = watched.entry(marked);
        QCOMPARE(entry.size, 2);
        QVERIFY(entry.nameIsUtf8);
        QCOMPARE(entry.name.size(), 6);
        QCOMPARE(QFile(entry.path).size(), 2);
        QCOMPARE(QFile::encodeName(entry.path), QFile::encodeName(s_guard->desktop()) + '/' + marked);
    }

    void oneRefusedEntryStaysInTheList()
    {
        write(QStringLiteral("a.txt"));
        QVERIFY(QDir().mkpath(at(QStringLiteral("mount"))));
        s_refused = "mount";
        Watched watched;
        QVERIFY(QTest::qWaitFor(
            [&watched] {
                return watched.model.state() != FolderState::Loading;
            },
            kTimeoutMs));
        QCOMPARE(watched.model.state(), FolderState::Ready);
        QCOMPARE(watched.model.rowCount(), 2);
        QCOMPARE(watched.entry("mount").label, QStringLiteral("mount"));
        QCOMPARE(watched.entry("mount").kind, EntryKind::File);
        // No action can name it by an id.
        const QModelIndex row = watched.model.index(watched.model.rowOf("mount"));
        QCOMPARE(watched.model.data(row, DesktopFolderModel::FileIdRole).toString(), QString());
    }

    void symlinks()
    {
        QVERIFY(QDir().mkpath(at(QStringLiteral("folder"))));
        write(QStringLiteral("photo.png"), "12345");
        QVERIFY(QFile::link(QStringLiteral("photo.png"), at(QStringLiteral("to-photo"))));
        QVERIFY(QFile::link(at(QStringLiteral("folder")), at(QStringLiteral("to-folder"))));
        QVERIFY(QFile::link(QStringLiteral("none"), at(QStringLiteral("dangling"))));
        QVERIFY(QFile::link(QStringLiteral("loop"), at(QStringLiteral("loop"))));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.model.rowCount(), 6);
        const FileEntry folder = watched.entry("to-folder");
        QCOMPARE(folder.kind, EntryKind::Folder);
        QVERIFY(folder.isSymlink && !folder.isDangling);
        QCOMPARE(folder.linkTarget, at(QStringLiteral("folder")));
        const FileEntry photo = watched.entry("to-photo");
        QCOMPARE(photo.size, 5);
        QCOMPARE(photo.linkTarget, QStringLiteral("photo.png"));
        QVERIFY(photo.id != watched.entry("photo.png").id);
        for (const char* name : {"dangling", "loop"}) {
            const FileEntry entry = watched.entry(name);
            QVERIFY(entry.isSymlink && entry.isDangling);
            QCOMPARE(entry.kind, EntryKind::File);
            QCOMPARE(entry.mimeType, QStringLiteral("inode/symlink"));
        }
    }

    void fifoDoesNotStopTheScan()
    {
        const QByteArray folder = QFile::encodeName(s_guard->desktop());
        for (const char* name : {"/pipe", "/pipe.desktop", "/pipe.png"}) {
            QCOMPARE(::mkfifo(QByteArray(folder + name).constData(), 0700), 0);
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.model.rowCount(), 3);
        for (const FileEntry& entry : watched.model.entries()) {
            QCOMPARE(entry.kind, EntryKind::File);
            QCOMPARE(entry.mimeType, QStringLiteral("inode/fifo"));
            QVERIFY(!entry.mayLaunch);
        }
    }

    void hugeDesktopFile()
    {
        const QByteArray head = "[Desktop Entry]\nType=Application\nName=Huge\n#";
        write(QStringLiteral("huge.desktop"), head + QByteArray(1024 * 1024, 'x'));
        write(QStringLiteral("large.desktop"), head + QByteArray(1024 * 1024 - head.size(), 'x'));
        write(QStringLiteral("long-name.desktop"),
              "[Desktop Entry]\nType=Link\nURL=a:b\nName=" + QByteArray(5000, 'x'));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.entry("huge.desktop").kind, EntryKind::File);
        QCOMPARE(watched.entry("large.desktop").kind, EntryKind::AppLink);
        QCOMPARE(watched.entry("long-name.desktop").label, QStringLiteral("long-name.desktop"));
    }

    void hiddenFiles()
    {
        for (const char* name : {"a", ".hidden", "backup.txt~"}) {
            write(QString::fromLatin1(name));
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.labels(), QStringList{QStringLiteral("a")});
        watched.model.setShowHidden(true);
        QCOMPARE(watched.model.rowCount(), 3);
        QVERIFY(watched.entry(".hidden").isHidden && watched.entry("backup.txt~").isHidden);
        QVERIFY(!watched.entry("a").isHidden);
        watched.model.setShowHidden(false);
        QCOMPARE(watched.labels(), QStringList{QStringLiteral("a")});
    }

    // --- Changes ---

    void oneNewFileIsOneInsert()
    {
        for (const char* name : {"a", "b", "d", "e"}) {
            write(QString::fromLatin1(name));
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const QPersistentModelIndex selected = watched.model.index(2);
        QCOMPARE(selected.data().toString(), QStringLiteral("d"));
        watched.clearSpies();
        write(QStringLiteral("c"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 5, kTimeoutMs);
        QCOMPARE(watched.inserts.size(), 1);
        QCOMPARE(watched.inserts.constFirst().at(1).toInt(), 2);
        QCOMPARE(watched.inserts.constFirst().at(2).toInt(), 2);
        QCOMPARE(selected.row(), 3);
        remove(QStringLiteral("a"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 4, kTimeoutMs);
        QCOMPARE(watched.removes.size(), 1);
        QCOMPARE(selected.row(), 2);
        QCOMPARE(selected.data().toString(), QStringLiteral("d"));
        QCOMPARE(watched.moves.size() + watched.layouts.size() + watched.resets.size(), 0);
    }

    void oneChangeIsOneScan()
    {
        write(QStringLiteral("marker"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QTest::qWait(kQuietMs);
        s_beforeStat = [](const char* name) {
            if (qstrcmp(name, "marker") == 0) {
                ++s_scans;
            }
        };
        s_scans = 0;
        write(QStringLiteral("new"));
        QTest::qWait(kQuietMs);
        QCOMPARE(watched.model.rowCount(), 2);
        QCOMPARE(s_scans.load(), 1);
        // A change beside the folder makes the watch of the path compare the
        // time of the folder, which is a new one. The model shows it already.
        churn(0);
        QTest::qWait(kQuietMs);
        QCOMPARE(s_scans.load(), 1);
        s_scans = 0;
        remove(QStringLiteral("new"));
        QTest::qWait(kQuietMs);
        QCOMPARE(watched.model.rowCount(), 1);
        QCOMPARE(s_scans.load(), 1);
    }

    void slotChangesTheModelDuringASignal()
    {
        write(QStringLiteral("a"));
        write(QStringLiteral("b"));
        write(QStringLiteral(".h"));
        write(QStringLiteral("gone"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        DesktopFolderModel& model = watched.model;
        const auto once = Qt::SingleShotConnection;
        connect(
            &model, &QAbstractItemModel::rowsRemoved, &model,
            [&model] {
                model.setShowHidden(true);
            },
            once);
        connect(
            &model, &QAbstractItemModel::dataChanged, &model,
            [&model] {
                model.setSortReversed(true);
            },
            once);
        connect(
            &model, &QAbstractItemModel::rowsInserted, &model,
            [&model] {
                model.setFoldersFirst(false);
            },
            once);
        QVERIFY(QDir().mkpath(at(QStringLiteral("folder"))));
        write(QStringLiteral("a"), "more");
        remove(QStringLiteral("gone"));
        QTRY_VERIFY_WITH_TIMEOUT(model.rowCount() == 4 && model.rowOf("gone") < 0, 5000);
        QVERIFY(model.showHidden() && model.sortReversed() && !model.foldersFirst());
        const QStringList sorted = watched.labels();
        QVERIFY(sorted.indexOf(QStringLiteral("folder")) < sorted.indexOf(QStringLiteral("b")));
        QVERIFY(sorted.indexOf(QStringLiteral("b")) < sorted.indexOf(QStringLiteral("a")));
        QCOMPARE(watched.resets.size(), 0);
    }

    void slotReadsAnotherFolderDuringASignal()
    {
        QVERIFY(QDir().mkpath(at(QStringLiteral("Other"))));
        write(QStringLiteral("Other/new.txt"));
        for (int i = 0; i < 50; ++i) {
            write(QString::number(i));
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        DesktopFolderModel& model = watched.model;
        // The slot reads the new folder while the model still works with the
        // entries of the old one.
        connect(
            &model, &QAbstractItemModel::rowsRemoved, &model,
            [&model] {
                s_guard->setDesktopValue("$HOME/Desktop/Other");
                model.refresh();
            },
            Qt::SingleShotConnection);
        model.setSortKey(SortKey::Manual);
        for (int i = 0; i < 50; i += 2) {
            remove(QString::number(i));
            write(QStringLiteral("later %1").arg(i));
        }
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), QStringList{QStringLiteral("new.txt")}, 5000);
        s_guard->checkEnvironment();
        QCOMPARE(model.folder(), at(QStringLiteral("Other")));
        QCOMPARE(model.state(), FolderState::Ready);
        QCOMPARE(watched.resets.size(), 0);
    }

    void renameIsARemoveAndAnInsert()
    {
        write(QStringLiteral("a"));
        write(QStringLiteral("b"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const NodeId id = watched.entry("a").id;
        watched.clearSpies();
        QVERIFY(QFile::rename(at(QStringLiteral("a")), at(QStringLiteral("z"))));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), (QStringList{QStringLiteral("b"), QStringLiteral("z")}),
                                  kTimeoutMs);
        QCOMPARE(watched.removes.size(), 1);
        QCOMPARE(watched.inserts.size(), 1);
        QVERIFY(watched.entry("z").id == id);
    }

    void writeIntoAnOpenFileIsSeen()
    {
        write(QStringLiteral("download"));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QTest::qWait(kQuietMs);
        watched.clearSpies();
        QFile file(at(QStringLiteral("download")));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Append));
        QCOMPARE(file.write("12345"), 5);
        QVERIFY(file.flush()); // and it stays open
        QTRY_COMPARE_WITH_TIMEOUT(watched.entry("download").size, 5, kTimeoutMs);
        QCOMPARE(watched.changes.size(), 1);
        QCOMPARE(watched.inserts.size() + watched.removes.size() + watched.moves.size(), 0);
    }

    void changeOfTheSameSizeIsSeen()
    {
        // Two writes in one second give the same stamp.
        s_wholeSeconds = true;
        const QString name = QStringLiteral("x.desktop");
        write(name, "[Desktop Entry]\nType=Link\nURL=a:b\nName=0\n");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        for (int i = 1; i < 6; ++i) {
            const QByteArray number = QByteArray::number(i);
            write(name, "[Desktop Entry]\nType=Link\nURL=a:b\nName=" + number + "\n");
            QTRY_COMPARE_WITH_TIMEOUT(watched.entry("x.desktop").label, QString::fromLatin1(number), kTimeoutMs);
        }
    }

    void manyChangesAreJoined()
    {
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        for (int i = 0; i < 500; ++i) {
            write(QStringLiteral("file %1").arg(i));
            write(QStringLiteral("passing"));
            remove(QStringLiteral("passing"));
        }
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 500, kTimeoutMs);
        QVERIFY2(watched.inserts.size() < 100, qPrintable(QString::number(watched.inserts.size())));
        QCOMPARE(watched.model.rowOf("passing"), -1);
        QCOMPARE(watched.resets.size(), 0);
    }

    void changesShowWhileTheyGoOn()
    {
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        // Never quiet for as long as a scan window, for 2 seconds.
        QElapsedTimer clock;
        clock.start();
        int count = 0;
        int seen = 0;
        while (clock.elapsed() < 2000) {
            write(QStringLiteral("file %1").arg(count++));
            QTest::qWait(10);
            seen = watched.model.rowCount();
        }
        QVERIFY(seen > 0);
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), count, kTimeoutMs);
    }

    /// The same file at the same name, but a view that read it in the meantime found nothing.
    void fileThatWasAwayHasANewTime_data()
    {
        QTest::addColumn<bool>("isLink");
        QTest::newRow("a file") << false;
        QTest::newRow("a link") << true;
    }
    void fileThatWasAwayHasANewTime()
    {
        QFETCH(const bool, isLink);
        const QString file = isLink ? QStringLiteral(".target") : QStringLiteral("a");
        write(file);
        setTime(file, 1000);
        if (isLink) {
            QVERIFY(QFile::link(file, at(QStringLiteral("a"))));
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const FileEntry before = watched.entry("a");
        QVERIFY(before.changed > before.modified);
        watched.clearSpies();
        QVERIFY(QFile::rename(at(QStringLiteral("a")), at(QStringLiteral("b"))));
        QVERIFY(QFile::rename(at(QStringLiteral("b")), at(QStringLiteral("a"))));
        QTRY_VERIFY_WITH_TIMEOUT(watched.entry("a").changed > before.changed, kTimeoutMs);
        FileEntry now = watched.entry("a");
        now.changed = before.changed;
        QCOMPARE(now, before);
        const int role = watched.model.roleNames().key("changed");
        QCOMPARE(watched.model.index(0).data(role).toLongLong(), watched.entry("a").changed);
        QCOMPARE(watched.resets.size(), 0);
    }

    void fileThatGoesAwayDuringTheScan()
    {
        write(QStringLiteral("stays"));
        write(QStringLiteral("vanishes"));
        s_beforeStat = [](const char* name) {
            if (qstrcmp(name, "vanishes") == 0) {
                ::unlink(QFile::encodeName(at(QStringLiteral("vanishes"))).constData());
            }
        };
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.labels(), QStringList{QStringLiteral("stays")});
        QVERIFY(!QFile::exists(at(QStringLiteral("vanishes"))));
    }

    void fiveThousandFiles()
    {
        for (int i = 0; i < 5000; ++i) {
            write(QStringLiteral("file %1.txt").arg(i));
        }
        QElapsedTimer clock;
        clock.start();
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        qInfo() << "first scan of 5000 files:" << clock.elapsed() << "ms";
        QCOMPARE(watched.model.rowCount(), 5000);
        QCOMPARE(watched.inserts.size(), 1);
        QCOMPARE(watched.model.entries()[10].label, QStringLiteral("file 10.txt"));

        const QPersistentModelIndex kept = watched.model.index(10);
        clock.restart();
        watched.model.setSortReversed(true);
        qInfo() << "new order of 5000 rows:" << clock.elapsed() << "ms";
        QCOMPARE(watched.layouts.size(), 1);
        QCOMPARE(watched.moves.size(), 0);
        QCOMPARE(kept.row(), 4989);
        QCOMPARE(kept.data().toString(), QStringLiteral("file 10.txt"));

        watched.clearSpies();
        write(QStringLiteral("file 10b.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.model.rowCount(), 5001, kTimeoutMs);
        QCOMPARE(watched.inserts.size(), 1);
        QCOMPARE(watched.resets.size() + watched.layouts.size(), 0);
    }

    // --- The end of the model ---

    void endsDuringAScan()
    {
        for (int i = 0; i < 2000; ++i) {
            write(QStringLiteral("file %1").arg(i));
        }
        for (int delay = 0; delay < 40; ++delay) {
            const auto model = std::make_unique<DesktopFolderModel>();
            QTest::qWait(delay);
        }
    }

    void endsWhileTheFolderHangs()
    {
        static QSemaphore reached;
        static QSemaphore goOn;
        static QSemaphore left;
        write(QStringLiteral("hangs"));
        s_beforeStat = [](const char* name) {
            if (qstrcmp(name, "hangs") == 0) {
                reached.release();
                goOn.acquire();
                left.release();
            }
        };
        auto model = std::make_unique<DesktopFolderModel>();
        QVERIFY(reached.tryAcquire(1, kTimeoutMs));
        // The interface lives while the scan hangs.
        QTest::qWait(50);
        QCOMPARE(model->state(), FolderState::Loading);
        QElapsedTimer clock;
        clock.start();
        // The scan goes on only after this, so an end without a limit never
        // returns.
        model.reset();
        const qint64 waited = clock.elapsed();
        goOn.release();
        QVERIFY(left.tryAcquire(1, kTimeoutMs));
        QVERIFY2(waited < 5000, qPrintable(QString::number(waited)));
        QTest::qWait(200); // the thread that was left alone ends
    }

    void lateResultOfAnOldFolderIsDropped()
    {
        static QSemaphore reached;
        static QSemaphore goOn;
        write(QStringLiteral("old.txt"));
        QVERIFY(QDir().mkpath(at(QStringLiteral("Other"))));
        write(QStringLiteral("Other/new.txt"));
        s_beforeStat = [](const char* name) {
            if (qstrcmp(name, "old.txt") == 0 || qstrcmp(name, "new.txt") == 0) {
                reached.release();
                goOn.acquire();
            }
        };
        Watched watched;
        const auto letScansEnd = qScopeGuard([] {
            s_beforeStat = nullptr;
            goOn.release(10);
        });
        QVERIFY(reached.tryAcquire(1, kTimeoutMs));
        s_guard->setDesktopValue("$HOME/Desktop/Other");
        s_guard->checkEnvironment();
        watched.model.refresh();
        // The scan of the old folder ends, and the one of the new folder waits.
        goOn.release();
        QVERIFY(reached.tryAcquire(1, kTimeoutMs));
        QTest::qWait(100);
        QCOMPARE(watched.model.state(), FolderState::Loading);
        QCOMPARE(watched.inserts.size(), 0);
        goOn.release();
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.labels(), QStringList{QStringLiteral("new.txt")});
    }

    // --- The order ---

    void sortByName_data()
    {
        QTest::addColumn<QLocale>("locale");
        QTest::newRow("English") << QLocale(QLocale::English, QLocale::UnitedStates);
        QTest::newRow("C") << QLocale::c();
    }

    void sortByName()
    {
        QFETCH(QLocale, locale);
        QLocale::setDefault(locale);
        for (const char16_t* name : {u"file 10", u"file 2", u"File 1", u"b", u"\u00C4rger", u"a", u"zebra"}) {
            write(QString::fromUtf16(name));
        }
        QVERIFY(QDir().mkpath(at(QStringLiteral("m folder"))));
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const QStringList files{QStringLiteral("a"),      QStringLiteral("\u00C4rger"), QStringLiteral("b"),
                                QStringLiteral("File 1"), QStringLiteral("file 2"),     QStringLiteral("file 10"),
                                QStringLiteral("zebra")};
        const QString folder = QStringLiteral("m folder");
        QCOMPARE(watched.labels(), QStringList{folder} + files);
        watched.model.setFoldersFirst(false);
        QCOMPARE(watched.labels(), files.first(6) + QStringList{folder} + files.last(1));
        watched.model.setFoldersFirst(true);
        watched.model.setSortReversed(true);
        QCOMPARE(watched.labels(), QStringList{folder} + QStringList(files.crbegin(), files.crend()));
    }

    // The collator finds no difference between "1" and "01".
    void reversedNamesThatCountAsEqual()
    {
        for (const char* name : {"file 1", "file 01", "file 2"}) {
            write(QString::fromLatin1(name));
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        const QStringList files{QStringLiteral("file 01"), QStringLiteral("file 1"), QStringLiteral("file 2")};
        QCOMPARE(watched.labels(), files);
        watched.model.setSortReversed(true);
        QCOMPARE(watched.labels(), QStringList(files.crbegin(), files.crend()));
    }

    void sortByOtherKeys()
    {
        write(QStringLiteral("c.txt"), "1");
        write(QStringLiteral("a.txt"), "333");
        write(QStringLiteral("b.png"), "1");
        QVERIFY(QDir().mkpath(at(QStringLiteral("z"))));
        setTime(QStringLiteral("c.txt"), 300);
        setTime(QStringLiteral("a.txt"), 200);
        setTime(QStringLiteral("b.png"), 200);
        setTime(QStringLiteral("z"), 100);
        const QString a = QStringLiteral("a.txt");
        const QString b = QStringLiteral("b.png");
        const QString c = QStringLiteral("c.txt");
        const QString z = QStringLiteral("z");
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        watched.model.setFoldersFirst(false);

        // Entries that are equal are in the order of their names, both ways.
        watched.model.setSortKey(SortKey::Size);
        QCOMPARE(watched.labels(), (QStringList{z, b, c, a}));
        watched.model.setSortReversed(true);
        QCOMPARE(watched.labels(), (QStringList{a, b, c, z}));
        watched.model.setSortKey(SortKey::Modified);
        QCOMPARE(watched.labels(), (QStringList{c, a, b, z}));
        watched.model.setSortReversed(false);
        QCOMPARE(watched.labels(), (QStringList{z, a, b, c}));
        watched.model.setSortKey(SortKey::Type);
        QCOMPARE(watched.labels(), (QStringList{z, b, a, c}));
        watched.model.setSortReversed(true);
        QCOMPARE(watched.labels(), (QStringList{a, c, b, z}));
        watched.model.setFoldersFirst(true);
        QCOMPARE(watched.labels(), (QStringList{z, a, c, b}));
        QCOMPARE(watched.resets.size(), 0);
    }

    void archivesAreAmongTheFiles()
    {
        for (const char* name : {"a.zip", "b.txt", "c.pdf", "d.odt", "e.png"}) {
            write(QString::fromLatin1(name));
        }
        Watched watched;
        watched.model.setSortKey(SortKey::Type);
        QVERIFY(watched.waitFor(FolderState::Ready));
        QCOMPARE(watched.entry("a.zip").kind, EntryKind::Archive);
        // application/pdf, application/vnd.oasis..., application/zip, text/plain
        QCOMPARE(watched.labels(),
                 (QStringList{QStringLiteral("e.png"), QStringLiteral("c.pdf"), QStringLiteral("d.odt"),
                              QStringLiteral("a.zip"), QStringLiteral("b.txt")}));
    }

    void changedKeyMovesOneRow()
    {
        for (int i = 0; i < 6; ++i) {
            write(QString::number(i));
            setTime(QString::number(i), 1000 + i);
        }
        Watched watched;
        watched.model.setSortKey(SortKey::Modified);
        QVERIFY(watched.waitFor(FolderState::Ready));
        const QPersistentModelIndex moved = watched.model.index(0);
        watched.clearSpies();
        setTime(QStringLiteral("0"), 1003);
        QTRY_COMPARE_WITH_TIMEOUT(moved.row(), 2, kTimeoutMs); // 0 and 3 are equal now
        QCOMPARE(watched.moves.size(), 1);
        setTime(QStringLiteral("0"), 9000);
        QTRY_COMPARE_WITH_TIMEOUT(moved.row(), 5, kTimeoutMs);
        setTime(QStringLiteral("0"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(moved.row(), 0, kTimeoutMs);
        QCOMPARE(moved.data().toString(), QStringLiteral("0"));
        QCOMPARE(watched.moves.size(), 3);
        QCOMPARE(watched.inserts.size() + watched.removes.size() + watched.layouts.size(), 0);
    }

    void eachOrderOfFiveRowsIsRight()
    {
        for (int i = 0; i < 5; ++i) {
            write(QString::number(i));
        }
        Watched watched;
        watched.model.setSortKey(SortKey::Modified);
        QVERIFY(watched.waitFor(FolderState::Ready));
        QList<int> order{0, 1, 2, 3, 4};
        do {
            QStringList expected;
            for (int i = 0; i < 5; ++i) {
                setTime(QString::number(order[i]), 1000 + i);
                expected.append(QString::number(order[i]));
            }
            watched.model.refresh();
            QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), expected, kTimeoutMs);
        } while (std::next_permutation(order.begin(), order.end()));
        QVERIFY(!watched.moves.isEmpty());
        QCOMPARE(watched.layouts.size() + watched.resets.size(), 0);
    }

    void manualOrderStays()
    {
        const QStringList reversed{QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a")};
        for (const QString& name : reversed) {
            write(name);
        }
        Watched watched;
        QVERIFY(watched.waitFor(FolderState::Ready));
        watched.model.setSortReversed(true);
        watched.model.setSortKey(SortKey::Manual);
        QCOMPARE(watched.labels(), reversed);
        watched.clearSpies();
        // A new entry comes last, and so does a folder.
        QVERIFY(QDir().mkpath(at(QStringLiteral("0 folder"))));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(), reversed + QStringList{QStringLiteral("0 folder")}, kTimeoutMs);
        // A change of the data moves nothing.
        write(QStringLiteral("b"), "more");
        QTRY_COMPARE_WITH_TIMEOUT(watched.entry("b").size, 4, kTimeoutMs);
        QCOMPARE(watched.labels(), reversed + QStringList{QStringLiteral("0 folder")});
        remove(QStringLiteral("b"));
        QTRY_COMPARE_WITH_TIMEOUT(watched.labels(),
                                  (QStringList{QStringLiteral("c"), QStringLiteral("a"), QStringLiteral("0 folder")}),
                                  kTimeoutMs);
        QCOMPARE(watched.moves.size() + watched.resets.size(), 0);
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QGuiApplication app(argc, argv);
    DesktopFolderModelTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_desktopfoldermodel.moc"
