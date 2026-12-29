// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileName.h>

#include <QTest>

#include <optional>

using namespace PhosphorServiceFiles;

class FileNameTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void displayTextHasNoUnsafeCharacter_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("shown");
        const auto same = [](const char* tag, const QString& text) {
            QTest::newRow(tag) << text << text;
        };
        same("empty", QString());
        same("plain", QStringLiteral("photo 1.png"));
        same("other scripts", QStringLiteral("\u05E9\u05DC\u05D5\u05DD \u65E5\u672C\u8A9E.txt"));
        same("emoji with a joiner", QStringLiteral("\U0001F468\u200D\U0001F469.txt"));
        QTest::newRow("override") << QStringLiteral("evil\u202Egnp.exe") << QStringLiteral("evil\uFFFDgnp.exe");
        QTest::newRow("line breaks") << QStringLiteral("a\nb\rc\td") << QStringLiteral("a\uFFFDb\uFFFDc\uFFFDd");
        // A high stack of marks covers the lines above it.
        const auto stack = [](qsizetype marks) -> QString {
            return u'e' + QString(marks, QChar(0x0301));
        };
        same("marks", stack(4) + stack(4));
        QTest::newRow("too many marks") << stack(60) + stack(1) << stack(4) + QString(56, QChar(0xFFFD)) + stack(1);
        // The marks of Burmese have a width, so they do not stack.
        same("many marks with a width", QStringLiteral("\u101C\u103B\u103E\u1031\u102C\u1037"));
        QTest::newRow("joiners between the marks")
            << stack(4) + QChar(0x200D) + stack(4).mid(1) << stack(4) + QChar(0x200D) + QString(4, QChar(0xFFFD));
        QTest::newRow("unknown characters between the marks")
            << stack(4) + QChar(0x0378) + stack(4).mid(1) << stack(4) + QChar(0x0378) + QString(4, QChar(0xFFFD));
        const QString rare = QStringLiteral("\U0001E944"); // a mark with two units
        QTest::newRow("too many rare marks")
            << u'e' + rare.repeated(5) << u'e' + rare.repeated(4) + QString(2, QChar(0xFFFD));
        // Two marks in one character.
        QTest::newRow("double marks") << u'a' + QString(4, QChar(0x0344))
                                      << u'a' + QString(2, QChar(0x0344)) + QString(2, QChar(0xFFFD));
        QTest::newRow("high double marks")
            << u'a' + QString(4, QChar(0x0FB9)) << u'a' + QString(2, QChar(0x0FB9)) + QString(2, QChar(0xFFFD));
        // A joined letter goes below the one before it, in most scripts.
        const auto joined = [](const QString& letter, const QString& joiner, int count) {
            return QString(letter + QString(joiner + letter).repeated(count));
        };
        const auto cut = [&](const QString& letter, const QString& joiner, int count) {
            return QString(QString(joined(letter, joiner, count) + QChar(0xFFFD)).repeated(3) + letter);
        };
        const QString khmer = QStringLiteral("\u1780");
        const QString coeng = QStringLiteral("\u17D2");
        QTest::newRow("joined letters") << joined(khmer, coeng, 9) << cut(khmer, coeng, 2);
        // This joiner has a width.
        const QString javanese = QStringLiteral("\uA98F");
        const QString pangkon = QStringLiteral("\uA9C0");
        QTest::newRow("joined letters, wide joiner") << joined(javanese, pangkon, 9) << cut(javanese, pangkon, 2);
        const QString hindi = QStringLiteral("\u0915");
        const QString virama = QStringLiteral("\u094D");
        QTest::newRow("joined letters of India") << joined(hindi, virama, 21) << cut(hindi, virama, 6);
        same("honest joined letters",
             QStringLiteral("\u0915\u093E\u0930\u094D\u0924\u094D\u0938\u094D\u0928\u094D\u092F"
                            "\u0941\u0902 \u179F\u17D2\u178F\u17D2\u179A\u17B8"));
        // Each of these ends a syllable, and the next letter is not below it.
        same("Tagalog", QStringLiteral("\u1701\u1703\u1714\u1710\u1714\u1706\u1714\u1707"));
        same("Sundanese", QStringLiteral("\u1B8A\u1BAA").repeated(5));
        same("Ahom", QStringLiteral("\U00011700\U0001172B").repeated(5));
        same("Pali in Thai", QStringLiteral("\u0E01\u0E3A").repeated(5));
        QTest::newRow("characters of a program")
            << QStringLiteral("a\uFFF0b\uFFF8\uFFFC") << QStringLiteral("a\uFFFDb\uFFFD\uFFFD");
        same("Burmese names",
             QStringLiteral("\u1000\u103B\u1031\u102C\u103A\u1007\u1031\u102C\u103A\u1011\u103D\u1031\u1038 "
                            "\u1010\u1031\u102C\u103A\u1010\u1031\u102C\u103A\u1019\u103B\u102C\u1038\u1019"
                            "\u103B\u102C\u1038"));
        same("Burmese with no space", QStringLiteral("\u1010\u1031\u102C\u103A").repeated(8));
        // Khmer has no spaces between the words.
        same("a break between words", QStringLiteral("\u1797\u17B6\u179F\u17B6\u200B\u1781\u17D2\u1798\u17C2\u179A"));
        // The next text goes back over them.
        QTest::newRow("numbers that go back")
            << QStringLiteral("Files\U0001EC71\U0001ECB4") << QStringLiteral("Files") + QString(4, QChar(0xFFFD));
        QTest::newRow("shorthand") << QStringLiteral("a\U0001BC00b\U0001BC9F")
                                   << QStringLiteral("a\uFFFD\uFFFDb\uFFFD\uFFFD");
        // This mark goes below, although its category says that it has a width.
        QTest::newRow("marks with no known width")
            << QStringLiteral("\u1BC0") + QString(20, QChar(0x1BEE))
            << QStringLiteral("\u1BC0") + QString(6, QChar(0x1BEE)) + QString(14, QChar(0xFFFD));
        for (const char16_t c : {0x0001, 0x001F, 0x007F, 0x0085, 0x009F, 0x061C, 0x200E, 0x200F, 0x2028, 0x2029,
                                 0x202A, 0x202B, 0x202C, 0x202D, 0x202E, 0x2066, 0x2067, 0x2068, 0x2069, 0x00AD,
                                 0x034F, 0x115F, 0x1160, 0x180E, 0x2060, 0x206F, 0x3164, 0xFEFF, 0xFFA0}) {
            QTest::addRow("U+%04X", unsigned(c))
                << (QStringLiteral("a") + QChar(c) + u'b') << QStringLiteral("a\uFFFDb");
        }
    }

    void displayTextHasNoUnsafeCharacter()
    {
        QFETCH(QString, text);
        QFETCH(QString, shown);
        QCOMPARE(displayText(text), shown);
    }

    void aTextThatShowsNothing()
    {
        for (const QString& blank : {QString(), QStringLiteral(" \u3000"), QStringLiteral("\u200D\u200B"),
                                     QStringLiteral("\u2800\u00A0\U00013441\U00013442"), QStringLiteral("\uFE0F\u17B4"),
                                     QStringLiteral("\uFFFC")}) {
            QVERIFY2(!hasVisibleText(blank), qPrintable(blank));
        }
        for (const QString& text : {QStringLiteral(" a"), QStringLiteral("."), QStringLiteral("\U0001F600"),
                                    QStringLiteral("\u2801"), QStringLiteral("\uFFFD")}) {
            QVERIFY2(hasVisibleText(text), qPrintable(text));
        }
    }

    void checkFileNameGivesTheReason()
    {
        const auto reason = [](const QString& name) -> std::optional<FileNameError> {
            const auto result = checkFileName(name);
            return result ? std::nullopt : std::optional(result.error());
        };
        QCOMPARE(reason(QStringLiteral("new file.txt")), std::nullopt);
        QCOMPARE(reason(QStringLiteral("...")), std::nullopt);
        QCOMPARE(reason(QStringLiteral(".hidden")), std::nullopt);
        QCOMPARE(reason(QString()), FileNameError::Empty);
        QCOMPARE(reason(QStringLiteral("a/b")), FileNameError::HasSlash);
        QCOMPARE(reason(QStringLiteral("a") + QChar(u'\0') + u'b'), FileNameError::HasNul);
        QCOMPARE(reason(QStringLiteral(".")), FileNameError::IsDotOrDotDot);
        QCOMPARE(reason(QStringLiteral("..")), FileNameError::IsDotOrDotDot);
        QCOMPARE(reason(QStringLiteral("a") + QChar(0xD800)), FileNameError::NotUnicode);
        QCOMPARE(reason(QString(255, u'a')), std::nullopt);
        QCOMPARE(reason(QString(256, u'a')), FileNameError::TooLong);
        // The limit counts bytes: 127 letters of two bytes are 254 bytes.
        QCOMPARE(reason(QString(127, QChar(0xE4))), std::nullopt);
        QCOMPARE(reason(QString(128, QChar(0xE4))), FileNameError::TooLong);
    }
};

QTEST_APPLESS_MAIN(FileNameTest)
#include "test_filename.moc"
