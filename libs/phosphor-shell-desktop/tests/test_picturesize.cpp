// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The size of a picture from its header, and that an ended read says nothing any more.

#include "pictureheader.h"
#include "testhome.h"

#include <PhosphorShellDesktop/PictureSize.h>

#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageIOHandler>
#include <QImageIOPlugin>
#include <QImageReader>
#include <QImageWriter>
#include <QProcess>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QtPlugin>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <utility>

#include <sys/stat.h>
#include <unistd.h>

using namespace PhosphorShellDesktop;
using namespace Qt::StringLiterals;

namespace {

QByteArray pictureOf(QSize size, const char* format)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    return writer.write(image) ? bytes : QByteArray();
}

/// A JPEG picture with parts of this many bytes before its size, as a color profile makes them.
QByteArray withLongHeader(const QByteArray& jpeg, qsizetype bytes)
{
    QByteArray parts;
    while (parts.size() < bytes) {
        parts += QByteArray("\xff\xed\xff\xff", 4) + QByteArray(0xffff - 2, 'x');
    }
    return jpeg.first(2) + parts + jpeg.sliced(2);
}

/// A JPEG picture with an EXIF part that says how a program turns it. The writer of Qt turns the pixels.
QByteArray withOrientation(const QByteArray& jpeg, char orientation)
{
    QByteArray exif(
        "\xff\xe1\x00\x22"
        "Exif\0\0"
        "MM\0*\0\0\0\x08"
        "\0\x01"
        "\x01\x12\0\x03\0\0\0\x01\0?\0\0"
        "\0\0\0\0",
        36);
    exif[exif.indexOf('?')] = orientation;
    return jpeg.first(2) + exif + jpeg.sliced(2);
}

/// The reads of a picture whose disk hangs.
struct Hang
{
    QSemaphore isHere;
    QSemaphore goOn;
};

Hang& hang()
{
    // Never destroyed, because a thread can wait here at the exit.
    static auto* const hang = new Hang;
    return *hang;
}

const QByteArray hangingPicture = "HANGS";

const QByteArray exitArgument = "--exit-in-a-read";
constexpr int exitCode = 3;

/// Its size comes when the test lets it.
class HangingPicture : public QImageIOHandler
{
public:
    bool canRead() const override
    {
        return true;
    }
    bool read(QImage*) override
    {
        return false;
    }
    bool supportsOption(ImageOption option) const override
    {
        return option == Size;
    }
    QVariant option(ImageOption) const override
    {
        hang().isHere.release();
        hang().goOn.acquire();
        return QSize(7, 8);
    }
};

/// The part of a file that is in the memory before Qt looks for the format.
constexpr qint64 startBytes = 64 * 1024;
const QByteArray greedyMark = "GREEDY";
const QByteArray wholeMark = "WHOLE!";
/// Its reader says that it is a TIFF file.
const QByteArray tiffMark = "TIFF!!";

/// Its mark is at the end of the start.
QByteArray farPicture(const QByteArray& mark, qint64 moreBytes)
{
    return QByteArray(startBytes - mark.size(), ' ') + mark + QByteArray(moreBytes, ' ');
}

/// It reads the whole file, and it gives a size also when it does not get all of it.
class GreedyPicture : public HangingPicture
{
public:
    QVariant option(ImageOption) const override
    {
        while (!device()->read(4096).isEmpty()) { }
        return QSize(7, 8);
    }
};

/// It reads the whole file with one call, and it gives another size when it does not get all of it.
class WholePicture : public HangingPicture
{
public:
    QVariant option(ImageOption) const override
    {
        return device()->readAll().size() == device()->size() ? QSize(7, 8) : QSize(7, 9);
    }
};

/// Reads a byte after the start, as a format with a mark at a far place. Then the device is at its start again.
void lookFarAway(QIODevice* device)
{
    if (device->size() > startBytes && device->seek(startBytes)) {
        device->read(1);
    }
    device->seek(0);
}

} // namespace

/// Qt asks it, while Qt holds its lock, about each picture that no plugin before it knows.
class HangingPicturePlugin : public QImageIOPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "hangingpicture.json")

public:
    Capabilities capabilities(QIODevice* device, const QByteArray&) const override
    {
        if (!device) {
            return {};
        }
        lookFarAway(device);
        return device->peek(hangingPicture.size()) == hangingPicture || hasMark(device, greedyMark)
                || hasMark(device, wholeMark) || hasMark(device, tiffMark)
            ? CanRead
            : Capabilities();
    }
    QImageIOHandler* create(QIODevice* device, const QByteArray& format) const override
    {
        HangingPicture* const handler = hasMark(device, greedyMark)   ? new GreedyPicture
            : hasMark(device, wholeMark) || hasMark(device, tiffMark) ? new WholePicture
                                                                      : new HangingPicture;
        handler->setDevice(device);
        handler->setFormat(hasMark(device, tiffMark) ? QByteArray("tiff") : format);
        return handler;
    }

private:
    static bool hasMark(QIODevice* device, const QByteArray& mark)
    {
        return device->peek(startBytes).endsWith(mark);
    }
};

class TestPictureSize : public QObject
{
    Q_OBJECT

    const TestHome m_home;

    QString put(const QString& name, const QByteArray& content)
    {
        QFile file(m_home.path(name));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size() ? file.fileName() : QString();
    }

private Q_SLOTS:
    void theSize_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QSize>("size"); // not valid for none
        const QByteArray png = pictureOf({31, 17}, "png");
        const QByteArray jpeg = pictureOf({31, 17}, "jpg");
        QTest::newRow("png") << u"a.png"_s << png << QSize(31, 17);
        QTest::newRow("jpeg") << u"a.jpg"_s << jpeg << QSize(31, 17);
        QTest::newRow("another extension") << u"a.jpg"_s << png << QSize(31, 17);
        QTest::newRow("a name for an address") << u"100% #1?.png"_s << png << QSize(31, 17);
        QTest::newRow("a photo turned right") << u"a.jpg"_s << withOrientation(jpeg, 6) << QSize(17, 31);
        QTest::newRow("a photo turned left") << u"a.jpg"_s << withOrientation(jpeg, 8) << QSize(17, 31);
        QTest::newRow("upside down") << u"a.jpg"_s << withOrientation(jpeg, 3) << QSize(31, 17);
        QTest::newRow("a mark at the end of the start") << u"a.far"_s << farPicture(greedyMark, 0) << QSize(7, 8);
        QTest::newRow("all of the file") << u"a.far"_s << farPicture(greedyMark, 4 * 1024 * 1024) << QSize(7, 8);
        QTest::newRow("more than the limit") << u"a.far"_s << farPicture(greedyMark, PictureSize::maxBytes) << QSize();
        QTest::newRow("all of the file in one call") << u"a.far"_s << farPicture(wholeMark, 40 * 1000) << QSize(7, 8);
        QTest::newRow("a TIFF picture") << u"a.tif"_s << farPicture(tiffMark, 0) << QSize(7, 8);
        QTest::newRow("a TIFF picture with no extension") << u"a"_s << farPicture(tiffMark, 0) << QSize(7, 8);
        QTest::newRow("a raw photo") << u"a.NEF"_s << farPicture(tiffMark, 0) << QSize();
        QTest::newRow("another raw photo") << u"a.dng"_s << farPicture(tiffMark, 0) << QSize();
        QTest::newRow("as long as the limit")
            << u"a.far"_s << farPicture(greedyMark, PictureSize::maxBytes - startBytes) << QSize(7, 8);
        QTest::newRow("more than the limit in one call")
            << u"a.far"_s << farPicture(wholeMark, PictureSize::maxBytes) << QSize();
        QTest::newRow("only the header is there") << u"a.png"_s << png.first(png.indexOf("IDAT") + 4) << QSize(31, 17);
        QTest::newRow("a long header") << u"a.jpg"_s << withLongHeader(jpeg, 4 * 1024 * 1024) << QSize(31, 17);
        QTest::newRow("a header that is too long")
            << u"a.jpg"_s << withLongHeader(jpeg, PictureSize::maxBytes) << QSize();
        QTest::newRow("a broken header") << u"a.png"_s << png.first(20) << QSize();
        QTest::newRow("a part of the header") << u"a.png"_s << png.first(40) << QSize();
        QTest::newRow("no picture") << u"a.png"_s << QByteArray("text") << QSize();
        QTest::newRow("empty") << u"a.png"_s << QByteArray() << QSize();
        QTest::newRow("a drawing") << u"a.svg"_s
                                   << QByteArray(
                                          "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"31\" height=\"17\"/>")
                                   << QSize();
    }
    void theSize()
    {
        QFETCH(QString, name);
        QFETCH(QByteArray, content);
        QFETCH(QSize, size);
        const QString path = put(name, content);
        QVERIFY(!path.isEmpty());
        // Here it has no thread and no limit of time.
        QCOMPARE(sizeOfPicture(path, PictureSize::maxBytes,
                               [] {
                                   return false;
                               }),
                 size);
        // The object still works after a read with no signal.
        const QString last = put(u"last.png"_s, pictureOf({5, 6}, "png"));
        PictureSize pictures;
        QList<QVariantList> told;
        connect(&pictures, &PictureSize::sized, this, [&told](quint64 id, int width, int height) {
            told.append({id, width, height});
        });
        const quint64 id = pictures.read(path);
        QVERIFY(told.isEmpty()); // not inside of the call
        if (size.isValid()) {
            QTRY_COMPARE_WITH_TIMEOUT(told, (QList<QVariantList>{{id, size.width(), size.height()}}), 30000);
            return;
        }
        QTest::qWait(300);
        QCOMPARE(told, QList<QVariantList>());
        const quint64 next = pictures.read(last);
        QTRY_COMPARE_WITH_TIMEOUT(told, (QList<QVariantList>{{next, 5, 6}}), 30000);
    }

    /// The disk does not give what the reader asks for, as with an error. So the size that the reader gives is not
    /// sure.
    void aFileThatGetsShorter()
    {
        const QString path = put(u"a.far"_s, farPicture(greedyMark, 100 * 1000));
        int reads = 0;
        const QSize size = sizeOfPicture(path, PictureSize::maxBytes, [&] {
            // Two of the start of the file, and then the first one for the disk.
            if (++reads == 3) {
                QFile::resize(path, startBytes);
            }
            return false;
        });
        QCOMPARE(QFileInfo(path).size(), startBytes);
        QCOMPARE(size, QSize());
    }

    /// A disk can hang in the last read until long after the stop.
    void aStopInTheLastRead()
    {
        const QString path = put(u"a.far"_s, farPicture(greedyMark, 1000));
        for (const int last : {4, 1000}) {
            int reads = 0;
            const QSize size = sizeOfPicture(path, PictureSize::maxBytes, [&] {
                return ++reads >= last;
            });
            QCOMPARE(size, last == 4 ? QSize() : QSize(7, 8));
        }
    }

    void onlyAFile()
    {
        const QString picture = put(u"a.png"_s, pictureOf({31, 17}, "png"));
        const QString link = m_home.path(u"link.png"_s);
        const QString pipe = m_home.path(u"pipe.png"_s);
        QVERIFY(QFile::link(picture, link) && ::mkfifo(QFile::encodeName(pipe).constData(), 0600) == 0);
        PictureSize pictures;
        QSignalSpy told(&pictures, &PictureSize::sized);
        const auto goOn = [] {
            return false;
        };
        QCOMPARE(sizeOfPicture(picture, PictureSize::maxBytes, goOn), QSize(31, 17));
        for (const QString& path : {link, pipe, m_home.path(u"gone.png"_s), m_home.path({}), QString()}) {
            QCOMPARE(sizeOfPicture(path, PictureSize::maxBytes, goOn), QSize());
            pictures.read(path);
            QTest::qWait(100);
        }
        QCOMPARE(told.size(), 0);
        const quint64 id = pictures.read(picture);
        QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 30000);
        QCOMPARE(told.constFirst().constFirst().toULongLong(), id);
    }

    /// The signal of the first read is in the queue, or its thread still works.
    void anEndedReadSaysNothing()
    {
        const QString first = put(u"a.png"_s, pictureOf({31, 17}, "png"));
        const QString second = put(u"b.png"_s, pictureOf({5, 6}, "png"));
        for (const int waitMs : {0, 200}) {
            PictureSize pictures;
            QSignalSpy told(&pictures, &PictureSize::sized);
            pictures.read(first);
            QTest::qSleep(waitMs); // no event loop here
            pictures.stop();
            QTest::qWait(300);
            QCOMPARE(told.size(), 0);

            pictures.read(first);
            QTest::qSleep(waitMs);
            const quint64 id = pictures.read(second);
            QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 30000);
            QTest::qWait(300);
            QCOMPARE(told.size(), 1);
            QCOMPARE(told.constFirst(), (QVariantList{id, 5, 6}));
        }
    }

    /// Qt has one lock for all pictures of the program. So a thread that waits for its disk must not hold it.
    void aDiskThatHangsStopsNoOtherPicture_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QSize>("expected");
        QTest::newRow("jpeg") << withLongHeader(pictureOf({31, 17}, "jpg"), 300 * 1024) << QSize(31, 17);
        QTest::newRow("a format with a mark at a far place") << farPicture(greedyMark, 20 * 1000) << QSize(7, 8);
    }
    void aDiskThatHangsStopsNoOtherPicture()
    {
        QFETCH(QByteArray, content);
        QFETCH(QSize, expected);
        const QString slow = put(u"a.slow"_s, content);
        const QString other = put(u"b.png"_s, pictureOf({5, 6}, "png"));
        bool isOver = false;
        int held = 0;
        // Each read of the disk hangs one time.
        for (; !isOver; ++held) {
            QSemaphore isHere;
            QSemaphore goOn;
            std::atomic<bool> isDone = false;
            QSize size;
            std::thread slowRead([&, count = 0]() mutable {
                size = sizeOfPicture(slow, PictureSize::maxBytes, [&] {
                    if (count++ == held) {
                        isHere.release();
                        goOn.acquire();
                    }
                    return false;
                });
                isDone = true;
                isHere.release();
            });
            isHere.acquire();
            isOver = isDone;
            QSemaphore isRead;
            QSize otherSize;
            std::thread otherRead([&] {
                otherSize = QImageReader(other).size();
                isRead.release();
            });
            const bool isFree = isRead.tryAcquire(1, 10000);
            goOn.release();
            slowRead.join();
            otherRead.join();
            QVERIFY2(isFree, qPrintable(QString::number(held)));
            QCOMPARE(otherSize, QSize(5, 6));
            QCOMPARE(size, expected);
        }
        QVERIFY2(held > 2, qPrintable(QString::number(held)));
    }

    /// More reads than threads. Only the last one counts.
    void manyReads()
    {
        const QString path = put(u"a.png"_s, pictureOf({31, 17}, "png"));
        PictureSize pictures;
        QSignalSpy told(&pictures, &PictureSize::sized);
        quint64 last = 0;
        for (int i = 0; i < 200; ++i) {
            last = pictures.read(path);
        }
        QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 30000);
        QTest::qWait(100);
        QCOMPARE(told.size(), 1);
        QCOMPARE(told.constFirst().constFirst().toULongLong(), last);
    }

    void fourReadsThatHang()
    {
        const QString path = put(u"a.hang"_s, hangingPicture);
        PictureSize pictures;
        QSignalSpy told(&pictures, &PictureSize::sized);
        for (int i = 0; i < 4; ++i) {
            pictures.read(path);
            QVERIFY(hang().isHere.tryAcquire(1, 30000));
        }
        // There is no thread for the next one.
        const quint64 last = pictures.read(path);
        const bool isStarted = hang().isHere.tryAcquire(1, 500);
        hang().goOn.release(5);
        QVERIFY(!isStarted);
        // It starts when one of them ends, and the others say nothing.
        QTRY_COMPARE_WITH_TIMEOUT(told.size(), 1, 30000);
        QCOMPARE(told.constFirst(), (QVariantList{last, 7, 8}));
        QVERIFY(hang().isHere.tryAcquire(1, 30000));
    }

    /// The end of the dialog does not wait for the disk.
    void theEndOfTheObjectInAReadThatHangs()
    {
        const QString path = put(u"a.hang"_s, hangingPicture);
        // The best of some tries, because this computer can be slow for another reason.
        qint64 bestMs = 60000;
        for (int i = 0; i < 5; ++i) {
            QElapsedTimer clock;
            {
                PictureSize pictures;
                pictures.read(path);
                QVERIFY(hang().isHere.tryAcquire(1, 30000));
                clock.start();
            }
            bestMs = std::min(bestMs, clock.elapsed());
            hang().goOn.release();
        }
        QVERIFY2(bestMs < 300, qPrintable(QString::number(bestMs)));
    }

    /// The exit waits for a thread that works, and only a short time for one that hangs.
    void theExitOfTheProgram()
    {
        const QString large = put(u"a.far"_s, farPicture(greedyMark, 4 * 1024 * 1024));
        const QString slow = put(u"a.hang"_s, hangingPicture);
        QStringList paths(20, large);
        paths.append(slow);
        for (const QString& path : std::as_const(paths)) {
            QElapsedTimer clock;
            clock.start();
            QProcess program;
            program.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(exitArgument), path});
            QVERIFY(program.waitForFinished(60000));
            QCOMPARE(program.exitStatus(), QProcess::NormalExit);
            QCOMPARE(program.exitCode(), exitCode);
            QVERIFY(path == large || clock.elapsed() >= 450);
        }
    }

    void theEndOfTheObject()
    {
        const QString path = put(u"a.png"_s, pictureOf({31, 17}, "png"));
        for (int i = 0; i < 50; ++i) {
            PictureSize pictures;
            pictures.read(path);
        }
    }
};

Q_IMPORT_PLUGIN(HangingPicturePlugin)

/// The program that `theExitOfTheProgram()` starts. It ends while a thread reads the picture.
[[noreturn]] void exitInARead(int& argc, char** argv)
{
    const QCoreApplication app(argc, argv);
    static auto* const pictures = new PictureSize;
    pictures->read(QFile::decodeName(argv[2]));
    if (QFile::decodeName(argv[2]).endsWith(u".hang"_s)) {
        hang().isHere.acquire();
    }
    std::exit(exitCode);
}

int main(int argc, char** argv)
{
    if (argc == 3 && argv[1] == exitArgument) {
        exitInARead(argc, argv);
    }
    QGuiApplication app(argc, argv);
    TestPictureSize test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_picturesize.moc"
