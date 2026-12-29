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
            << stack(4) + QChar(0xFFF0) + stack(4).mid(1) << stack(4) + QChar(0xFFF0) + QString(4, QChar(0xFFFD));
        const QString rare = QStringLiteral("\U0001E944"); // a mark with two units
        QTest::newRow("too many rare marks")
            << u'e' + rare.repeated(5) << u'e' + rare.repeated(4) + QString(2, QChar(0xFFFD));
        for (const char16_t c : {0x0001, 0x001F, 0x007F, 0x0085, 0x009F, 0x061C, 0x200E, 0x200F, 0x2028, 0x2029,
                                 0x202A, 0x202B, 0x202C, 0x202D, 0x202E, 0x2066, 0x2067, 0x2068, 0x2069, 0x00AD,
                                 0x034F, 0x115F, 0x1160, 0x180E, 0x200B, 0x2060, 0x206F, 0x3164, 0xFEFF, 0xFFA0}) {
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
