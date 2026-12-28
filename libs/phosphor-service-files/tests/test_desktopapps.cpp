// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Which installed apps have a link on the desktop, and the move of these links
// to the trash. All is in the temporary folder of FileTestGuard.

#include "filecalls.h"
#include "trashtest.h"

#include <PhosphorServiceFiles/AppLinks.h>
#include <PhosphorServiceFiles/DesktopFolderModel.h>

#include <QCoreApplication>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <atomic>
#include <cerrno>

#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

using namespace PhosphorServiceFiles;
using namespace TrashTest;
using FileCalls::Call;

namespace {

const FileTestGuard* s_guard = nullptr;

using List = QByteArrayList;

constexpr int kTimeoutMs = 30000;

const QString kApp = QStringLiteral("org.example.a.desktop");

QByteArray at(const QByteArray& name)
{
    return desktop() + '/' + name;
}

QByteArray systemApps()
{
    return root() + "/system/applications";
}

QByteArray userApps()
{
    return root() + "/home/.local/share/applications";
}

/// The programs do not exist, and no test starts one.
QByteArray app(const QByteArray& name, const QByteArray& exec, const QByteArray& more = {})
{
    return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + '\n' + more;
}

const QByteArray kText = app("Writer", "no-such-writer --new %U", "Path=/tmp\nTerminal=false\n");

bool replace(const QByteArray& from, const QByteArray& to)
{
    s_guard->check(QFile::decodeName(from));
    s_guard->check(QFile::decodeName(to));
    return ::rename(from.constData(), to.constData()) == 0;
}

} // namespace

class DesktopAppsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Actions> m_actions;
    std::unique_ptr<DesktopFolderModel> m_model;

    /// A scan of all that is there now.
    void scan()
    {
        m_model = std::make_unique<DesktopFolderModel>();
        QTRY_COMPARE_WITH_TIMEOUT(m_model->state(), FolderState::Ready, kTimeoutMs);
    }

    FileActionResult take(const QByteArrayList& names, const QString& appId = kApp)
    {
        return m_actions->wait((*m_actions)->moveAppLinksToTrash(names, appId));
    }

private Q_SLOTS:
    void init()
    {
        s_guard->checkEnvironment();
        FileCalls::reset();
        s_guard->resetDesktop();
        for (const QByteArray& folder : {trash(), QByteArray(root() + "/system"), userApps()}) {
            clear(folder);
        }
        QVERIFY(putFolder(systemApps()) && put(systemApps() + "/org.example.a.desktop", kText));
        m_actions = std::make_unique<Actions>();
    }

    void cleanup()
    {
        m_model.reset();
        m_actions.reset();
        FileCalls::end();
    }

    // --- Which apps have a link ---

    void whatCounts_data()
    {
        QTest::addColumn<QByteArray>("name");
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<bool>("counts");
        const QByteArray name = "Any name.desktop";
        QTest::newRow("copy") << name << kText << true;
        QTest::newRow("copy from before an update")
            << name << kText + "Name[xx]=Other\nComment=Old\nIcon=old\nMimeType=text/plain;\n"
            << true;
        QTest::newRow("other command") << name << QByteArray(kText).replace("--new", "--old") << false;
        QTest::newRow("other name") << name << QByteArray(kText).replace("Writer", "Invoice") << false;
        QTest::newRow("other folder") << name << QByteArray(kText).replace("/tmp", "/etc") << false;
        QTest::newRow("in a terminal") << name << QByteArray(kText).replace("false", "true") << false;
        QTest::newRow("location link") << name << QByteArray("[Desktop Entry]\nType=Link\nName=Writer\nURL=a:b\n")
                                       << false;
        QTest::newRow("text file") << QByteArray("org.example.a.txt") << kText << false;
        QTest::newRow("same file name, other app") << QByteArray("org.example.a.desktop") << app("B", "b") << false;
    }

    void whatCounts()
    {
        QFETCH(QByteArray, name);
        QFETCH(QByteArray, content);
        QFETCH(bool, counts);
        QVERIFY(put(at(name), content));
        scan();
        QCOMPARE(m_model->rowCount(), 1);
        QCOMPARE(m_model->appIds(), counts ? QStringList{kApp} : QStringList());
        QCOMPARE(m_model->entries()[0].appIds, m_model->appIds());
        QCOMPARE(m_model->data(m_model->index(0), DesktopFolderModel::AppIdsRole).toStringList(), m_model->appIds());
        QCOMPARE(m_model->fileNamesOfApp(kApp), counts ? List{name} : List());

        // The move to the trash has the same rule.
        const FileActionResult taken = take({name});
        QCOMPARE(taken.error, counts ? FileActionError::NoError : FileActionError::ChangedSince);
        QCOMPARE(names(desktop()), counts ? List() : List{name});
    }

    /// An update of the app brings a translation.
    void theLanguageDoesNotCount()
    {
        const auto restore = qScopeGuard([language = qgetenv("LANGUAGE"), all = qgetenv("LC_ALL")] {
            qputenv("LANGUAGE", language);
            qputenv("LC_ALL", all);
        });
        qputenv("LANGUAGE", "de");
        qputenv("LC_ALL", "de_DE.UTF-8");
        QVERIFY(put(at("a.desktop"), kText));
        QVERIFY(put(at("other.desktop"), QByteArray(kText).replace("Writer", "Other") + "Name[de]=Schreiber\n"));
        QVERIFY(put(systemApps() + "/org.example.a.desktop", kText + "Name[de]=Schreiber\n"));
        scan();
        QCOMPARE(m_model->fileNamesOfApp(kApp), List{"a.desktop"});
        const FileActionResult taken = take({"a.desktop", "other.desktop"});
        QCOMPARE(taken.fileNames, List{"a.desktop"});
        QCOMPARE(names(desktop()), List{"other.desktop"});
    }

    void symbolicLinks()
    {
        QVERIFY(put(root() + "/copy.desktop", kText));
        QVERIFY(putLink(at("system.desktop"), systemApps() + "/org.example.a.desktop"));
        QVERIFY(putLink(at("copy.desktop"), root() + "/copy.desktop"));
        QVERIFY(putLink(at("gone.desktop"), systemApps() + "/gone.desktop"));
        scan();
        QCOMPARE(m_model->appIds(), QStringList{kApp});
        QCOMPARE(m_model->fileNamesOfApp(kApp), (List{"copy.desktop", "system.desktop"}));

        QCOMPARE(take({"copy.desktop", "system.desktop", "gone.desktop"}).fileNames,
                 (List{"copy.desktop", "system.desktop"}));
        QCOMPARE(names(desktop()), List{"gone.desktop"});
        QCOMPARE(content(systemApps() + "/org.example.a.desktop"), kText);
        QCOMPARE(content(root() + "/copy.desktop"), kText);
    }

    /// The app of the user hides the one of the system, as in the launcher.
    void installedApps()
    {
        QVERIFY(put(at("a.desktop"), kText));
        QVERIFY(putFolder(userApps()) && put(userApps() + "/org.example.a.desktop", app("Mine", "mine")));
        QVERIFY(put(at("mine.desktop"), app("Mine", "mine")));
        QVERIFY(putFolder(systemApps() + "/kde") && put(systemApps() + "/kde/b.desktop", app("B", "b")));
        QVERIFY(put(at("b.desktop"), app("B", "b")));
        QVERIFY(put(systemApps() + "/off.desktop", app("Off", "off", "Hidden=true\n")));
        QVERIFY(put(at("off.desktop"), app("Off", "off")));
        QVERIFY(put(at("not installed.desktop"), app("C", "c")));
        // Two apps that look the same and start the same.
        QVERIFY(put(systemApps() + "/twin-1.desktop", app("Twin", "twin"))
                && put(systemApps() + "/twin-2.desktop", app("Twin", "twin", "NoDisplay=true\n")));
        QVERIFY(put(at("twin.desktop"), app("Twin", "twin")));
        scan();
        const QString second = QStringLiteral("kde-b.desktop");
        const QStringList twins{QStringLiteral("twin-1.desktop"), QStringLiteral("twin-2.desktop")};
        QCOMPARE(m_model->appIds(), QStringList({second, kApp}) + twins);
        QCOMPARE(m_model->fileNamesOfApp(kApp), List{"mine.desktop"});
        QCOMPARE(m_model->fileNamesOfApp(second), List{"b.desktop"});
        QCOMPARE(m_model->fileNamesOfApp(twins[1]), List{"twin.desktop"});
        QCOMPARE(m_model->fileNamesOfApp(QStringLiteral("off.desktop")), List());
        QCOMPARE(take({"off.desktop"}, QStringLiteral("off.desktop")).error, FileActionError::ChangedSince);
        QCOMPARE(take({"a.desktop"}).error, FileActionError::ChangedSince);
        QCOMPARE(take({"twin.desktop"}, twins[1]).error, FileActionError::NoError);
    }

    void followsTheFolder()
    {
        scan();
        QCOMPARE(m_model->appIds(), QStringList());
        QSignalSpy changes(m_model.get(), &DesktopFolderModel::appIdsChanged);
        QVERIFY(put(root() + "/new", kText) && replace(root() + "/new", at("a.desktop")));
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList{kApp}, kTimeoutMs);
        QCOMPARE(changes.size(), 1);

        // Another link to the same app changes the names and not the apps.
        QVERIFY(put(root() + "/new", kText) && replace(root() + "/new", at("b.desktop")));
        QTRY_COMPARE_WITH_TIMEOUT(m_model->fileNamesOfApp(kApp), (List{"a.desktop", "b.desktop"}), kTimeoutMs);
        QCOMPARE(changes.size(), 1);

        QVERIFY(replace(at("a.desktop"), root() + "/new") && replace(at("b.desktop"), root() + "/new"));
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList(), kTimeoutMs);
        QCOMPARE(changes.size(), 2);
    }

    void hiddenFilesCountWithTheirRows()
    {
        QVERIFY(put(at(".a.desktop"), kText));
        scan();
        QCOMPARE(m_model->appIds(), QStringList());
        m_model->setShowHidden(true);
        QCOMPARE(m_model->appIds(), QStringList{kApp});
        m_model->setShowHidden(false);
        QCOMPARE(m_model->appIds(), QStringList());
    }

    void noAppInTheHomeFolder()
    {
        QVERIFY(put(at("a.desktop"), kText));
        scan();
        QCOMPARE(m_model->appIds(), QStringList{kApp});
        s_guard->setDesktopValue("$HOME/");
        QTRY_COMPARE_WITH_TIMEOUT(m_model->state(), FolderState::HomeFolder, kTimeoutMs);
        QCOMPARE(m_model->appIds(), QStringList());
    }

    /// The file on the desktop does not change here.
    void refreshReadsTheInstalledApps()
    {
        QVERIFY(put(at("b.desktop"), app("B", "b")));
        scan();
        QCOMPARE(m_model->appIds(), QStringList());
        const QByteArray installed = systemApps() + "/b.desktop";
        QVERIFY(put(installed, app("B", "b")));
        m_model->refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList{QStringLiteral("b.desktop")}, kTimeoutMs);
        clear(installed);
        m_model->refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList(), kTimeoutMs);
    }

    /// The next scan does not open a file again that is older than one second.
    void aFileThatWasNotReadAgainCounts()
    {
        QVERIFY(put(at("b.desktop"), app("B", "b")));
        QVERIFY(QTest::qWaitFor(
            [] {
                struct stat info{};
                timespec now{};
                return ::stat(at("b.desktop").constData(), &info) == 0 && ::clock_gettime(CLOCK_REALTIME, &now) == 0
                    && now.tv_sec > info.st_ctim.tv_sec + 2;
            },
            kTimeoutMs));
        scan();
        int reads = 0;
        FileCalls::setHook([&reads](const Call& call) {
            reads += call.function == "openat" && call.from == "b.desktop" && call.folder == desktop();
            return 0;
        });
        QVERIFY(put(systemApps() + "/b.desktop", app("B", "b")));
        m_model->refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList{QStringLiteral("b.desktop")}, kTimeoutMs);
        QCOMPARE(reads, 0);
    }

    void theLinkOfTheShellCounts()
    {
        scan();
        AppLinks links;
        links.setFolder(s_guard->desktop());
        links.setApprovalStore(s_guard->home() + QLatin1String("/allowed.json"));
        m_model->setApprovalStore(links.approvalStore());
        QSignalSpy ended(&links, &AppLinks::finished);
        const QString source = QFile::decodeName(systemApps()) + u'/' + kApp;
        links.makeAppLink(source, QStringLiteral("My writer"));
        QTRY_COMPARE_WITH_TIMEOUT(ended.size(), 1, kTimeoutMs);
        QVERIFY(ended[0][0].value<AppLinkResult>().isAllowed);
        QTRY_COMPARE_WITH_TIMEOUT(m_model->appIds(), QStringList{kApp}, kTimeoutMs);
        QCOMPARE(m_model->fileNamesOfApp(kApp), List{"My writer.desktop"});
        QTRY_VERIFY_WITH_TIMEOUT(m_model->entries()[0].mayLaunch, kTimeoutMs);
    }

    // --- The move to the trash ---

    void allLinksGoAsOneStep()
    {
        QVERIFY(put(at("a.desktop"), kText) && put(at("b\xFF.desktop"), kText) && put(at("Notes.txt"), "text"));
        scan();
        const FileActionResult taken = take(m_model->fileNamesOfApp(kApp) + List{"a.desktop"});
        QVERIFY2(taken.error == FileActionError::NoError, qPrintable(taken.reason));
        QCOMPARE(taken.action, FileAction::MoveToTrash);
        QCOMPARE(names(desktop()), List{"Notes.txt"});
        QCOMPARE(names(trash() + "/files"), (List{"a.desktop", "b\xFF.desktop"}));
        SUCCEEDS((*m_actions)->undo());
        QCOMPARE(names(desktop()), (List{"Notes.txt", "a.desktop", "b\xFF.desktop"}));
        QVERIFY(!(*m_actions)->canUndo());
    }

    void anotherFileStays()
    {
        QVERIFY(put(at("a.desktop"), kText) && put(at("b.desktop"), kText));
        scan();
        const QByteArrayList wanted = m_model->fileNamesOfApp(kApp);
        QCOMPARE(wanted.size(), 2);
        QVERIFY(put(at("a.desktop"), app("Mine", "mine")));
        const FileActionResult taken = take(wanted);
        QCOMPARE(taken.error, FileActionError::ChangedSince);
        QVERIFY2(taken.reason.contains(QLatin1String("a.desktop")), qPrintable(taken.reason));
        QCOMPARE(taken.failures.size(), 1);
        QCOMPARE(taken.failures[0].fileName, QByteArray("a.desktop"));
        QCOMPARE(taken.fileNames, List{"b.desktop"});
        QCOMPARE(names(desktop()), List{"a.desktop"});
        QCOMPARE(content(at("a.desktop")), app("Mine", "mine"));
    }

    void unknownAppTakesNothing_data()
    {
        QTest::addColumn<QString>("appId");
        QTest::newRow("empty") << QString();
        QTest::newRow("no extension") << QStringLiteral("org.example.a");
        QTest::newRow("path") << QFile::decodeName(systemApps()) + u'/' + kApp;
        QTest::newRow("not installed") << QStringLiteral("none.desktop");
    }

    void unknownAppTakesNothing()
    {
        QFETCH(QString, appId);
        QVERIFY(put(at("a.desktop"), kText));
        const FileActionResult taken = take({"a.desktop"}, appId);
        QCOMPARE(taken.error, FileActionError::ChangedSince);
        QCOMPARE(taken.failures.size(), 1);
        QVERIFY2(taken.reason.contains(QLatin1String("not installed")), qPrintable(taken.reason));
        QCOMPARE(names(desktop()), List{"a.desktop"});
        QVERIFY(!(*m_actions)->canUndo());
        QVERIFY(!exists(trash()));
    }

    void badNames()
    {
        QVERIFY(::mkfifo(at("pipe.desktop").constData(), 0600) == 0 && putFolder(at("folder.desktop")));
        const FileActionResult taken = take({"../x.desktop", "", "gone.desktop", "pipe.desktop", "folder.desktop"});
        QCOMPARE(taken.failures.size(), 5);
        QCOMPARE(taken.failures[0].error, FileActionError::InvalidName);
        QCOMPARE(taken.failures[1].error, FileActionError::InvalidName);
        QCOMPARE(taken.failures[2].error, FileActionError::SourceMissing);
        QCOMPARE(taken.failures[3].error, FileActionError::ChangedSince);
        QCOMPARE(taken.failures[4].error, FileActionError::ChangedSince);
        QCOMPARE(names(desktop()), (List{"folder.desktop", "pipe.desktop"}));
    }

    /// Another program writes into the file after the check.
    void writeDuringTheMoveGoesBack()
    {
        QVERIFY(put(at("a.desktop"), kText));
        bool wrote = false;
        FileCalls::setHook([&wrote](const Call& call) {
            if (!wrote && call.function == "renameat2" && call.from == "a.desktop") {
                wrote = put(at("a.desktop"), "their text");
            }
            return 0;
        });
        FAILS((*m_actions)->moveAppLinksToTrash({"a.desktop"}, kApp), ChangedSince);
        QVERIFY(wrote);
        QCOMPARE(content(at("a.desktop")), QByteArray("their text"));
        QCOMPARE(names(trash() + "/files"), List());
        QCOMPARE(names(trash() + "/info"), List());
        QVERIFY(!(*m_actions)->canUndo());
    }

    /// A link is at the name only while the library reads it.
    void fileThatWasNotReadStays()
    {
        QVERIFY(put(at("a.desktop"), "their text") && put(root() + "/link", kText));
        int swaps = 0;
        FileCalls::setHook([&swaps](const Call& call) {
            if (swaps == 0 && call.function == "openat" && (call.from == "a.desktop" || call.to == "a.desktop")) {
                swaps += replace(at("a.desktop"), root() + "/theirs") && replace(root() + "/link", at("a.desktop"));
            } else if (swaps == 1 && call.function == "mkdirat") {
                swaps += replace(at("a.desktop"), root() + "/link") && replace(root() + "/theirs", at("a.desktop"));
            }
            return 0;
        });
        FAILS((*m_actions)->moveAppLinksToTrash({"a.desktop"}, kApp), ChangedSince);
        QVERIFY(swaps > 0);
        QVERIFY(!exists(trash() + "/files/a.desktop"));
    }

    void nothingMovesAfterTheEndOfTheObject()
    {
        QVERIFY(put(at("a.desktop"), kText));
        std::atomic<bool> isEnding = false;
        std::atomic<bool> held = false;
        FileCalls::setHook([&](const Call& call) {
            if (!held && call.function == "openat" && call.from.endsWith("/org.example.a.desktop")) {
                held = true;
                FileCalls::waitUntilMainWaits(isEnding);
            }
            return 0;
        });
        (*m_actions)->moveAppLinksToTrash({"a.desktop"}, kApp);
        QTRY_VERIFY_WITH_TIMEOUT(held, kTimeoutMs);
        isEnding = true;
        m_actions->end();
        QVERIFY(FileCalls::waitForThreads());
        QCOMPARE(names(desktop()), List{"a.desktop"});
        QVERIFY(!exists(trash()));
    }

    void withoutATrashTheLinkStays()
    {
        QVERIFY(put(trash()) && put(at("a.desktop"), kText));
        FAILS((*m_actions)->moveAppLinksToTrash({"a.desktop"}, kApp), NoTrash);
        QCOMPARE(content(at("a.desktop")), kText);
        QVERIFY(!(*m_actions)->canUndo());
    }
};

int main(int argc, char** argv)
{
    const FileTestGuard guard;
    s_guard = &guard;
    setGuard(&guard);
    // No app of this computer counts.
    qputenv("XDG_DATA_DIRS", QByteArray(root() + "/system"));
    QCoreApplication app(argc, argv);
    DesktopAppsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_desktopapps.moc"
