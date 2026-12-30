// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The formats of the file managers for files on a clipboard. Nothing here touches a
// file or a clipboard.

#include <PhosphorServiceFiles/ClipboardFiles.h>

#include <QTest>

using namespace PhosphorServiceFiles;
using namespace Qt::StringLiterals;

namespace {

constexpr auto kGnome = "x-special/gnome-copied-files"_L1;
constexpr auto kUris = "text/uri-list"_L1;
constexpr auto kKde = "application/x-kde-cutselection"_L1;

using Read = std::expected<ClipboardFiles, FilePasteError>;

ClipboardContents contentsOf(const QByteArray& gnome, const QByteArray& uris, const QByteArray& kde)
{
    ClipboardContents contents;
    for (const auto& [format, bytes] : {std::pair(kGnome, gnome), std::pair(kUris, uris), std::pair(kKde, kde)}) {
        if (!bytes.isNull()) {
            contents.insert(format, bytes);
        }
    }
    return contents;
}

Read readUri(const QByteArray& uri)
{
    return readClipboardFiles({{kUris, uri + "\r\n"}});
}

} // namespace

class ClipboardFilesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theFormats()
    {
        QCOMPARE(clipboardFileFormats(), (QStringList{kGnome, kUris, kKde}));
    }

    // The bytes that other programs read.
    void whatOtherProgramsGet()
    {
        const QByteArrayList paths{"/home/maya/A b.txt", "/home/maya/100%#?;'.png"};
        const QByteArray first = "file:///home/maya/A%20b.txt";
        const QByteArray second = "file:///home/maya/100%25%23%3F%3B%27.png";
        QCOMPARE(writeClipboardFiles({paths, true}),
                 contentsOf("cut\n" + first + '\n' + second, first + "\r\n" + second + "\r\n", "1"));
        QCOMPARE(writeClipboardFiles({paths, false}),
                 contentsOf("copy\n" + first + '\n' + second, first + "\r\n" + second + "\r\n", "0"));
        for (const QByteArray& path : {QByteArray(), QByteArray("a"), QByteArray("/"), QByteArray("/a/../b"),
                                       QByteArray("/a\0b", 4), QByteArray("/a/")}) {
            QVERIFY2(writeClipboardFiles({{path}, true}).isEmpty(), path.constData());
        }
        QVERIFY(writeClipboardFiles({}).isEmpty());
    }

    // Each byte that a name can have comes back as it was.
    void eachByteOfAName()
    {
        QByteArray name;
        for (int byte = 1; byte < 256; ++byte) {
            if (byte != '/') {
                name.append(char(byte));
            }
        }
        const ClipboardFiles files{{"/" + name, "/caf\xE9", "/-n", "/...", "/ "}, true};
        QCOMPARE(readClipboardFiles(writeClipboardFiles(files)), Read(files));
    }

    void whatOtherProgramsGive_data()
    {
        QTest::addColumn<QByteArray>("gnome");
        QTest::addColumn<QByteArray>("uris");
        QTest::addColumn<QByteArray>("kde");
        QTest::addColumn<QByteArrayList>("paths");
        QTest::addColumn<bool>("isCut");
        const QByteArray none;
        const QByteArrayList ab{"/a", "/b"};
        QTest::newRow("Nautilus, a cut") << "cut\nfile:///a\nfile:///b"_ba << "file:///a\r\nfile:///b\r\n"_ba << none
                                         << ab << true;
        QTest::newRow("Nautilus, a copy")
            << "copy\nfile:///a\nfile:///b"_ba << "file:///a\r\nfile:///b\r\n"_ba << none << ab << false;
        QTest::newRow("PCManFM-Qt, a cut")
            << "cut\nfile:///a\nfile:///b\n"_ba << "file:///a\r\nfile:///b\r\n"_ba << "1"_ba << ab << true;
        QTest::newRow("KDE, a cut") << none << "file:///a\r\nfile:///b\r\n"_ba << "1"_ba << ab << true;
        QTest::newRow("KDE, a copy") << none << "file:///a\r\nfile:///b\r\n"_ba << "0"_ba << ab << false;
        QTest::newRow("only the GNOME format") << "cut\nfile:///a"_ba << none << none << QByteArrayList{"/a"} << true;
        QTest::newRow("only URIs") << none << "# a comment\r\nfile:///a\nfile:///b"_ba << none << ab << false;
        // When the formats do not agree, no file goes away.
        QTest::newRow("KDE says copy") << "cut\nfile:///a"_ba << none << "0"_ba << QByteArrayList{"/a"} << false;
        QTest::newRow("GNOME says copy") << "copy\nfile:///a"_ba << none << "1"_ba << QByteArrayList{"/a"} << false;
        QTest::newRow("other files") << "cut\nfile:///a"_ba << "file:///b"_ba << "1"_ba << QByteArrayList{"/a"}
                                     << false;
        QTest::newRow("the mark is no cut") << none << "file:///a"_ba << "01"_ba << QByteArrayList{"/a"} << false;
        QTest::newRow("twice the same file") << none << "file:///a\r\nfile:/a\r\nfile://localhost//a/\r\nFILE:///%61"_ba
                                             << none << QByteArrayList{"/a"} << false;
    }
    void whatOtherProgramsGive()
    {
        QFETCH(const QByteArray, gnome);
        QFETCH(const QByteArray, uris);
        QFETCH(const QByteArray, kde);
        QFETCH(const QByteArrayList, paths);
        QFETCH(const bool, isCut);
        QCOMPARE(readClipboardFiles(contentsOf(gnome, uris, kde)), Read(ClipboardFiles{paths, isCut}));
    }

    void noFiles()
    {
        const Read none = std::unexpected(FilePasteError::NoFiles);
        QCOMPARE(readClipboardFiles({}), none);
        QCOMPARE(readClipboardFiles({{u"text/plain"_s, "/home/maya/a"}}), none);
        QCOMPARE(readClipboardFiles(contentsOf("cut", {}, "1")), none);
        QCOMPARE(readClipboardFiles(contentsOf("copy\n\n", "\r\n# only a comment\r\n", {})), none);
    }

    void aBadEntryRefusesTheList_data()
    {
        QTest::addColumn<QByteArray>("uri");
        QTest::addColumn<FilePasteError>("error");
        QTest::newRow("web") << "https://example.org/a"_ba << FilePasteError::NotLocal;
        QTest::newRow("a trash") << "trash:/a"_ba << FilePasteError::NotLocal;
        QTest::newRow("a host") << "file://server/a"_ba << FilePasteError::NotLocal;
        QTest::newRow("a host, and no path") << "file://server"_ba << FilePasteError::NotLocal;
        for (const char* const uri : {"/a",
                                      "a",
                                      ":/a",
                                      "file:a",
                                      "file:",
                                      "file://",
                                      "file:///",
                                      "file://localhost",
                                      "file:///a/../b",
                                      "file:///a/%2E%2e/b",
                                      "file:///./a",
                                      "file:///a%2Fb",
                                      "file:///a%00",
                                      "file:///a%",
                                      "file:///a%2",
                                      "file:///a%zz",
                                      "file:///a%-1",
                                      "file:///a?b",
                                      "file:///a#b",
                                      "file:///a\tb",
                                      "file:///a\rb",
                                      " file:///a"}) {
            const QByteArray bytes = uri;
            QTest::newRow(uri) << bytes
                               << (bytes.startsWith(' ') ? FilePasteError::NotLocal : FilePasteError::InvalidList);
        }
        QTest::newRow("a NUL") << QByteArray("file:///a\0b", 11) << FilePasteError::InvalidList;
        QTest::newRow("a long name") << "file:///" + QByteArray(256, 'a') << FilePasteError::InvalidList;
        QTest::newRow("a long path") << "file://" + QByteArray("/aaaaaaa").repeated(512) << FilePasteError::InvalidList;
    }
    void aBadEntryRefusesTheList()
    {
        QFETCH(const QByteArray, uri);
        QFETCH(const FilePasteError, error);
        const Read refused = std::unexpected(error);
        QCOMPARE(readUri(uri), refused);
        QCOMPARE(readUri("file:///good\r\n" + uri), refused);
        QCOMPARE(readClipboardFiles({{kGnome, "cut\nfile:///good\n" + uri}}), refused);
    }

    void aDamagedGnomeList()
    {
        const Read refused = std::unexpected(FilePasteError::InvalidList);
        for (const char* const text : {"file:///a", "CUT\nfile:///a", "move\nfile:///a", "\ncut\nfile:///a"}) {
            QCOMPARE(readClipboardFiles(contentsOf(text, "file:///a", "1")), refused);
        }
    }

    void theLimits()
    {
        const Read refused = std::unexpected(FilePasteError::TooLarge);
        ClipboardFiles files;
        for (int i = 0; i < kMaxClipboardFiles; ++i) {
            files.paths.append("/" + QByteArray::number(i));
        }
        QCOMPARE(readClipboardFiles(writeClipboardFiles(files)), Read(files));
        files.paths.append("/one more");
        QVERIFY(writeClipboardFiles(files).isEmpty());
        QCOMPARE(readUri("file:///" + files.paths.join("\r\nfile:///")), refused);
        QCOMPARE(readUri('#' + QByteArray(kMaxClipboardBytes, 'a')), refused);
        QCOMPARE(readClipboardFiles({{kKde, QByteArray(kMaxClipboardBytes + 1, '1')}}), refused);
    }
};

QTEST_APPLESS_MAIN(ClipboardFilesTest)
#include "test_clipboardfiles.moc"
