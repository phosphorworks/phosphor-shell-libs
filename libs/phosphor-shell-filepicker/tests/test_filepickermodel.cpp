// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Unit tests for PhosphorShellFilePicker::FilePickerModel.
// Covers lazy initialization, places, breadcrumbs, sorting, filters,
// thumbnails, overwrite detection, folder creation, signal order and QML load.

#include <PhosphorShellFilePicker/FilePickerModel.h>
#include <PhosphorShellFilePicker/QmlRegistration.h>

#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <memory>

using namespace PhosphorShellFilePicker;

namespace {

bool writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    return file.write(data) == data.size();
}

QVariantMap findEntry(const QVariantList& entries, const QString& name)
{
    for (const QVariant& item : entries) {
        const QVariantMap map = item.toMap();
        if (map.value(QStringLiteral("name")).toString() == name) {
            return map;
        }
    }
    return {};
}

// Minimal 16-byte PNG header (exact literal length, no buffer over-read).
const QByteArray kTinyPng = QByteArrayLiteral("\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR");

} // namespace

class TestFilePickerModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void lazyInitializationDefersIoUntilRequested()
    {
        FilePickerModel model;
        QVERIFY(model.places().isEmpty());
        QVERIFY(model.currentPath().isEmpty());
        QVERIFY(model.entries().isEmpty());

        model.ensureInitialized();
        QVERIFY(!model.places().isEmpty());
        QVERIFY(!model.currentPath().isEmpty());

        bool sawHeading = false;
        bool sawHome = false;
        for (const QVariant& item : model.places()) {
            const QVariantMap map = item.toMap();
            if (map.value(QStringLiteral("heading")).toBool()
                && map.value(QStringLiteral("text")).toString() == QLatin1String("Places")) {
                sawHeading = true;
            }
            if (map.value(QStringLiteral("id")).toString() == QLatin1String("home")) {
                sawHome = true;
                QCOMPARE(map.value(QStringLiteral("icon")).toString(), QStringLiteral("home"));
                QVERIFY(!map.value(QStringLiteral("path")).toString().isEmpty());
            }
        }
        QVERIFY(sawHeading);
        QVERIFY(sawHome);
    }

    void breadcrumbsForAbsoluteAndHomePaths()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString nested = temp.filePath(QStringLiteral("alpha/beta"));
        QVERIFY(QDir().mkpath(nested));

        FilePickerModel model;
        QVERIFY(model.navigateTo(nested));
        const QVariantList crumbs = model.breadcrumbs();
        QVERIFY(crumbs.size() >= 3);
        QCOMPARE(crumbs.last().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("beta"));
        QCOMPARE(crumbs.last().toMap().value(QStringLiteral("path")).toString(), QFileInfo(nested).canonicalFilePath());
        QCOMPARE(crumbs.at(crumbs.size() - 2).toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("alpha"));

        // Breadcrumbs under QDir::homePath() start at "Home".
        const QString home = QDir::homePath();
        QVERIFY(!home.isEmpty());
        QVERIFY(model.navigateTo(home));
        QCOMPARE(model.breadcrumbs().size(), 1);
        QCOMPARE(model.breadcrumbs().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Home"));

        QTemporaryDir homeSub(home + QStringLiteral("/fp-crumb-XXXXXX"));
        QVERIFY(homeSub.isValid());
        const QString deep = homeSub.filePath(QStringLiteral("docs"));
        QVERIFY(QDir().mkpath(deep));
        QVERIFY(model.navigateTo(deep));
        QCOMPARE(model.breadcrumbs().size(), 3);
        QCOMPARE(model.breadcrumbs().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Home"));
        QCOMPARE(model.breadcrumbs().at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("docs"));
    }

    void enumerationSortsFoldersFirstAndSetsImageThumbnails()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("zebra")));
        QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("Alpha")));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("notes.txt")), QByteArrayLiteral("hello world")));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("photo.png")), kTinyPng));
        QVERIFY(writeFile(temp.filePath(QStringLiteral(".secret.txt")), QByteArrayLiteral("hidden")));

        FilePickerModel model;
        QVERIFY(model.navigateTo(temp.path()));

        const QVariantList entries = model.entries();
        QCOMPARE(entries.size(), 4);
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Alpha"));
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("isDir")).toBool(), true);
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("icon")).toString(), QStringLiteral("folder"));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("zebra"));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("isDir")).toBool(), true);
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("notes.txt"));
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("isImage")).toBool(), false);
        QCOMPARE(entries.at(2).toMap().value(QStringLiteral("thumbnail")).toString(), QString());
        QCOMPARE(entries.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("photo.png"));
        QCOMPARE(entries.at(3).toMap().value(QStringLiteral("isImage")).toBool(), true);
        const QString expectedThumb =
            QUrl::fromLocalFile(QFileInfo(temp.filePath(QStringLiteral("photo.png"))).canonicalFilePath()).toString();
        QCOMPARE(entries.at(3).toMap().value(QStringLiteral("thumbnail")).toString(), expectedThumb);

        // Enabling showHidden exposes dotfiles.
        model.setShowHidden(true);
        QCOMPARE(model.entries().size(), 5);
        QVERIFY(!findEntry(model.entries(), QStringLiteral(".secret.txt")).isEmpty());
    }

    void globAndMimeFiltersControlSelectabilityAndRoundTrip()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("sub")));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("pic.png")), kTinyPng));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("doc.txt")), QByteArrayLiteral("plain text")));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("archive.bin")), QByteArrayLiteral("\x00\x01\x02\x03")));

        FilePickerModel model;
        QVERIFY(model.navigateTo(temp.path()));
        QCOMPARE(model.entries().size(), 4);

        const QList<FileFilter> filters{
            FileFilter{QStringLiteral("PNG images"), {FilterRule{FilterRule::Kind::Glob, QStringLiteral("*.png")}}},
            FileFilter{QStringLiteral("Text files"),
                       {FilterRule{FilterRule::Kind::MimeType, QStringLiteral("text/plain")}}},
            FileFilter{QStringLiteral("All files"), {FilterRule{FilterRule::Kind::Glob, QStringLiteral("*")}}},
        };
        model.setStructuredFilters(filters, 0);

        // Round-tripping setFilters(filters()) must not duplicate rules.
        model.setFilters(model.filters());
        QCOMPARE(model.structuredFilters(), filters);

        const auto assertSelectable = [&](const QString& name, bool expected) {
            const QVariantMap entry = findEntry(model.entries(), name);
            QVERIFY2(!entry.isEmpty(), qPrintable(QStringLiteral("Missing entry %1").arg(name)));
            QCOMPARE(entry.value(QStringLiteral("selectable")).toBool(), expected);
        };

        // Glob filter: only PNG and directories are selectable.
        QCOMPARE(model.entries().size(), 4);
        assertSelectable(QStringLiteral("sub"), true);
        assertSelectable(QStringLiteral("pic.png"), true);
        assertSelectable(QStringLiteral("doc.txt"), false);
        assertSelectable(QStringLiteral("archive.bin"), false);

        // MIME filter: only text/plain and directories are selectable.
        model.setActiveFilterIndex(1);
        assertSelectable(QStringLiteral("pic.png"), false);
        assertSelectable(QStringLiteral("doc.txt"), true);
        assertSelectable(QStringLiteral("archive.bin"), false);

        // Folder mode: only directories are selectable regardless of filter.
        model.setActiveFilterIndex(2);
        model.setMode(QStringLiteral("folder"));
        assertSelectable(QStringLiteral("sub"), true);
        assertSelectable(QStringLiteral("pic.png"), false);
        assertSelectable(QStringLiteral("doc.txt"), false);
    }

    void saveModeFileExistsBrokenSymlinkAndResolveSavePath()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("folder")));
        QVERIFY(writeFile(temp.filePath(QStringLiteral("existing.txt")), QByteArrayLiteral("data")));
        QVERIFY(
            QFile::link(temp.filePath(QStringLiteral("missing-target")), temp.filePath(QStringLiteral("dangling"))));

        FilePickerModel model;
        model.setMode(QStringLiteral("save"));
        QVERIFY(model.navigateTo(temp.path()));

        model.setFileName(QStringLiteral("new.txt"));
        QCOMPARE(model.fileExists(), false);
        QCOMPARE(model.resolveSavePath(QStringLiteral("new.txt")),
                 QDir(model.currentPath()).filePath(QStringLiteral("new.txt")));

        model.setFileName(QStringLiteral("existing.txt"));
        QCOMPARE(model.fileExists(), true);

        // Broken symlinks occupy the path and must report fileExists = true.
        model.setFileName(QStringLiteral("dangling"));
        QCOMPARE(model.fileExists(), true);

        // A directory with the same name is not a replaceable file.
        model.setFileName(QStringLiteral("folder"));
        QCOMPARE(model.fileExists(), false);

        // Path traversal, separators and control characters are rejected.
        QCOMPARE(model.resolveSavePath(QStringLiteral("../escape.txt")), QString());
        QCOMPARE(model.resolveSavePath(QStringLiteral("sub/file.txt")), QString());
        QCOMPARE(model.resolveSavePath(QStringLiteral("..")), QString());
        QCOMPARE(model.resolveSavePath(QStringLiteral("\tfile.txt")), QString());
        QCOMPARE(model.resolveSavePath(QStringLiteral("file.txt\n")), QString());
        QCOMPARE(model.resolveSavePath(QString()), QString());
    }

    void createFolderValidatesAndRefreshes()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());

        FilePickerModel model;
        QVERIFY(model.navigateTo(temp.path()));

        // Invalid names (including leading/trailing control chars) fail and set lastError.
        QVERIFY(!model.createFolder(QString()));
        QVERIFY(!model.lastError().isEmpty());
        QVERIFY(!model.createFolder(QStringLiteral("bad/name")));
        QVERIFY(!model.createFolder(QStringLiteral("bad\\name")));
        QVERIFY(!model.createFolder(QStringLiteral("..")));
        QVERIFY(!model.createFolder(QStringLiteral("\tProjects")));
        QVERIFY(!model.createFolder(QStringLiteral("Projects\n")));
        QVERIFY(!model.createFolder(QStringLiteral("bad\x01name")));

        // Valid name creates the directory and updates entries.
        QVERIFY(model.createFolder(QStringLiteral("Projects")));
        QVERIFY(model.lastError().isEmpty());
        QVERIFY(QFileInfo(temp.filePath(QStringLiteral("Projects"))).isDir());
        QVERIFY(!findEntry(model.entries(), QStringLiteral("Projects")).isEmpty());

        // Creating the same folder twice fails cleanly.
        QVERIFY(!model.createFolder(QStringLiteral("Projects")));
        QVERIFY(!model.lastError().isEmpty());
    }

    void navigateToResolvesRelativeAndRejectsInvalid()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("child")));
        const QString filePath = temp.filePath(QStringLiteral("plain.txt"));
        QVERIFY(writeFile(filePath, QByteArrayLiteral("abc")));

        FilePickerModel model;
        // Relative path without a current directory fails.
        QVERIFY(!model.navigateTo(QStringLiteral("child")));
        QVERIFY(!model.lastError().isEmpty());

        QVERIFY(model.navigateTo(temp.path()));
        const QString before = model.currentPath();

        // Relative path resolves against currentPath.
        QVERIFY(model.navigateTo(QStringLiteral("child")));
        QCOMPARE(model.currentPath(), QFileInfo(temp.filePath(QStringLiteral("child"))).canonicalFilePath());

        QVERIFY(model.navigateTo(before));
        QVERIFY(!model.navigateTo(temp.filePath(QStringLiteral("does-not-exist"))));
        QCOMPARE(model.currentPath(), before);
        QVERIFY(!model.lastError().isEmpty());

        QVERIFY(!model.navigateTo(filePath));
        QCOMPARE(model.currentPath(), before);
        QVERIFY(!model.lastError().isEmpty());
    }

    void derivedStateUpdatesBeforeSignalsAndConfigureBatches()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(writeFile(temp.filePath(QStringLiteral("note.txt")), QByteArrayLiteral("hi")));

        FilePickerModel model;
        int entriesCountAtPathSignal = -1;
        QObject::connect(&model, &FilePickerModel::currentPathChanged, &model, [&] {
            entriesCountAtPathSignal = static_cast<int>(model.entries().size());
        });

        QSignalSpy entriesSpy(&model, &FilePickerModel::entriesChanged);
        model.configure(QStringLiteral("save"), {}, 0, temp.path(), QStringLiteral("note.txt"));
        QCOMPARE(entriesCountAtPathSignal, 1);
        QCOMPARE(entriesSpy.size(), 1);
        QCOMPARE(model.fileExists(), true);
        QCOMPARE(model.lastError(), QString());
    }

    void formatByteSizeAndQmlInstantiation()
    {
        QCOMPARE(FilePickerModel::formatByteSize(512), QStringLiteral("512 B"));
        QCOMPARE(FilePickerModel::formatByteSize(2048), QStringLiteral("2.0 KB"));
        QCOMPARE(FilePickerModel::formatByteSize(15 * 1024), QStringLiteral("15 KB"));
        QCOMPARE(FilePickerModel::formatByteSize(2LL * 1024 * 1024), QStringLiteral("2.0 MB"));

        registerQmlTypes();
        registerQmlTypes();

        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import Phosphor.FilePicker 1.0\nFilePickerModel {}\n",
                          QUrl(QStringLiteral("qrc:/test_filepickermodel.qml")));
        QVERIFY2(!component.isError(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> instance(component.create());
        QVERIFY2(instance, qPrintable(component.errorString()));
        QVERIFY(qobject_cast<FilePickerModel*>(instance.get()) != nullptr);
    }
};

QTEST_MAIN(TestFilePickerModel)
#include "test_filepickermodel.moc"
