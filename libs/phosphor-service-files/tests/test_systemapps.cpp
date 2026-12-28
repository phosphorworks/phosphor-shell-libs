// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Which `.desktop` files count as apps of the system. No test can make a file
// of root, so SystemCalls says who owns a file and who can write it.

#include "filecontent.h"
#include "filetestguard.h"
#include "systemapps.h"
#include "systemcalls.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTest>

#include <cerrno>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using SystemCalls::Rights;

namespace {
const FileTestGuard* s_guard = nullptr;
} // namespace

class SystemAppsTest : public QObject
{
    Q_OBJECT

    /// A path in the test folder.
    static QByteArray at(const char* path)
    {
        return QFile::encodeName(s_guard->root()) + "/system/" + path;
    }
    static void put(const char* path)
    {
        const QString name = QFile::decodeName(at(path));
        s_guard->check(name);
        QVERIFY(QDir().mkpath(QFileInfo(name).path()));
        QFile file(name);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    static void link(const char* path, const QByteArray& target)
    {
        s_guard->check(QFile::decodeName(at(path)));
        QCOMPARE(::symlink(target.constData(), at(path).constData()), 0);
    }
    static bool has(const char* path, const AppFolders& folders)
    {
        const auto file = openToRead(AT_FDCWD, at(path));
        return file && SystemApps(folders).has(*file);
    }
    static bool has(const char* path)
    {
        return has(path, {.user = at("home/applications"), .system = {at("share/applications")}});
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        SystemCalls::reset();
        const QString folder = QFile::decodeName(at(""));
        s_guard->check(folder);
        QDir(folder).removeRecursively();
        put("share/applications/app.desktop");
        put("share/applications/kde/deep.desktop");
        put("home/applications/own.desktop");
        put("other/outside.desktop");
        SystemCalls::playRoot();
        SystemCalls::setUser(1000);
    }

    void cleanup()
    {
        SystemCalls::reset();
    }

    void realFilesOfTheTestAreNoSystemApps()
    {
        SystemCalls::reset();
        QVERIFY(!has("share/applications/app.desktop"));
    }

    void appOfTheSystem()
    {
        QVERIFY(has("share/applications/app.desktop"));
        QVERIFY(has("share/applications/kde/deep.desktop"));
    }

    void rootAsksToo()
    {
        SystemCalls::setUser(0);
        QVERIFY(!has("share/applications/app.desktop"));
    }

    void fileOutsideOfTheFolders()
    {
        QVERIFY(!has("other/outside.desktop"));
        QVERIFY(!has("home/applications/own.desktop"));
        QVERIFY(!has("share/applications/app.desktop", {}));
        // The user folder never counts, also when it is in the other list.
        QVERIFY(!has("share/applications/app.desktop",
                     {.user = at("share/applications"), .system = {at("share/applications")}}));
    }

    void otherNameInTheFolder()
    {
        put("share/applications/app.txt");
        QVERIFY(!has("share/applications/app.txt"));
    }

    /// As /run/current-system/sw/share on NixOS.
    void entryThatIsALink()
    {
        link("share/applications/linked.desktop", at("other/outside.desktop"));
        QVERIFY(has("other/outside.desktop"));
        link("profile", at("share"));
        const AppFolders folders{.user = {}, .system = {at("profile/applications")}};
        QVERIFY(has("share/applications/app.desktop", folders));
        QVERIFY(has("other/outside.desktop", folders));
    }

    void oneBadRight_data()
    {
        QTest::addColumn<QByteArray>("path");
        QTest::addColumn<Rights>("rights");
        QTest::addColumn<bool>("isSystemApp");
        const QByteArray file = "share/applications/app.desktop";
        const auto row = [](const char* name, const QByteArray& path, const Rights& rights, bool isSystemApp) {
            QTest::newRow(name) << path << rights << isSystemApp;
        };
        row("file of the user", file, {.owner = 1000}, false);
        row("file that the group writes", file, {.extraMode = 0020}, false);
        row("file that others write", file, {.extraMode = 0002}, false);
        row("file with an access list", file, {.writeError = 0}, false);
        row("sticky file", file, {.extraMode = 01020}, false);
        row("file with an unclear right", file, {.writeError = EIO}, false);
        row("file with no data", file, {.isUnknown = true}, false);
        row("read-only disk", file, {.writeError = EROFS}, true);
        row("immutable file", file, {.writeError = EPERM}, true);
        for (const char* folder : {"share/applications", "share", "", "/"}) {
            const auto name = [folder](const char* what) {
                return QByteArray(QByteArray(what) + " " + (*folder ? folder : "test folder"));
            };
            row(name("owner of").constData(), folder, {.owner = 1000}, false);
            row(name("group writes").constData(), folder, {.extraMode = 0020}, false);
            row(name("others write").constData(), folder, {.extraMode = 0002}, false);
            row(name("access list of").constData(), folder, {.writeError = 0}, false);
            row(name("unclear right of").constData(), folder, {.writeError = EIO}, false);
            row(name("no data of").constData(), folder, {.isUnknown = true}, false);
            row(name("sticky").constData(), folder, {.extraMode = 01022}, true);
            row(name("sticky, of the user,").constData(), folder, {.owner = 1000, .extraMode = 01022}, false);
            row(name("sticky, and the user writes").constData(), folder, {.extraMode = 01022, .writeError = 0}, false);
        }
    }

    void oneBadRight()
    {
        QFETCH(QByteArray, path);
        QFETCH(Rights, rights);
        QFETCH(bool, isSystemApp);
        SystemCalls::setRights(path == "/" ? path : at(path.constData()), rights);
        QCOMPARE(has("share/applications/app.desktop"), isSystemApp);
    }

    /// Such as the folder of flatpak in the home. An entry in it can lead to
    /// any file of root.
    void folderThatTheUserWrites_data()
    {
        QTest::addColumn<Rights>("rights");
        QTest::newRow("owner") << Rights{.owner = 1000};
        QTest::newRow("others") << Rights{.extraMode = 0002};
        QTest::newRow("access list") << Rights{.writeError = 0};
    }

    void folderThatTheUserWrites()
    {
        QFETCH(Rights, rights);
        put("flatpak/applications/x");
        link("flatpak/applications/linked.desktop", at("other/outside.desktop"));
        const AppFolders folders{.user = {}, .system = {at("flatpak/applications")}};
        QVERIFY(has("other/outside.desktop", folders));
        SystemCalls::setRights(at("flatpak"), rights);
        QVERIFY(!has("other/outside.desktop", folders));
    }

    void subfolderThatTheUserWrites()
    {
        put("share/applications/open/x");
        link("share/applications/open/linked.desktop", at("other/outside.desktop"));
        QVERIFY(has("other/outside.desktop"));
        SystemCalls::setRights(at("share/applications/open"), {.owner = 1000});
        QVERIFY(!has("other/outside.desktop"));
    }

    void removedFile()
    {
        const auto file = openToRead(AT_FDCWD, at("share/applications/app.desktop"));
        QVERIFY(file);
        QCOMPARE(::unlink(at("share/applications/app.desktop").constData()), 0);
        put("share/applications/app.desktop");
        const AppFolders folders{.user = {}, .system = {at("share/applications")}};
        QVERIFY(!SystemApps(folders).has(*file));
    }

    /// The kernel puts " (deleted)" behind the path of a removed file, and that
    /// is the name of another file here. The open file is still an entry of the
    /// folder, by its second name.
    void pathThatLeadsToAnotherFile()
    {
        const QByteArray name = at("other/outside.desktop");
        QCOMPARE(::link(name.constData(), at("share/applications/second.desktop").constData()), 0);
        const auto file = openToRead(AT_FDCWD, name);
        QVERIFY(file);
        const AppFolders folders{.user = {}, .system = {at("share/applications")}};
        QVERIFY(SystemApps(folders).has(*file));
        QCOMPARE(::unlink(name.constData()), 0);
        put("other/outside.desktop (deleted)");
        QVERIFY(!SystemApps(folders).has(*file));
    }

    void environmentNamesTheFolders()
    {
        qputenv("XDG_DATA_DIRS", "/a:relative::/b/");
        AppFolders folders = appFoldersFromEnvironment();
        QCOMPARE(folders.system, (QByteArrayList{"/a/applications", "/b//applications"}));
        QCOMPARE(folders.user, QFile::encodeName(s_guard->home()) + "/.local/share/applications");
        qunsetenv("XDG_DATA_DIRS");
        folders = appFoldersFromEnvironment();
        QCOMPARE(folders.system, (QByteArrayList{"/usr/local/share/applications", "/usr/share/applications"}));
    }

    void folderOfAnApp()
    {
        const AppFolders folders{.user = at("home/applications"), .system = {at("share/applications")}};
        const auto isIn = [&folders](const char* path) {
            return isInAppFolder(Descriptor(::open(at(path).constData(), O_PATH | O_DIRECTORY | O_CLOEXEC)), folders);
        };
        QVERIFY(isIn("share/applications"));
        QVERIFY(isIn("share/applications/kde"));
        QVERIFY(isIn("home/applications"));
        QVERIFY(!isIn("other"));
        QVERIFY(!isIn("share"));
        QVERIFY(!isIn("share/applications/../../other"));
        QVERIFY(QDir().mkpath(QFile::decodeName(at("share/applications-2"))));
        QVERIFY(!isIn("share/applications-2"));
        link("share/applications/out", at("other"));
        QVERIFY(!isIn("share/applications/out"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication app(argc, argv);
    SystemAppsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_systemapps.moc"
