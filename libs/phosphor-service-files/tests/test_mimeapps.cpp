// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The rules of the MIME applications specification 1.0.1, and the save of
// mimeapps.list. All folders are in the temporary folder of FileTestGuard.

#include "appcatalog.h"
#include "appchoice.h"
#include "descriptor.h"
#include "filetestguard.h"
#include "filetype.h"
#include "mimeapps.h"
#include "mimeappsfile.h"
#include "renamecalls.h"

#include <PhosphorServiceFiles/FileType.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMimeDatabase>
#include <QMimeType>
#include <QSet>
#include <QStandardPaths>
#include <QTest>
#include <QtEndian>

#include <algorithm>
#include <array>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <functional>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;

namespace {

const FileTestGuard* s_guard = nullptr;

struct TestFile
{
    /// Below the folder of the test, or absolute.
    QByteArray path;
    QByteArray content;
};
using TestFiles = QList<TestFile>;

QByteArray root()
{
    return QFile::encodeName(s_guard->root()) + "/tree";
}

/// The file of the user that the library changes.
QByteArray userFile()
{
    return root() + "/config/mimeapps.list";
}

bool write(const QByteArray& path, const QByteArray& content)
{
    const QByteArray folder = path.first(path.lastIndexOf('/'));
    s_guard->check(QFile::decodeName(folder));
    if (!QDir().mkpath(QFile::decodeName(folder))) {
        return false;
    }
    // A QFile cannot name each file.
    std::FILE* const file = std::fopen(path.constData(), "we");
    const bool ok = file && std::fwrite(content.constData(), 1, size_t(content.size()), file) == size_t(content.size());
    return file && std::fclose(file) == 0 && ok;
}

QByteArray read(const QByteArray& path)
{
    QFile file(QFile::decodeName(path));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(no file)");
}

/// The names in the folder of the user, to find what a save left there.
QStringList leftNames(const char* folder = "/config")
{
    return QDir(QFile::decodeName(root() + folder)).entryList(QDir::Files | QDir::Hidden | QDir::System, QDir::Name);
}

QStringList onlyTheList()
{
    return {QStringLiteral("mimeapps.list")};
}

QByteArray app(const QByteArray& types, const QByteArray& more = {})
{
    return "[Desktop Entry]\nType=Application\nName=App\nExec=app %F\nMimeType=" + types + '\n' + more;
}

/// The places of the specification: two folders of settings and two of apps.
MimeAppsPlaces places()
{
    return {.userConfig = root() + "/config", .systemConfig = {root() + "/xdg"}, .desktops = {"Test", "Other"}};
}
AppFolders appFolders()
{
    return {.user = root() + "/data/applications", .system = {root() + "/system/applications"}};
}

struct Answer
{
    QByteArray defaultApp;
    QByteArrayList apps;
};

Answer ask(const QString& type)
{
    AppCatalog catalog;
    catalog.refresh(appFolderList(appFolders()), {}, std::atomic<bool>(false));
    const MimeAppsFiles files = readMimeAppsFiles(places(), appFolders());
    const QByteArrayList desktops = places().desktops;
    const QProcessEnvironment variables = QProcessEnvironment::systemEnvironment();
    const AppChoice choice{.catalog = catalog, .files = files, .desktops = desktops, .variables = variables};
    const QList<TypeNames> types = typesToAsk(type);
    Answer answer;
    if (const InstalledApp* const best = choice.defaultApp(types)) {
        answer.defaultApp = best->id;
    }
    const auto apps = choice.appsOf(types);
    for (const InstalledApp* one : apps) {
        answer.apps.append(one->id);
    }
    return answer;
}

} // namespace

Q_DECLARE_METATYPE(TestFile)

class MimeAppsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(
            !QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("mime/mime.cache")).isEmpty(),
            "No MIME database. Install shared-mime-info, with its folder in XDG_DATA_DIRS at the configure.");
    }

    void init()
    {
        s_guard->checkEnvironment();
        RenameCalls::reset();
        const QString path = QFile::decodeName(root());
        s_guard->check(path);
        QDir(path).removeRecursively();
        QVERIFY(QDir().mkpath(path));
        qputenv("PATH", QByteArray(root() + "/bin"));
    }

    void rules_data()
    {
        QTest::addColumn<TestFiles>("files");
        QTest::addColumn<QString>("type");
        QTest::addColumn<QByteArray>("defaultApp");
        QTest::addColumn<QByteArrayList>("apps");
        const QString png = QStringLiteral("image/png");
        const QByteArray sys = "system/applications/";
        const QByteArray own = "data/applications/";
        const QByteArray list = "config/mimeapps.list";
        const auto defaults = [](const QByteArray& line) {
            return QByteArray("[Default Applications]\n" + line + '\n');
        };
        const auto added = [](const QByteArray& line) {
            return QByteArray("[Added Associations]\n" + line + '\n');
        };
        const auto removed = [](const QByteArray& line) {
            return QByteArray("[Removed Associations]\n" + line + '\n');
        };
        const auto row = [](const char* name, const TestFiles& files, const QString& type, const QByteArray& best,
                            const QByteArrayList& apps) {
            QTest::newRow(name) << files << type << best << apps;
        };
        const TestFile a{sys + "a.desktop", app("image/png;")};
        const TestFile b{sys + "b.desktop", app("image/png;")};
        const TestFile c{sys + "c.desktop", app("audio/flac;")};

        row("no app", {c}, png, {}, {});
        row("only MimeType", {a, b}, png, "a.desktop", {"a.desktop", "b.desktop"});

        // Section 2: the order of the files.
        const QByteArrayList order{"config/test-mimeapps.list", "config/other-mimeapps.list", "config/mimeapps.list",
                                   "xdg/test-mimeapps.list",    "xdg/other-mimeapps.list",    "xdg/mimeapps.list",
                                   own + "test-mimeapps.list",  own + "other-mimeapps.list",  own + "mimeapps.list",
                                   sys + "test-mimeapps.list",  sys + "other-mimeapps.list",  sys + "mimeapps.list"};
        for (qsizetype i = 0; i < order.size(); ++i) {
            // Each less important file names the other app.
            TestFiles files{a, b, {order[i], defaults("image/png=b.desktop")}};
            for (qsizetype j = i + 1; j < order.size(); ++j) {
                files.append({order[j], defaults("image/png=a.desktop")});
            }
            row(QByteArray("default of " + order[i]).constData(), files, png, "b.desktop", {"a.desktop", "b.desktop"});
        }
        row("file of another desktop", {a, b, {"config/gnome-mimeapps.list", defaults("image/png=b.desktop")}}, png,
            "a.desktop", {"a.desktop", "b.desktop"});
        row("a desktop file adds and removes nothing",
            {a, c, {"config/test-mimeapps.list", added("image/png=c.desktop") + removed("image/png=a.desktop")}}, png,
            "a.desktop", {"a.desktop"});

        // Section 3: the associations.
        row("added comes first, in its order", {a, b, c, {list, added("image/png=c.desktop;b.desktop;")}}, png,
            "c.desktop", {"c.desktop", "b.desktop", "a.desktop"});
        row("removed", {a, b, {list, removed("image/png=a.desktop;")}}, png, "b.desktop", {"b.desktop"});
        row("a later file cannot add what an earlier one removed",
            {a, b, {list, removed("image/png=a.desktop;")}, {"xdg/mimeapps.list", added("image/png=a.desktop;")}}, png,
            "b.desktop", {"b.desktop"});
        row("a later file cannot remove what an earlier one added",
            {a,
             c,
             {list, added("image/png=c.desktop;")},
             {"xdg/mimeapps.list", removed("image/png=c.desktop;a.desktop")}},
            png, "c.desktop", {"c.desktop"});
        row("a file of the system changes no app of the user",
            {{own + "a.desktop", app("image/png;")},
             {own + "c.desktop", app("audio/flac;")},
             a,
             c,
             {sys + "mimeapps.list", added("image/png=c.desktop") + removed("image/png=a.desktop")}},
            png, "a.desktop", {"a.desktop"});
        row("added, but not installed", {a, {list, added("image/png=gone.desktop;")}}, png, "a.desktop", {"a.desktop"});
        row("app of the user comes first", {{own + "b.desktop", app("image/png;")}, a, b}, png, "b.desktop",
            {"b.desktop", "a.desktop"});
        row("app of the user with other types hides the one of the system",
            {{own + "a.desktop", app("audio/flac;")}, a, b}, png, "b.desktop", {"b.desktop"});

        // Section 4: the default.
        row("first one that is installed", {a, b, {list, defaults("image/png=gone.desktop;b.desktop;a.desktop")}}, png,
            "b.desktop", {"a.desktop", "b.desktop"});
        row("default with no association", {a, c, {list, defaults("image/png=c.desktop;")}}, png, "c.desktop",
            {"a.desktop", "c.desktop"});
        row("default of this desktop with no association",
            {a, c, {"config/test-mimeapps.list", defaults("image/png=c.desktop;")}}, png, "c.desktop",
            {"a.desktop", "c.desktop"});
        row("second default with no association", {a, b, c, {list, defaults("image/png=b.desktop;c.desktop")}}, png,
            "b.desktop", {"a.desktop", "b.desktop", "c.desktop"});
        row("default with no association that takes no document",
            {a,
             {sys + "n.desktop", "[Desktop Entry]\nType=Application\nName=N\nExec=app\n"},
             {list, defaults("image/png=n.desktop;")}},
            png, "a.desktop", {"a.desktop"});
        row("default with an added association",
            {a, c, {list, defaults("image/png=c.desktop;") + added("image/png=c.desktop")}}, png, "c.desktop",
            {"c.desktop", "a.desktop"});
        row("default that the same file removes",
            {a, b, {list, defaults("image/png=b.desktop;") + removed("image/png=b.desktop")}}, png, "b.desktop",
            {"a.desktop", "b.desktop"});
        row("default that an earlier file removed",
            {a, b, {list, removed("image/png=b.desktop")}, {"xdg/mimeapps.list", defaults("image/png=b.desktop;")}},
            png, "a.desktop", {"a.desktop"});
        row("default of the system names an app of the user",
            {{own + "b.desktop", app("image/png")}, a, {sys + "mimeapps.list", defaults("image/png=b.desktop")}}, png,
            "b.desktop", {"b.desktop", "a.desktop"});

        // The parents.
        const QString source = QStringLiteral("text/x-csrc");
        const TestFile text{sys + "t.desktop", app("text/plain;")};
        const TestFile code{sys + "x.desktop", app("text/x-csrc;")};
        row("app of the parent", {text}, source, "t.desktop", {"t.desktop"});
        row("the type comes before the default of its parent", {text, code, {list, defaults("text/plain=t.desktop")}},
            source, "x.desktop", {"x.desktop", "t.desktop"});
        row("removed for the parent, added for the type",
            {text, {list, removed("text/plain=t.desktop")}, {"xdg/mimeapps.list", added("text/x-csrc=t.desktop")}},
            source, "t.desktop", {"t.desktop"});
        row("app of the special type for the parent", {code}, QStringLiteral("text/plain"), {}, {});
        row("folder",
            {{sys + "d.desktop", app("inode/directory;")}, {sys + "o.desktop", app("application/octet-stream;")}},
            QStringLiteral("inode/directory"), "d.desktop", {"d.desktop"});
        row("scheme", {{sys + "w.desktop", app("x-scheme-handler/https;")}, text},
            QStringLiteral("x-scheme-handler/https"), "w.desktop", {"w.desktop"});
        row("other name of the type",
            {{sys + "o.desktop", app("application/pdf;")},
             {sys + "p.desktop", app("application/x-pdf;")},
             {list, defaults("application/x-pdf=p.desktop")}},
            QStringLiteral("application/pdf"), "p.desktop", {"o.desktop", "p.desktop"});

        // The keys of the Desktop Entry Specification.
        const auto with = [&](const QByteArray& line) {
            return TestFile{own + "a.desktop", app("image/png;", line + '\n')};
        };
        const TestFile chosen{list, defaults("image/png=a.desktop")};
        const QByteArrayList both{"a.desktop", "b.desktop"};
        row("Hidden", {with("Hidden=true"), a, b}, png, "b.desktop", {"b.desktop"});
        row("Hidden and nothing else", {{own + "a.desktop", "[Desktop Entry]\nHidden=true\n"}, a, b}, png, "b.desktop",
            {"b.desktop"});
        row("Hidden is the default", {with("Hidden=true"), a, b, chosen}, png, "b.desktop", {"b.desktop"});
        row("NoDisplay", {with("NoDisplay=true"), b}, png, "a.desktop", both);
        row("TryExec is missing", {with("TryExec=gone"), a, b}, png, "b.desktop", {"b.desktop"});
        row("OnlyShowIn of another desktop", {with("OnlyShowIn=GNOME;"), b}, png, "b.desktop", both);
        row("OnlyShowIn of another desktop, and a file names it", {with("OnlyShowIn=GNOME;"), b, chosen}, png,
            "a.desktop", both);
        row("OnlyShowIn of this desktop", {with("OnlyShowIn=GNOME;Other;"), b}, png, "a.desktop", both);
        row("NotShowIn", {with("NotShowIn=Test;"), b}, png, "b.desktop", both);
        row("an app that takes no file",
            {{own + "a.desktop", "[Desktop Entry]\nType=Application\nName=A\nExec=app\nMimeType=image/png;\n"}, b}, png,
            "b.desktop", {"b.desktop"});
        row("subfolder", {{sys + "sub/a.desktop", app("image/png;")}, {list, defaults("image/png=sub-a.desktop")}}, png,
            "sub-a.desktop", {"sub-a.desktop"});
        const QByteArray evil = "image/png=../../evil.desktop;" + root() + "/evil.desktop;";
        row("a path is no id", {a, {"evil.desktop", app("image/png;")}, {list, defaults(evil) + added(evil)}}, png,
            "a.desktop", {"a.desktop"});
        row("comments and spaces",
            {a, b, {list, "# image/png=a.desktop\r\n[Default Applications]\r\n#x\r\nimage/png = b.desktop ;\r\n"}}, png,
            "b.desktop", both);
    }

    void rules()
    {
        QFETCH(const TestFiles, files);
        QFETCH(const QString, type);
        for (const TestFile& file : files) {
            QVERIFY(write(root() + '/' + file.path, file.content));
        }
        const Answer answer = ask(type);
        QTEST(answer.defaultApp, "defaultApp");
        QTEST(answer.apps, "apps");
    }

    void unreadableFileIsAFault()
    {
        QVERIFY(QDir().mkpath(QFile::decodeName(userFile()))); // a folder in its place
        const MimeAppsFiles files = readMimeAppsFiles(places(), appFolders());
        QCOMPARE(files.faults.size(), 1);
        QVERIFY(files.faults.constFirst().contains(QLatin1String("mimeapps.list")));
    }

    // --- The changes of the text ---

    void changes_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("after");
        const auto row = [](const char* name, const QByteArray& before, const QByteArray& after) {
            QTest::newRow(name) << before << after;
        };
        row("empty", "", "[Default Applications]\nimage/png=n.desktop;\n");
        row("other default", "[Default Applications]\nimage/png=a.desktop\n",
            "[Default Applications]\nimage/png=n.desktop;a.desktop;\n");
        row("moves to the front", "[Default Applications]\nimage/png=a.desktop;n.desktop;\n",
            "[Default Applications]\nimage/png=n.desktop;a.desktop;\n");
        row("no change", "[Default Applications]\nimage/png=n.desktop", "[Default Applications]\nimage/png=n.desktop");
        const QByteArray start =
            "# mine\n\n[X-Group]\nimage/png=z\nname[de]=\"x\n\n[Default Applications]\n"
            "text/plain=t.desktop\n  image/png\t=  ";
        const QByteArray end = " \n#image/png=c\n\n\n[Added Associations]\nimage/png=b.desktop;\n\xFF\xFE=\x01\n";
        row("all else stays", start + "a.desktop" + end, start + "n.desktop;a.desktop;" + end);
        row("new key behind the last one of the group", "[Default Applications]\ntext/plain=t.desktop\n\n[X]\na=b\n",
            "[Default Applications]\ntext/plain=t.desktop\nimage/png=n.desktop;\n\n[X]\na=b\n");
        row("no line break at the end", "[X]\na=b", "[X]\na=b\n\n[Default Applications]\nimage/png=n.desktop;\n");
        row("no line break at the end of the group", "[Default Applications]\na/b=c",
            "[Default Applications]\na/b=c\nimage/png=n.desktop;\n");
        row("line ends of another system", "[X]\r\n[Default Applications]\r\nimage/png=a.desktop\r\n",
            "[X]\r\n[Default Applications]\r\nimage/png=n.desktop;a.desktop;\r\n");
        row("new group with the line ends of another system", "[X]\r\na=b\r\n",
            "[X]\r\na=b\r\n\r\n[Default Applications]\r\nimage/png=n.desktop;\r\n");
        const QByteArray twice = "[Default Applications]\nimage/png=a.desktop\n[Default Applications]\nimage/png=";
        row("the last line of a key counts", twice + "b.desktop\n", twice + "n.desktop;b.desktop;\n");
        const QByteArray deleted = "[Default Applications]\nimage/png[$d]\n";
        row("key that KDE deleted", deleted, deleted + "image/png=n.desktop;\n");
        const QByteArray later = "[Default Applications]\nimage/png=n.desktop\nimage/png[$d]\na/b=c\n";
        row("key that KDE deleted later", later, later + "image/png=n.desktop;\n");
        const QByteArray earlier = deleted + "image/png=";
        row("key that came back", earlier + "a.desktop\n", earlier + "n.desktop;a.desktop;\n");
        row("empty value", "[Default Applications]\nimage/png=\n", "[Default Applications]\nimage/png=n.desktop;\n");
    }

    void changes()
    {
        QFETCH(const QByteArray, before);
        QFETCH(const QByteArray, after);
        QCOMPARE(withDefaultApp(before, "image/png", "n.desktop"), after);
        // A second change finds nothing to do, and the reader agrees.
        QCOMPARE(withDefaultApp(after, "image/png", "n.desktop"), after);
        QCOMPARE(parseMimeApps(after).defaults.value("image/png").value(0), QByteArray("n.desktop"));
    }

    void changesOfTheAssociations()
    {
        const QByteArray before =
            "[Added Associations]\nimage/png=a.desktop;\n[Removed Associations]\n"
            "image/png=b.desktop;n.desktop;\nimage/x-old=n.desktop\n";
        QCOMPARE(withAddedApp(before, "image/png", "n.desktop"),
                 QByteArray("[Added Associations]\nimage/png=a.desktop;n.desktop;\n[Removed Associations]\n"
                            "image/png=b.desktop;n.desktop;\nimage/x-old=n.desktop\n"));
        QCOMPARE(withAddedApp(before, "image/png", "a.desktop"), before);
        QCOMPARE(withoutRemovedApp(before, {"image/png", "image/x-old"}, "n.desktop"),
                 QByteArray("[Added Associations]\nimage/png=a.desktop;\n[Removed Associations]\n"
                            "image/png=b.desktop;\nimage/x-old=\n"));
        QCOMPARE(withoutRemovedApp(before, {"image/png"}, "z.desktop"), before);
    }

    /// It counts for its file only, as KDE reads each file on its own.
    void deletedKey()
    {
        const MimeAppsList list = parseMimeApps(
            "[Default Applications]\na/b=x.desktop\nc/d=x.desktop\na/b[$d]\n[Added Associations]\na/b=y.desktop\n");
        QVERIFY(!list.defaults.contains("a/b"));
        QCOMPARE(list.defaults.value("c/d"), QByteArrayList{"x.desktop"});
        QCOMPARE(list.added.value("a/b"), QByteArrayList{"y.desktop"});
    }

    // --- The save ---

    static std::expected<void, SaveProblem> addLine()
    {
        return changeUserMimeApps(places(), [](const QByteArray& content) {
            return std::expected<QByteArray, QString>((content.isEmpty() ? "[X]\n" : content) + "new=1\n");
        });
    }

    void saveMakesTheFile()
    {
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    void saveKeepsTheRights()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        QCOMPARE(::chmod(userFile().constData(), 0640), 0);
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nold=1\nnew=1\n"));
        struct stat info{};
        QCOMPARE(::stat(userFile().constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, 0640u);
        QCOMPARE(leftNames(), onlyTheList());
    }

    void saveKeepsTheGroup_data()
    {
        QTest::addColumn<int>("ownerError");
        QTest::newRow("allowed") << 0;
        QTest::newRow("not allowed") << EPERM;
    }

    /// The rights of the group must not go to another group.
    void saveKeepsTheGroup()
    {
        QFETCH(const int, ownerError);
        std::array<gid_t, 64> groups{};
        const int count = ::getgroups(int(groups.size()), groups.data());
        const auto end = groups.cbegin() + qMax(count, 0);
        const auto other = std::find_if(groups.cbegin(), end, [](gid_t group) {
            return group != ::getegid();
        });
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        if (other == end || ::chown(userFile().constData(), uid_t(-1), *other) != 0) {
            QSKIP("needs a user with a second group");
        }
        QCOMPARE(::chmod(userFile().constData(), 0664), 0);
        RenameCalls::setOwnerError(ownerError);
        QVERIFY(addLine());
        struct stat info{};
        QCOMPARE(::stat(userFile().constData(), &info), 0);
        QCOMPARE(info.st_gid, ownerError == 0 ? *other : ::getegid());
        QCOMPARE(info.st_mode & 07777, ownerError == 0 ? 0664u : 0604u);
    }

    /// The bits of the group are the limit of an access list, and the new file
    /// has none.
    void accessListGivesTheGroupNothing()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        // Version 2, and then tag, rights and id of each entry: the owner, one
        // user, the group, the limit and all others.
        const auto entry = [](quint16 tag, quint16 rights, quint32 id = ~0u) {
            QByteArray bytes(8, Qt::Uninitialized);
            qToLittleEndian(tag, bytes.data());
            qToLittleEndian(rights, bytes.data() + 2);
            qToLittleEndian(id, bytes.data() + 4);
            return bytes;
        };
        const QByteArray list = QByteArray("\2\0\0\0", 4) + entry(0x01, 6) + entry(0x02, 6, 12345) + entry(0x04, 0)
            + entry(0x10, 6) + entry(0x20, 0);
        if (::setxattr(userFile().constData(), "system.posix_acl_access", list.constData(), size_t(list.size()), 0)
            != 0) {
            QSKIP("the disk has no access lists");
        }
        struct stat info{};
        QCOMPARE(::stat(userFile().constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, 0660u);
        QVERIFY(addLine());
        QCOMPARE(::stat(userFile().constData(), &info), 0);
        QCOMPARE(info.st_mode & 07777, 0600u);
    }

    void linkStaysALink_data()
    {
        QTest::addColumn<int>("flagError");
        QTest::newRow("exchange") << 0;
        QTest::newRow("disk with no exchange") << EINVAL;
    }

    void linkStaysALink()
    {
        QFETCH(const int, flagError);
        RenameCalls::setFlagError(flagError);
        const QByteArray target = root() + "/dotfiles/apps";
        QVERIFY(write(target, "[X]\nold=1\n"));
        QVERIFY(QDir().mkpath(QFile::decodeName(root() + "/config")));
        QCOMPARE(::symlink("../dotfiles/apps", userFile().constData()), 0);
        QVERIFY(addLine());
        QVERIFY(QFileInfo(QFile::decodeName(userFile())).isSymLink());
        QCOMPARE(read(target), QByteArray("[X]\nold=1\nnew=1\n"));
        QCOMPARE(leftNames("/dotfiles"), QStringList{QStringLiteral("apps")});

        // The place of its target can be a disk that is not there now.
        QCOMPARE(::unlink(target.constData()), 0);
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(saved.error().error, ENOENT);
        QVERIFY(QFileInfo(QFile::decodeName(userFile())).isSymLink());
        QCOMPARE(leftNames("/dotfiles"), QStringList{});
    }

    void saveRefuses_data()
    {
        QTest::addColumn<int>("fileMode");
        QTest::addColumn<int>("folderMode");
        QTest::newRow("no right to read") << 0200 << 0700;
        QTest::newRow("no right to write") << 0400 << 0700;
        QTest::newRow("no right to write in the folder") << 0600 << 0500;
    }

    void saveRefuses()
    {
        QFETCH(const int, fileMode);
        QFETCH(const int, folderMode);
        if (::geteuid() == 0) {
            QSKIP("root has each right");
        }
        const QByteArray folder = root() + "/config";
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        QCOMPARE(::chmod(userFile().constData(), mode_t(fileMode)), 0);
        QCOMPARE(::chmod(folder.constData(), mode_t(folderMode)), 0);
        const auto saved = addLine();
        QCOMPARE(::chmod(folder.constData(), 0700), 0);
        QCOMPARE(::chmod(userFile().constData(), 0600), 0);
        QVERIFY(!saved);
        QCOMPARE(saved.error().error, EACCES);
        QVERIFY(saved.error().reason.contains(QLatin1String("nothing changed")));
        QCOMPARE(read(userFile()), QByteArray("[X]\nold=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    void largeFileStays()
    {
        const QByteArray large(1024 * 1024 + 1, '#');
        QVERIFY(write(userFile(), large));
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(saved.error().error, EFBIG);
        QCOMPARE(read(userFile()), large);
    }

    void failedFlushChangesNothing_data()
    {
        QTest::addColumn<int>("flagError");
        QTest::addColumn<bool>("isThere");
        QTest::newRow("exchange") << 0 << true;
        QTest::newRow("new file") << 0 << false;
        QTest::newRow("disk with no exchange") << EINVAL << true;
        QTest::newRow("new file on a disk with no exchange") << EINVAL << false;
    }

    /// The content is on the disk before the file gets its name.
    void failedFlushChangesNothing()
    {
        QFETCH(const int, flagError);
        QFETCH(const bool, isThere);
        const QByteArray before = isThere ? QByteArray("[X]\nold=1\n") : QByteArray("(no file)");
        if (isThere) {
            QVERIFY(write(userFile(), before));
        }
        RenameCalls::setFlagError(flagError);
        RenameCalls::setSyncError(EIO);
        bool isRenamed = false;
        RenameCalls::setBefore([&isRenamed] {
            isRenamed = true;
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(saved.error().error, EIO);
        QVERIFY(saved.error().reason.contains(QLatin1String("nothing changed")));
        QVERIFY(!isRenamed);
        QCOMPARE(RenameCalls::syncCount(), 1);
        QCOMPARE(read(userFile()), before);
        QCOMPARE(leftNames(), isThere ? onlyTheList() : QStringList());
    }

    void damagedFileStays_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<bool>("isValid");
        QTest::newRow("NUL in a value") << QByteArray("[X]\na=b\0c\n", 10) << false;
        QTest::newRow("NUL in a comment") << QByteArray("# a\0b\n[X]\n", 11) << false;
        QTest::newRow("picture") << QByteArray("\x89PNG\r\n\x1a\n\x01\x02") << false;
        QTest::newRow("key before the first group") << QByteArray("# x\na=b\n[X]\nc=d\n") << false;
        QTest::newRow("group with no end") << QByteArray("[X]\na=b\n[Default Applications\nc/d=e\n") << false;
        QTest::newRow("line with no value") << QByteArray("[X]\na=b\nsome text\n") << false;
        QTest::newRow("line with no key") << QByteArray("[X]\n =b\n") << false;
        QTest::newRow("last line is cut") << QByteArray("[X]\na=b\nimage/pn") << false;
        QTest::newRow("unknown groups and keys")
            << QByteArray("\n# x\n  # y\n[X-Y z][$i]\r\na[de]=\r\n\t\n [Z] \nk\xFF=\x01=;=\n") << true;
        QTest::newRow("key that KDE deleted") << QByteArray("[X]\nimage/png[$d]\n  a/b [$id] \r\n") << true;
        QTest::newRow("other option with no value") << QByteArray("[X]\nimage/png[$e]\n") << false;
        QTest::newRow("language with no value") << QByteArray("[X]\nname[d]\n") << false;
        QTest::newRow("deleted key with no name") << QByteArray("[X]\n =x\n") << false;
        QTest::newRow("deleted key with no end") << QByteArray("[X]\nimage/png[$d\n") << false;
        QTest::newRow("deleted key before the first group") << QByteArray("image/png[$d]\n[X]\n") << false;
        QTest::newRow("only a comment") << QByteArray("# x\n") << true;
        QTest::newRow("only blanks") << QByteArray(" \n\n") << true;
    }

    void damagedFileStays()
    {
        QFETCH(const QByteArray, content);
        QFETCH(const bool, isValid);
        QVERIFY(write(userFile(), content));
        const auto saved = addLine();
        QCOMPARE(saved.has_value(), isValid);
        QCOMPARE(read(userFile()), isValid ? QByteArray(content + "new=1\n") : content);
        QCOMPARE(leftNames(), onlyTheList());
        if (!isValid) {
            QCOMPARE(saved.error().kind, SaveProblem::Kind::Damaged);
            QVERIFY(saved.error().reason.contains(QLatin1String("nothing changed")));
        }
    }

    void refusedChangeStays()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        const auto saved = changeUserMimeApps(places(), [](const QByteArray&) -> std::expected<QByteArray, QString> {
            return std::unexpected(QStringLiteral("no"));
        });
        QVERIFY(!saved);
        QCOMPARE(saved.error().kind, SaveProblem::Kind::Refused);
        QCOMPARE(read(userFile()), QByteArray("[X]\nold=1\n"));
    }

    /// KDE programs take this lock.
    void lockOfAnotherProgram()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        QLockFile lock(QFile::decodeName(userFile()) + QLatin1String(".lock"));
        QVERIFY(lock.tryLock(0));
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(saved.error().kind, SaveProblem::Kind::Busy);
        QCOMPARE(read(userFile()), QByteArray("[X]\nold=1\n"));
        lock.unlock();
        QVERIFY(addLine());
    }

    void writeOfAnotherProgramStays_data()
    {
        QTest::addColumn<bool>("isThere");
        QTest::addColumn<bool>("isAfter");
        QTest::newRow("the file is new") << false << false;
        QTest::newRow("before the exchange") << true << false;
        QTest::newRow("after the exchange") << true << true;
    }

    /// A program that takes no lock replaces the file at the worst moment.
    void writeOfAnotherProgramStays()
    {
        QFETCH(const bool, isThere);
        QFETCH(const bool, isAfter);
        QVERIFY(QDir().mkpath(QFile::decodeName(root() + "/config")));
        if (isThere) {
            QVERIFY(write(userFile(), "[X]\nold=1\n"));
        }
        bool isWritten = false;
        const auto other = [&isWritten] {
            // As g_file_set_contents() does.
            isWritten = write(userFile() + ".other", "[X]\nold=1\nother=1\n")
                && ::rename(QByteArray(userFile() + ".other").constData(), userFile().constData()) == 0;
        };
        if (isAfter) {
            RenameCalls::setAfter(other);
        } else {
            RenameCalls::setBefore(other);
        }
        QVERIFY(addLine());
        QVERIFY(isWritten);
        // After the exchange, the other program replaced our file, as each
        // later write does.
        QCOMPARE(read(userFile()), QByteArray(isAfter ? "[X]\nold=1\nother=1\n" : "[X]\nold=1\nother=1\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    /// The second program writes while the file of the first one comes back.
    void twoWritesDuringOneSave()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setBefore([] {
            write(userFile(), "[X]\nfirst=1\n");
            RenameCalls::setBefore([] { // directly before the way back
                write(userFile(), "[X]\nsecond=1\n");
            });
        });
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nsecond=1\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    void renameThatWasDone_data()
    {
        QTest::addColumn<int>("writes");
        QTest::addColumn<int>("flagError");
        QTest::addColumn<int>("number");
        QTest::addColumn<int>("errorNumber");
        for (const int error : {EIO, EEXIST, ENOENT, EINVAL}) {
            const auto add = [error](const char* what, int writes, int flagError, int number) {
                QTest::addRow("%s, error %d", what, error) << writes << flagError << number << error;
            };
            add("new list", -1, 0, 1);
            add("new list with a hard link", -1, EINVAL, 1);
            add("exchange", 0, 0, 1);
            add("disk with no exchange", 0, EINVAL, 1);
            add("way back", 1, 0, 2);
            add("newest list comes back", 2, 0, 3);
        }
    }

    /// The disk gives the list its new place and reports an error. `writes` counts the writes of
    /// another program during the save, and -1 is a list that is not there yet.
    void renameThatWasDone()
    {
        QFETCH(const int, writes);
        QFETCH(const int, flagError);
        QFETCH(const int, number);
        QFETCH(const int, errorNumber);
        if (writes >= 0) {
            QVERIFY(write(userFile(), "[X]\nold=1\n"));
        }
        if (writes > 0) {
            RenameCalls::setBefore([writes] {
                write(userFile(), "[X]\nfirst=1\n");
                if (writes > 1) {
                    RenameCalls::setBefore([] {
                        write(userFile(), "[X]\nsecond=1\n");
                    });
                }
            });
        }
        RenameCalls::setFlagError(flagError);
        RenameCalls::setLateFault(errorNumber, number);
        const auto saved = addLine();
        QVERIFY2(saved, saved ? "" : qPrintable(saved.error().reason));
        const QByteArray before = writes < 0 ? "" : writes == 0 ? "old=1\n" : writes == 1 ? "first=1\n" : "second=1\n";
        QCOMPARE(read(userFile()), QByteArray("[X]\n" + before + "new=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    void renameThatNobodyCanSee_data()
    {
        QTest::addColumn<int>("errorNumber");
        for (const int error : {EIO, EEXIST, ENOENT, EINVAL}) {
            QTest::addRow("error %d", error) << error;
        }
    }

    /// The disk does the exchange, and no look tells it. The save fails, and both lists stay.
    void renameThatNobodyCanSee()
    {
        QFETCH(const int, errorNumber);
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setLateFault(errorNumber, 1);
        RenameCalls::setAfter([] {
            RenameCalls::setFaultOnce("statx", EIO, 1);
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(read(userFile()), QByteArray("[X]\nold=1\nnew=1\n"));
        QCOMPARE(read(hiddenFile()), QByteArray("[X]\nold=1\n"));
        QVERIFY2(!saved.error().reason.contains(QLatin1String("nothing changed")), qPrintable(saved.error().reason));
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
    }

    /// A disk with no exchange takes the old list away and then fails. The only list has the hidden
    /// name, so it must stay.
    void replaceThatStopsInTheMiddle()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setFlagError(EINVAL);
        RenameCalls::setLateFault(EIO, 1);
        QByteArray hidden;
        RenameCalls::setBefore([&hidden] {
            hidden = hiddenFile();
        });
        RenameCalls::setAfter([&hidden] {
            ::rename(userFile().constData(), hidden.constData());
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(read(hiddenFile()), QByteArray("[X]\nold=1\nnew=1\n"));
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
        QVERIFY2(!saved.error().reason.contains(QLatin1String("nothing changed")), qPrintable(saved.error().reason));
    }

    /// The exchange is done with an error, and another program saves its list before the look. The
    /// old list has the hidden name, so something changed.
    void saveAfterAFalseFault()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setLateFault(EIO, 1);
        RenameCalls::setAfter([] {
            writeAsAnother("[X]\nother=1\n", true);
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(read(userFile()), QByteArray("[X]\nother=1\n"));
        QCOMPARE(read(hiddenFile()), QByteArray("[X]\nold=1\n"));
        QVERIFY2(!saved.error().reason.contains(QLatin1String("nothing changed")), qPrintable(saved.error().reason));
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
    }

    /// The second exchange brings the file of another program back, and the disk reports an error
    /// and refuses the look. So nobody knows which file has the hidden name.
    void wayBackThatNobodyCanSee()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setLateFault(EIO, 2);
        RenameCalls::setBefore([] {
            write(userFile(), "[X]\nother=1\n");
            RenameCalls::setBefore([] {
                RenameCalls::setAfter([] {
                    RenameCalls::setFaultOnce("statx", EIO, 1);
                });
            });
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(read(userFile()), QByteArray("[X]\nother=1\n"));
        QVERIFY2(saved.error().reason.contains(QLatin1String("Its file can be")), qPrintable(saved.error().reason));
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
    }

    /// The third exchange puts the newest file back into the list. The disk reports an error and
    /// refuses the look.
    void lastExchangeThatNobodyCanSee()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setLateFault(EIO, 3);
        RenameCalls::setBefore([] {
            write(userFile(), "[X]\nfirst=1\n");
            RenameCalls::setBefore([] {
                write(userFile(), "[X]\nsecond=1\n");
                RenameCalls::setBefore([] {
                    RenameCalls::setAfter([] {
                        RenameCalls::setFaultOnce("statx", EIO, 1);
                    });
                });
            });
        });
        const auto saved = addLine();
        QVERIFY(!saved);
        QCOMPARE(read(userFile()), QByteArray("[X]\nsecond=1\n"));
        QVERIFY2(saved.error().reason.contains(QLatin1String("Its file can be")), qPrintable(saved.error().reason));
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
    }

    /// Another program saves while the disk refuses the exchange. The plain rename must not take
    /// that list away.
    void saveDuringTheRefusedExchange()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setFlagError(EINVAL);
        RenameCalls::setAfterCall("renameat2", [] {
            write(userFile(), "[X]\nother=1\n");
        });
        const auto saved = addLine();
        QVERIFY2(saved, saved ? "" : qPrintable(saved.error().reason));
        QCOMPARE(read(userFile()), QByteArray("[X]\nother=1\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    /// The hidden file of a save, or nothing.
    static QByteArray hiddenFile()
    {
        for (const QString& name : leftNames()) {
            if (name.startsWith(QLatin1String(".mimeapps.list.phosphor-"))) {
                return root() + "/config/" + QFile::encodeName(name);
            }
        }
        return {};
    }

    /// Another program puts its file at the hidden name.
    static void replaceHiddenFile()
    {
        const QByteArray name = hiddenFile();
        if (!name.isEmpty() && write(root() + "/config/other", "precious")) {
            ::rename(QByteArray(root() + "/config/other").constData(), name.constData());
        }
    }

    void foreignFileAtTheHiddenNameStays_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<bool>("isThere");
        QTest::addColumn<bool>("isSaved");
        QTest::newRow("failed write") << QByteArray("fsync") << true << false;
        QTest::newRow("after the hard link") << QByteArray("linkat") << false << true;
        QTest::newRow("after the exchange") << QByteArray("openat") << true << true;
    }

    void foreignFileAtTheHiddenNameStays()
    {
        QFETCH(const QByteArray, function);
        QFETCH(const bool, isThere);
        QFETCH(const bool, isSaved);
        if (isThere) {
            QVERIFY(write(userFile(), "[X]\nold=1\n"));
        }
        if (function == "fsync") {
            RenameCalls::setSyncError(EIO);
        } else if (function == "linkat") {
            RenameCalls::setFlagError(EINVAL);
        }
        RenameCalls::setAfterCall(function.constData(), replaceHiddenFile);
        const auto saved = addLine();
        const QByteArray left = hiddenFile();
        QVERIFY(!left.isEmpty());
        QCOMPARE(read(left), QByteArray("precious"));
        QCOMPARE(saved.has_value(), isSaved);
        QCOMPARE(read(userFile()),
                 QByteArray(isThere ? "[X]\nold=1\n" : "[X]\n") + QByteArray(isSaved ? "new=1\n" : ""));
        if (!isSaved) {
            const QString name = QFileInfo(QFile::decodeName(left)).fileName();
            QVERIFY2(saved.error().reason.contains(name), qPrintable(saved.error().reason));
        }
    }

    static bool isHiddenFileNamed(const SaveProblem& problem)
    {
        const QString name = QFileInfo(QFile::decodeName(hiddenFile())).fileName();
        return !name.isEmpty() && problem.reason.contains(name);
    }

    /// Two programs write during the save. The third exchange brings the newest file
    /// back, and the file of the first program gets the hidden name. The library cannot
    /// know that the file which is there then is not the newest one.
    void foreignFileAfterTheThirdExchangeStays()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setBefore([] {
            write(userFile(), "[X]\nfirst=1\n");
            RenameCalls::setBefore([] {
                write(userFile(), "[X]\nsecond=1\n");
                RenameCalls::setBefore([] {
                    RenameCalls::setAfter(replaceHiddenFile);
                });
            });
        });
        const auto saved = addLine();
        QCOMPARE(read(userFile()), QByteArray("[X]\nsecond=1\n"));
        QVERIFY(!hiddenFile().isEmpty());
        QCOMPARE(read(hiddenFile()), QByteArray("precious"));
        QVERIFY(!saved);
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
    }

    void newestFileAtTheHiddenNameIsNamed_data()
    {
        QTest::addColumn<bool>("isFault");
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<bool>("isNewFile");
        QTest::newRow("the third exchange fails") << true << QByteArray("[X]\nsecond=1\n") << false;
        QTest::newRow("a third program writes") << false << QByteArray("[X]\nthird=1\n") << false;
        QTest::newRow("a third program saves a new file") << false << QByteArray("[X]\nthird=1\n") << true;
        QTest::newRow("a third program saves the first content again") << false << QByteArray("[X]\nfirst=1\n") << true;
    }

    /// Nothing more can bring it back, so the reason tells where it is.
    void newestFileAtTheHiddenNameIsNamed()
    {
        QFETCH(const bool, isFault);
        QFETCH(const QByteArray, content);
        QFETCH(const bool, isNewFile);
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setBefore([isFault, content, isNewFile] {
            write(userFile(), "[X]\nfirst=1\n");
            RenameCalls::setBefore([isFault, content, isNewFile] {
                write(userFile(), "[X]\nsecond=1\n");
                if (isFault) {
                    RenameCalls::setAfter([] {
                        RenameCalls::setFlagError(EIO);
                    });
                } else {
                    RenameCalls::setBefore([content, isNewFile] {
                        writeAsAnother(content, isNewFile);
                    });
                }
            });
        });
        const auto saved = addLine();
        const QByteArray left = hiddenFile();
        QVERIFY(!left.isEmpty());
        QCOMPARE(read(left), content);
        QVERIFY(!saved);
        const QString name = QFileInfo(QFile::decodeName(left)).fileName();
        QVERIFY2(saved.error().reason.contains(name), qPrintable(saved.error().reason));
        QVERIFY2(!saved.error().reason.contains(QLatin1String("nothing changed")), qPrintable(saved.error().reason));
    }

    /// Another program writes the list anew, or it puts a new file there as a save does.
    static bool writeAsAnother(const QByteArray& content, bool isNewFile)
    {
        const QByteArray other = root() + "/config/other";
        return isNewFile ? write(other, content) && ::rename(other.constData(), userFile().constData()) == 0
                         : write(userFile(), content);
    }

    void newListStaysWhenTheHiddenFileCannotBeRead_data()
    {
        QTest::addColumn<QByteArray>("function");
        QTest::addColumn<int>("skip");
        QTest::addColumn<int>("errorNumber");
        QTest::addColumn<bool>("isNewFile");
        for (const bool isNewFile : {false, true}) {
            const QByteArray end = isNewFile ? ", a new file" : ", the same file";
            QTest::newRow(QByteArray("open" + end).constData()) << QByteArray("openat") << 0 << EIO << isNewFile;
            QTest::newRow(QByteArray("no descriptor left" + end).constData())
                << QByteArray("openat") << 0 << EMFILE << isNewFile;
            QTest::newRow(QByteArray("read" + end).constData()) << QByteArray("read") << 0 << EIO << isNewFile;
            QTest::newRow(QByteArray("read again" + end).constData()) << QByteArray("read") << 1 << EIO << isNewFile;
            QTest::newRow(QByteArray("look at one" + end).constData()) << QByteArray("statx") << 0 << EIO << isNewFile;
            QTest::newRow(QByteArray("look at the other" + end).constData())
                << QByteArray("statx") << 1 << EIO << isNewFile;
        }
    }

    /// Another program writes the list before the first exchange. The second one brings
    /// its file back, and then the look at the own file fails. The list of the other
    /// program must not get the hidden name again.
    void newListStaysWhenTheHiddenFileCannotBeRead()
    {
        QFETCH(const QByteArray, function);
        QFETCH(const int, skip);
        QFETCH(const int, errorNumber);
        QFETCH(const bool, isNewFile);
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        bool isArmed = false;
        RenameCalls::setBefore([&] {
            writeAsAnother("[X]\nother=1\n", isNewFile);
            RenameCalls::setBefore([&] {
                RenameCalls::setAfter([&] {
                    RenameCalls::setFaultOnce(function.constData(), errorNumber, skip);
                    isArmed = true;
                });
            });
        });
        const auto saved = addLine();
        RenameCalls::reset();
        QVERIFY(isArmed);
        QCOMPARE(read(userFile()), QByteArray("[X]\nother=1\n"));
        QVERIFY(!saved);
        QVERIFY2(isHiddenFileNamed(saved.error()), qPrintable(saved.error().reason));
        QVERIFY2(!saved.error().reason.contains(QLatin1String("nothing changed")), qPrintable(saved.error().reason));
    }

    /// Another program removes the hidden file. The list is that of the other program,
    /// so the save begins again.
    void hiddenFileThatGoesAwayIsNoFault()
    {
        QVERIFY(write(userFile(), "[X]\nold=1\n"));
        RenameCalls::setBefore([] {
            write(userFile(), "[X]\nother=1\n");
            RenameCalls::setBefore([] {
                RenameCalls::setAfter([] {
                    ::unlink(hiddenFile().constData());
                });
            });
        });
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nother=1\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    /// Before each of the three exchanges, another program does nothing, writes into
    /// the file or replaces it. Its newest content is in the list then, or the reason
    /// tells where it is.
    void newestContentIsNeverHiddenInSilence()
    {
        constexpr int kWays = 3;
        constexpr int kExchanges = 3;
        for (int code = 0; code < kWays * kWays * kWays; ++code) {
            QVERIFY(QDir(QFile::decodeName(root() + "/config")).removeRecursively());
            QVERIFY(write(userFile(), "[X]\nold=1\n"));
            QByteArray newest = "old=1";
            bool ok = true;
            int rest = code;
            int exchange = 0;
            const std::function<void()> act = [&] {
                const int way = rest % kWays;
                rest /= kWays;
                if (way != 0) {
                    newest = "write" + QByteArray::number(exchange) + "=1";
                    ok = ok && writeAsAnother("[X]\n" + newest + '\n', way == 2);
                }
                if (++exchange < kExchanges) {
                    RenameCalls::setBefore(act);
                }
            };
            RenameCalls::setBefore(act);
            const auto saved = addLine();
            RenameCalls::reset();
            QVERIFY(ok);
            const bool isInList = read(userFile()).contains(newest);
            const bool isNamed = !saved && read(hiddenFile()).contains(newest) && isHiddenFileNamed(saved.error());
            QVERIFY2(isInList || isNamed, QByteArray::number(code).constData());
        }
    }

    void programThatWritesAllTheTime()
    {
        QVERIFY(write(userFile(), "#0"));
        int count = 0;
        const std::function<void()> other = [&] {
            RenameCalls::setBefore(other); // for the next call
            if (count % 2 == 0) { // and not on the way back
                write(userFile(), "#" + QByteArray::number(count + 1));
            }
            ++count;
        };
        RenameCalls::setBefore(other);
        const auto saved = addLine();
        RenameCalls::reset();
        QVERIFY(!saved);
        QCOMPARE(saved.error().kind, SaveProblem::Kind::Busy);
        QCOMPARE(read(userFile()), QByteArray("#" + QByteArray::number(count - 1)));
        QCOMPARE(leftNames(), onlyTheList());
    }

    void diskWithNoSafeRename()
    {
        RenameCalls::setFlagError(EINVAL);
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nnew=1\n"));
        QVERIFY(addLine());
        QCOMPARE(read(userFile()), QByteArray("[X]\nnew=1\nnew=1\n"));
        QCOMPARE(leftNames(), onlyTheList());
    }

    /// The variable of the tests forbids each file outside of their folder.
    void pathOutsideOfTheTestFolder()
    {
        const QString folder = QFileInfo(QFile::decodeName(userFile())).path();
        s_guard->check(folder);
        QVERIFY(QDir(folder).removeRecursively());
        const pid_t child = ::fork();
        if (child == 0) {
            qputenv("PHOSPHOR_SERVICE_FILES_TEST_ROOT", QByteArray(root() + "/other"));
            ::signal(SIGABRT, [](int) {
                ::_exit(7);
            });
            (void)addLine();
            ::_exit(0);
        }
        int status = 0;
        QCOMPARE(::waitpid(child, &status, 0), child);
        QVERIFY(WIFEXITED(status));
        QCOMPARE(WEXITSTATUS(status), 7);
        QVERIFY(!QFile::exists(folder)); // it also makes no folder
    }

    // --- The type of a file ---

    void types_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QString>("type"); // empty: a program. In brackets: see types()
        const QByteArray png = "\x89PNG\r\n\x1a\n";
        const QByteArray program = "MZ" + QByteArray(0x3A, '\0') + QByteArray("\x40\0\0\0PE\0\0", 8);
        const QByteArray elf = QByteArray(
                                   "\x7F"
                                   "ELF\x02\x01\x01",
                                   7)
            + QByteArray(9, '\0') + QByteArray("\x02\0", 2);
        const QByteArray unknown = QByteArray("\x01\x02\0\x03", 4);
        const QString picture = QStringLiteral("image/png");
        const QString plain = QStringLiteral("text/plain");
        const QString any;
        const auto row = [](const char* what, const char* name, const QByteArray& content, const QString& type) {
            QTest::addRow("%s %s", name, what) << QByteArray(name) << content << type;
        };
        row("with a picture", "setup.exe", png, picture);
        row("with a picture", "SETUP.EXE", png, picture);
        row("with a text", "setup.exe", "some text\n", plain);
        row("with a program", "setup.exe", program, any);
        row("with unknown bytes", "setup.exe", unknown, any);
        row("with a picture", "setup.msi", png, picture);
        row("with an OLE file", "setup.msi", "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", any);
        row("with a picture", "run.bat", png, picture);
        row("with its text", "run.bat", "@echo off\r\n", any);
        row("with nothing", "run.bat", {}, any);
        row("with a picture", "run.sh", png, picture);
        row("with its text", "run.sh", "echo a\n", any);
        row("with its first line", "run.sh", "#!/bin/sh\necho a\n", any);
        row("with a picture", "app.appimage", png, picture);
        // The magic for a text is only a guess, so the name decides.
        const QString named = QStringLiteral("(the name)");
        // The name does not count when it is the one of a program, or unknown.
        const QString byContent = QStringLiteral("(the content)");
        const QByteArray strict = "'use strict';\n"; // Perl for the database
        row("with a line that Perl has too", "a.js", strict, named);
        row("with a line that Perl has too", "a.cjs", strict, named);
        row("with a line that Dart has too", "a.py", "import os\n", named);
        row("with a line that C has too", "a.lua", "/* x */\n", named);
        row("with a mark of a sound", "a.fish", "#" + QByteArray(1079, 'x') + "M.K.\n", named);
        row("with a drawing that is a text", "run.bat", "<?xml version=\"1.0\"?>\n<svg/>\n", named);
        row("with a color and a mark of a sound", "a.fish", "#\x1b" + QByteArray(1078, 'x') + "M.K.\n", named);
        row("with wide characters", "a.reg", QByteArray("\xFF\xFEW\0i\0n\0", 8), named);
        row("with a program", "a.py", program, byContent);
        row("with an ELF program", "a.js", elf, byContent);
        row("with a picture", "a.js", png, byContent);
        row("with the text of a script", "setup.scr", "@echo off\r\n", byContent);
        row("with a program", "photo.jpg", program, QStringLiteral("image/jpeg"));
        row("with a program", "photo.png", elf, picture);
        row("with a script", "photo.png", "#!/bin/sh\n", picture);
        row("with a program", "notes.txt", program, plain);
        row("with a program", "noextension", program, any);
        const QByteArray config = "# Config File\na=b\n";
        row("with the marks of KDE", "noextension", config, plain);
        row("with the marks of KDE", "notes.txt", config, plain);
        row("with the marks of KDE", "noextension2", "# KDE Config File\n", QStringLiteral("(no app link)"));
        row("with an action group", "noextension", "[Desktop Action x]\n", plain);
        row("with an app link behind a line", "noextension", "x\n[Desktop Entry]\n", byContent);
        row("with a fixed app link", "noextension", "[Desktop Entry][$i]\n", byContent);
        row("with an app link", "noextension", "[Desktop Entry]\n", byContent);
        row("with a text", "a.desktop", config, QStringLiteral("application/x-desktop"));
    }

    void types()
    {
        QFETCH(const QByteArray, name);
        QFETCH(const QByteArray, content);
        QFETCH(const QString, type);
        const QMimeDatabase database;
        const QString found = typeOfContent(database, name, content);
        // The versions of the database know different names and marks. So some rows
        // take the type from the database, and not from this test.
        const QMimeType byName = database.mimeTypeForFile(QFile::decodeName(name), QMimeDatabase::MatchExtension);
        const QMimeType byContent = database.mimeTypeForData(content);
        const bool isProgram = isProgramType(database.mimeTypeForName(found));
        if (type == QLatin1String("(the name)")) {
            QCOMPARE(found, (byName.isDefault() ? byContent : byName).name());
        } else if (type == QLatin1String("(the content)")) {
            QCOMPARE(found, (byName.isDefault() || isProgramType(byName) ? byContent : byName).name());
        } else if (type == QLatin1String("(no app link)")) {
            const bool isAppLink = byContent.inherits(QStringLiteral("application/x-desktop"));
            QCOMPARE(found, isAppLink ? QStringLiteral("text/plain") : byContent.name());
        } else if (type.isEmpty()) {
            QVERIFY2(isProgram, qPrintable(found));
        } else {
            QCOMPARE(found, type);
        }
        // A text is never a binary program because of its content.
        if (isProgram && !isProgramType(byName) && !content.contains('\0')) {
            QVERIFY2(database.mimeTypeForName(found).inherits(QStringLiteral("text/plain")), qPrintable(found));
        }
        // The model of the folder shows the same type.
        const QByteArray path = root() + "/files/" + name;
        QVERIFY(write(path, content));
        const Descriptor folder(::open(QByteArray(root() + "/files").constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        QCOMPARE(typeOfRegularFile(database, folder.get(), name), found);
    }

    void archiveTypesAreInTheDatabase()
    {
        // Version 2.4 of shared-mime-info does not know these. No other one may be absent.
        const QStringList canBeAbsent{QStringLiteral("application/x-brotli-compressed-tar"),
                                      QStringLiteral("application/x-rzip-compressed-tar")};
        const QMimeDatabase database;
        QStringList wrong;
        QSet<QString> seen;
        for (const QString name : archiveTypes()) {
            const QMimeType type = database.mimeTypeForName(name);
            if (type.isValid() ? type.name() != name : !canBeAbsent.contains(name)) {
                wrong.append(name + QStringLiteral(" is ") + (type.isValid() ? type.name() : QStringLiteral("absent")));
            }
            QVERIFY2(isArchiveType(name), qPrintable(name));
            seen.insert(name);
        }
        QCOMPARE(wrong, QStringList());
        QCOMPARE(seen.size(), qsizetype(archiveTypes().size()));
        QVERIFY(seen.size() > canBeAbsent.size());
        // A name must be complete and exact.
        for (const char* name : {"", "application/", "application/zipx", "application/ZIP", "application/epub+zip"}) {
            QVERIFY2(!isArchiveType(QString::fromLatin1(name)), name);
        }
    }

    // --- The apps ---

    void catalogFollowsTheFiles()
    {
        const QByteArray path = root() + "/system/applications/a.desktop";
        const QByteArray own = root() + "/data/applications/a.desktop";
        QVERIFY(write(path, app("image/png;")));
        AppCatalog catalog;
        const std::atomic<bool> canceled(false);
        const auto types = [&] {
            catalog.refresh(appFolderList(appFolders()), {}, canceled);
            const InstalledApp* const found = catalog.find("a.desktop");
            return found && found->file ? found->file->mimeTypes : QByteArrayList{"(none)"};
        };
        QCOMPARE(types(), QByteArrayList{"image/png"});
        // At once, with the same size and in the same file.
        QVERIFY(write(path, app("image/gif;")));
        QCOMPARE(types(), QByteArrayList{"image/gif"});
        QVERIFY(write(own, "[Desktop Entry]\nHidden=true\n"));
        QCOMPARE(types(), QByteArrayList{"(none)"});
        QCOMPARE(::unlink(own.constData()), 0);
        QCOMPARE(types(), QByteArrayList{"image/gif"});
        QCOMPARE(::unlink(path.constData()), 0);
        QCOMPARE(types(), QByteArrayList{"(none)"});
    }

    void idsThatAreNoItemOfAList()
    {
        const QByteArray folder = root() + "/system/applications/";
        for (const char* name : {"a;b.desktop", "a\nb.desktop", "a\\b.desktop", " a.desktop", "\xFF.desktop"}) {
            QVERIFY(write(folder + name, app("image/png;")));
        }
        QVERIFY(write(folder + "a b.desktop", app("image/png;")));
        QCOMPARE(ask(QStringLiteral("image/png")).apps, QByteArrayList{"a b.desktop"});
    }

    void folderThatLeadsToItself()
    {
        const QByteArray folder = root() + "/system/applications";
        QVERIFY(write(folder + "/a.desktop", app("image/png;")));
        QCOMPARE(::symlink(".", QByteArray(folder + "/loop").constData()), 0);
        QVERIFY(ask(QStringLiteral("image/png")).apps.contains("a.desktop"));
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    QCoreApplication application(argc, argv);
    MimeAppsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_mimeapps.moc"
