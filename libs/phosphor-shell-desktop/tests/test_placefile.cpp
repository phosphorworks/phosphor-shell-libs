// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "placefile.h"
#include "testhome.h"

#include <QFileInfo>
#include <QTest>

using namespace PhosphorShellDesktop;

namespace {

PlaceBook sample()
{
    PlaceBook book;
    book.monitors = {{QStringLiteral("ACME \u00e9"), QStringLiteral("DP-1"), false},
                     {QStringLiteral("Twin"), QStringLiteral("DP-2"), true}};
    book.places.insert("plain.txt", {0, {3, 4}, 0});
    book.places.insert("bad \xff\xfe % \n\"\\ \xc3\xa9", {1, {0.125, 7.333}, 0});
    book.places.insert(".gone", {1, {999, 0}, 5});
    return book;
}

QByteArray withPlace(const QByteArray& place)
{
    return R"({"version":1,"monitors":[{"identity":"A","name":"DP-1"}],"places":{"ok":{"monitor":0,"column":1,"row":2},)"
        + place + "}}";
}

} // namespace

class TestPlaceFile : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void givesBackWhatItGot()
    {
        const QByteArray text = placesToText(sample());
        const ParsedPlaces parsed = parsePlaces(text);
        QCOMPARE(parsed.problem, QString());
        QCOMPARE(parsed.book, sample());
        QCOMPARE(placesToText(parsed.book), text);
    }

    void eachByteOfANameComesBack()
    {
        PlaceBook book{{{QStringLiteral("A"), QStringLiteral("x"), false}}, {}};
        for (int byte = 1; byte < 256; ++byte) {
            if (byte != '/') {
                book.places.insert(QByteArray("n") + char(byte), {0, {1, 1}, 0});
            }
        }
        QCOMPARE(parsePlaces(placesToText(book)).book, book);
    }

    void leavesOutWhatIsNoFileName()
    {
        PlaceBook book{{{QStringLiteral("A"), QStringLiteral("x"), false}}, {}};
        book.places.insert("a/2", {0, {1, 1}, 0});
        book.places.insert(QByteArray(kMaxNameBytes + 1, 'n'), {0, {1, 1}, 0});
        QCOMPARE(parsePlaces(placesToText(book)).book, PlaceBook());
    }

    void largestFileCanBeRead()
    {
        PlaceBook book{{{QStringLiteral("A"), QStringLiteral("x"), false}}, {}};
        for (int i = 0; i < kMaxSavedPlaces + 500; ++i) {
            const QByteArray number = QByteArray::number(i);
            const bool gone = i % 10 == 0;
            book.places.insert(number + QByteArray(kMaxNameBytes - number.size(), '\xff'),
                               {0, {998.123, 998.123}, gone ? i + 1 : 0});
        }
        const QByteArray text = placesToText(book);
        QVERIFY2(text.size() < kMaxPlaceFileBytes, QByteArray::number(text.size()).constData());
        const ParsedPlaces parsed = parsePlaces(text);
        QCOMPARE(parsed.book.places.size(), kMaxSavedPlaces);
        const auto isHere = [](const SavedPlace& place) {
            return place.goneNumber == 0;
        };
        QCOMPARE(std::ranges::count_if(parsed.book.places, isHere), std::ranges::count_if(book.places, isHere));
    }

    void wrongText_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<int>("places");
        QTest::addColumn<bool>("isUnknown");
        const QByteArray good = withPlace(R"("b":{"monitor":0,"column":1,"row":3})");
        QTest::newRow("empty") << QByteArray() << 0 << false;
        QTest::newRow("cut") << good.first(good.size() / 2) << 0 << false;
        QTest::newRow("no JSON") << QByteArray("\x00\xff\x7f garbage", 11) << 0 << false;
        QTest::newRow("a list") << QByteArray("[1,2]") << 0 << false;
        QTest::newRow("no version") << QByteArray(R"({"monitors":[],"places":{}})") << 0 << false;
        QTest::newRow("version 0") << QByteArray(R"({"version":0,"monitors":[],"places":{}})") << 0 << false;
        QTest::newRow("version 2") << QByteArray(R"({"version":2,"monitors":[],"places":{}})") << 0 << true;
        QTest::newRow("a text as version") << QByteArray(R"({"version":"1","monitors":[],"places":{}})") << 0 << true;
        QTest::newRow("deep") << QByteArray(100000, '[') << 0 << false;
        QTest::newRow("places is a list") << QByteArray(R"({"version":1,"monitors":[],"places":[]})") << 0 << false;
        for (const char* const place :
             {R"("b":7)", R"("b":{})", R"("b":{"monitor":1,"column":1,"row":1})",
              R"("b":{"monitor":-1,"column":1,"row":1})", R"("b":{"monitor":0.5,"column":1,"row":1})",
              R"("b":{"monitor":0,"column":1e300,"row":1})", R"("b":{"monitor":0,"column":1e999,"row":1})",
              R"("b":{"monitor":0,"column":-1,"row":1})", R"("b":{"monitor":0,"column":"1","row":1})",
              R"("b":{"monitor":0,"column":1,"row":1,"gone":-4})", R"("b":{"monitor":0,"column":1,"row":1,"gone":"x"})",
              R"("a%2Fb":{"monitor":0,"column":1,"row":1})", R"("%zz":{"monitor":0,"column":1,"row":1})",
              R"("%00":{"monitor":0,"column":1,"row":1})", R"("":{"monitor":0,"column":1,"row":1})"}) {
            QTest::newRow(place) << withPlace(place)
                                 << (qstrcmp(place, R"("b":{"monitor":0,"column":1e999,"row":1})") ? 1 : -1) << false;
        }
    }

    void wrongText()
    {
        QFETCH(const QByteArray, text);
        QFETCH(const int, places);
        QFETCH(const bool, isUnknown);
        const ParsedPlaces parsed = parsePlaces(text);
        QVERIFY(!parsed.problem.isEmpty());
        QCOMPARE(parsed.isUnknown, isUnknown);
        QVERIFY(!parsed.book.places.contains("b"));
        if (places >= 0) { // the parser of Qt decides on 1e999
            QCOMPARE(parsed.book.places.size(), places);
            const QByteArray start = withPlace("").first(60);
            const bool isWhole = text.startsWith(start) && text.endsWith("}}");
            QCOMPARE(parsed.isDamaged, isWhole);
            QCOMPARE(parsed.isBroken, !isWhole && !isUnknown && !text.isEmpty());
        }
    }

    void eachCutTextIsSafe()
    {
        const QByteArray text = placesToText(sample());
        for (qsizetype size = 0; size < text.size(); ++size) {
            QVERIFY(!parsePlaces(text.first(size)).problem.isEmpty());
        }
    }

    void numbersOfFilesThatWentAway()
    {
        const auto numberFrom = [](const QByteArray& number) {
            const ParsedPlaces parsed =
                parsePlaces(withPlace(R"("b":{"monitor":0,"column":1,"row":1,"gone":)" + number + "}"));
            return parsed.book.places.value("b", {0, {}, -1}).goneNumber;
        };
        QCOMPARE(numberFrom("7"), 7);
        QCOMPARE(numberFrom(QByteArray::number(kMaxGoneNumber)), kMaxGoneNumber);
        for (const char* const invalid : {"1000000000001", "9223372036854775807", "1e300", "1.5", "-1", "\"7\""}) {
            QCOMPARE(numberFrom(invalid), -1);
        }
    }

    /// The size limit of the file drops places of files that are gone first,
    /// and of them the ones that went away first.
    void theSizeLimit()
    {
        PlaceBook book{{{QStringLiteral("A"), QStringLiteral("x"), false}}, {}};
        for (int i = 0; i < kMaxSavedPlaces - 1; ++i) {
            book.places.insert("z" + QByteArray::number(i), {0, {1, 1}, 0});
        }
        book.places.insert("a", {0, {1, 1}, 1});
        book.places.insert("b", {0, {1, 1}, 2});
        const PlaceBook read = parsePlaces(placesToText(book)).book;
        QCOMPARE(read.places.size(), kMaxSavedPlaces);
        QVERIFY(!read.places.contains("a"));
        QVERIFY(read.places.contains("b"));
    }

    void files()
    {
        const TestHome home;
        const QString path = home.path(QStringLiteral("new/folder/places.json"));
        const auto missing = readPlaceFile(path);
        QVERIFY(missing && missing->isNull());
        QVERIFY(writePlaceFile(path, "text"));
        QCOMPARE(QFileInfo(path).permissions() & QFileDevice::Permissions(0x0077), QFileDevice::Permissions());
        QCOMPARE(readPlaceFile(path).value(), QByteArray("text"));

        // The rights of an old file do not stay.
        QVERIFY(QFile::setPermissions(path, QFileDevice::Permissions(0x6644)));
        QVERIFY(writePlaceFile(path, ""));
        QCOMPARE(QFileInfo(path).permissions() & QFileDevice::Permissions(0x0077), QFileDevice::Permissions());
        const auto empty = readPlaceFile(path);
        QVERIFY(empty && empty->isEmpty() && !empty->isNull());

        QVERIFY(!readPlaceFile(home.path(QStringLiteral("new"))));
        QVERIFY(!readPlaceFile(path + QStringLiteral("/below")));
        const QString link = home.path(QStringLiteral("link"));
        QVERIFY(QFile::link(home.path(QStringLiteral("nothing")), link));
        QVERIFY(!readPlaceFile(link));
        QVERIFY(!writePlaceFile(home.path(QStringLiteral("new")), "text"));
        QVERIFY(!writePlaceFile(path + QStringLiteral("/below"), "text"));

        QFile large(path);
        QVERIFY(large.open(QIODevice::WriteOnly) && large.resize(kMaxPlaceFileBytes + 1));
        large.close();
        QVERIFY(!readPlaceFile(path));
    }
};

QTEST_GUILESS_MAIN(TestPlaceFile)
#include "test_placefile.moc"
