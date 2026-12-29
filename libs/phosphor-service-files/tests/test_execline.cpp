// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// The command line of an app link, by the rules of the Desktop Entry
// Specification. No test here starts a program.

#include "approvalkey.h"
#include "desktopfile.h"

#include <PhosphorDesktopLaunch/ExecLine.h>

#include <QRandomGenerator>
#include <QCryptographicHash>
#include <QTest>

using namespace PhosphorServiceFiles;
using namespace PhosphorDesktopLaunch;

namespace {

/// Writes one argument with quotes, and then with the escapes of a value.
QByteArray quoted(const QString& argument)
{
    QString text(u'"');
    for (const QChar c : argument) {
        if (QStringView(u"\"`$\\").contains(c)) {
            text.append(u'\\');
        } else if (c == u'%') {
            text.append(u'%');
        }
        text.append(c);
    }
    text.append(u'"');
    return text.toUtf8().replace('\\', "\\\\").replace('\n', "\\n").replace('\t', "\\t").replace('\r', "\\r");
}

const ExecFields kFields{.name = QStringLiteral("My \"best\" app; $HOME %f"),
                         .icon = QStringLiteral("an icon"),
                         .location = QStringLiteral("/a b/$(x)/%u.desktop"),
                         .documents = {}};

/// A list of texts. A plain literal is ASCII or UTF-8.
QString text(const char* value)
{
    return QString::fromUtf8(value);
}
QString text(const QString& value)
{
    return value;
}
template<typename... Values>
QStringList list(const Values&... values)
{
    return {text(values)...};
}

} // namespace

class ExecLineTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void validLines_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::addColumn<QStringList>("arguments");
        const auto row = [](const char* name, const QByteArray& line, const QStringList& arguments) {
            QTest::newRow(name) << line << arguments;
        };
        row("plain", "app --one -2 a=b,c:d@e+f/g.h[i]{j}^k!", list("app", "--one", "-2", "a=b,c:d@e+f/g.h[i]{j}^k!"));
        row("many spaces", "app   a  ", list("app", "a"));
        row("escaped space divides", "app\\sa", list("app", "a"));
        row("absolute path", "/opt/app a", list("/opt/app", "a"));
        row("quotes", "\"my app\" \"a b\" \"\"", list("my app", "a b", ""));
        row("reserved characters in quotes", "app \"; && | > < * ? ~ # ( ) '\"",
            list("app", "; && | > < * ? ~ # ( ) '"));
        row("escapes in quotes", "app \"\\\\\"\\\\`\\\\$HOME\\\\\\\\\"", list("app", "\"`$HOME\\"));
        // The general rule leaves an escape that it does not know.
        row("escapes with one backslash", "app \"\\\"\\$HOME\"", list("app", "\"$HOME"));
        row("line breaks in quotes", "app \"a\\nb\\tc\"", list("app", "a\nb\tc"));
        row("byte order mark",
            "\xEF\xBB\xBF"
            "app",
            list("app"));
        row("percent", "app 100%% \"50%%\"", list("app", "100%", "50%"));
        row("name", "app %c --name=%c", list("app", kFields.name, QStringLiteral("--name=") + kFields.name));
        row("icon", "app %i x", list("app", "--icon", "an icon", "x"));
        row("location", "app %k", list("app", kFields.location));
        row("no documents", "app %U --file=%f", QStringList());
        row("one code for documents alone", "app %F x", list("app", "x"));
        row("file in an argument", "app --file=%f", list("app", "--file="));
        row("deprecated codes", "app %d %D %n %N %v %m x%my", list("app", "xy"));
        row("other letters",
            "app gr\xC3\xB6\xC3\x9F"
            "e",
            list("app", QStringLiteral("gr\u00F6\u00DFe")));
        row("no-break space is no space",
            "app a\xC2\xA0"
            "b",
            list("app", QStringLiteral("a\u00A0b")));
    }

    void validLines()
    {
        QFETCH(QByteArray, line);
        QFETCH(QStringList, arguments);
        const auto commands = parseExec(line, kFields);
        if (arguments.isEmpty()) {
            QVERIFY(!commands); // two codes for documents
            return;
        }
        QVERIFY2(commands, commands ? "" : qPrintable(commands.error()));
        QCOMPARE(commands->size(), 1);
        QCOMPARE(commands->constFirst(), arguments);
    }

    void invalidLines_data()
    {
        QTest::addColumn<QByteArray>("line");
        const auto row = [](const char* name, const QByteArray& line) {
            QTest::newRow(name) << line;
        };
        row("empty", "");
        row("spaces", "  ");
        row("empty program", "\"\" a");
        row("variable", "app $HOME");
        row("command substitution", "app `cmd`");
        row("command substitution with $", "app $(cmd)");
        row("semicolon", "app a;b");
        row("and", "app && b");
        row("pipe", "app | b");
        row("output", "app > b");
        row("input", "app < b");
        row("star", "app *");
        row("question mark", "app ?");
        row("home", "app ~/b");
        row("comment", "app #b");
        row("single quotes", "app 'b'");
        row("backslash", "app a\\\\b");
        row("escaped space for a shell", "app a\\ b");
        row("line break", "app a\\nb");
        row("tab", "app\\ta");
        row("raw tab", "app\ta");
        row("open quote", "app \"a");
        row("text behind quotes", "app \"a\"b");
        row("quote in a word", "app a\"b\"");
        row("variable in quotes", "app \"$HOME\"");
        row("backtick in quotes", "app \"`cmd`\"");
        row("needless escape in quotes", "app \"a\\\\b\"");
        row("backslash before the last quote", "app \"a\\\\\"");
        row("field code in quotes", "app \"%f\"");
        row("name in quotes", "app \"%c\"");
        row("unknown code", "app %x");
        row("percent at the end", "app a%");
        row("percent and a space", "app % a");
        row("two codes for documents", "app %f %U");
        row("%F in an argument", "app --files=%F");
        row("%U in an argument", "app a%U");
        row("%i in an argument", "app --%i");
        row("program from the name", "%c a");
        row("program from a document", "%f app");
        row("program behind a deprecated code", "%m app");
        row("variable for the program", "A=b app");
        row("relative program", "./app");
        row("relative program in a folder", "bin/app");
        row("NUL", QByteArray("app a\0b", 7));
        row("bytes that are not UTF-8", "app caf\xE9");
        row("too long", "app " + QByteArray(kMaxValueBytes, 'x'));
    }

    void invalidLines()
    {
        QFETCH(QByteArray, line);
        const auto commands = parseExec(line, kFields);
        QVERIFY2(!commands, commands ? qPrintable(commandText(commands->constFirst())) : "");
        QVERIFY(!commands.error().isEmpty());
    }

    /// The reason for a link that Wine made, which users have on the desktop.
    void linkOfWine()
    {
        const auto commands = parseExec("env WINEPREFIX=\"/home/a/.wine\" wine C:\\\\\\\\a.lnk", kFields);
        QVERIFY(!commands);
        QVERIFY2(commands.error().contains(QLatin1String("Wine")), qPrintable(commands.error()));
    }

    /// The launcher and the links of the desktop start the same words.
    void bothReadersGiveTheSameWords()
    {
        QRandomGenerator random(287);
        const QByteArrayList parts{"a",  "b",  " ", "\"", "\\\\", "\\\\\\\\", "\\s", "\\n", "\\;", "%c", "%k", "%i",
                                   "%f", "%%", "%", "%z", "$",    "'",        ";",   "(",   "~",   "\t", "="};
        int faulty = 0;
        for (int round = 0; round < 20000; ++round) {
            QByteArray line = "app";
            const int length = random.bounded(12);
            for (int i = 0; i < length; ++i) {
                line += parts[random.bounded(int(parts.size()))];
            }
            const auto ofFile = readExecValue(line, kFields);
            const auto ofApp = readExec(execLine(line), kFields);
            QVERIFY2(ofApp, line.constData());
            if (!ofFile) {
                QVERIFY2(ofApp->arguments.constFirst().contains(u'='), line.constData());
                continue;
            }
            QCOMPARE(ofFile->arguments, ofApp->arguments);
            QCOMPARE(ofFile->fault, ofApp->fault);
            const auto strict = parseExec(line, kFields);
            QCOMPARE(ofFile->fault.isEmpty(), strict.has_value());
            if (strict) {
                QCOMPARE(ofFile->arguments, strict->constFirst());
            }
            faulty += ofFile->fault.isEmpty() ? 0 : 1;
        }
        QVERIFY(faulty > 1000 && faulty < 19000);
    }

    void refusedByBothReadings_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("blanks") << QByteArray(" \t ");
        QTest::newRow("empty program") << QByteArray("\"\" a;");
        QTest::newRow("only a code") << QByteArray("\"%c\"");
        QTest::newRow("NUL") << QByteArray("app ;a\0b", 8);
        QTest::newRow("too long") << QByteArray("app ;" + QByteArray(kMaxValueBytes, 'x'));
        QTest::newRow("bytes that are not UTF-8") << QByteArray("app ;\xE9");
        QTest::newRow("relative program") << QByteArray("./app ;");
        QTest::newRow("variable for the program") << QByteArray("A=\"b c\" app");
    }

    void refusedByBothReadings()
    {
        QFETCH(QByteArray, line);
        const auto command = readExecValue(line, kFields);
        QVERIFY2(!command, command ? qPrintable(commandText(command->arguments)) : "");
        QVERIFY(!command.error().isEmpty());
    }

    void onlyPlainValues()
    {
        ExecFields fields{.name = QStringLiteral("A;b"),
                          .icon = QStringLiteral("a b"),
                          .location = QStringLiteral("/a.desktop"),
                          .documents = {},
                          .hasOnlyPlainValues = true};
        for (const char* line : {"app %c --n=%c %i %k", "app %c \"--n=\"%c %i %k"}) {
            const auto command = readExecValue(line, fields);
            QVERIFY(command);
            QCOMPARE(command->arguments, (list("app", "--n=", "/a.desktop")));
        }
        fields.icon = QStringLiteral("a-b");
        QCOMPARE(readExecValue("app %i", fields)->arguments, (list("app", "--icon", "a-b")));
    }

    void longLine()
    {
        const QByteArray line = "app " + QByteArray(kMaxValueBytes - 4, 'x');
        const auto commands = parseExec(line, {});
        QVERIFY(commands);
        QCOMPARE(commands->constFirst()[1].size(), kMaxValueBytes - 4);
    }

    void longValuesOfTheFieldCodes()
    {
        const QString half(kMaxFieldCharacters / 2, u'x');
        const ExecFields fields{.name = half, .icon = half, .location = half, .documents = {}};
        for (const char* line : {"app %c%c", "app %c %k", "app %i %k"}) {
            QVERIFY(parseExec(line, fields));
            QVERIFY(!parseExec(QByteArray(line).append(" x%c"), fields));
            QVERIFY(!parseExec(QByteArray(line).append(" x%k"), fields));
            QVERIFY(!parseExec(QByteArray(line).append(" %i"), fields));
        }
    }

    void valueWithNulIsRefused()
    {
        ExecFields fields;
        fields.name = QStringLiteral("a") + QChar(u'\0') + QStringLiteral("b");
        QVERIFY(parseExec("app x", fields));
        QVERIFY(!parseExec("app %c", fields));
    }

    void noIconGivesNoArgument()
    {
        const auto commands = parseExec("app %i %c", {});
        QVERIFY(commands);
        QCOMPARE(commands->constFirst(), (list("app", "")));
    }

    void documents()
    {
        const QString file = QStringLiteral("/a b/%c;$(x).txt");
        const QString other = QStringLiteral("/c");
        const QString url = QStringLiteral("https://example.org/?a=%20");
        ExecFields fields;
        fields.name = QStringLiteral("name");
        fields.documents = {file, other};
        using Commands = QList<QStringList>;
        QCOMPARE(parseExec("app %F x", fields).value(), Commands{list("app", file, other, "x")});
        QCOMPARE(parseExec("app %U", fields).value(), (Commands{list("app", file, other)}));
        QCOMPARE(
            parseExec("app --open=%f", fields).value(),
            (Commands{list("app", QStringLiteral("--open=") + file), list("app", QStringLiteral("--open=") + other)}));
        QCOMPARE(parseExec("app %u", fields).value(), (Commands{list("app", file), list("app", other)}));
        QCOMPARE(parseExec("app x", fields).value(), (Commands{list("app", "x")}));

        fields.documents = {url};
        QCOMPARE(parseExec("app %u", fields).value(), (Commands{list("app", url)}));
        QCOMPARE(parseExec("app %U", fields).value(), (Commands{list("app", url)}));
        QVERIFY(!parseExec("app %f", fields));
        QVERIFY(!parseExec("app %F", fields));
    }

    /// A line that breaks the rules opens documents too, but only as arguments
    /// of their own.
    void documentsOfFaultyLines_data()
    {
        QTest::addColumn<QByteArray>("line");
        QTest::addColumn<QStringList>("command");
        const QString file = QStringLiteral("/a b/%c;$(x).txt");
        QTest::newRow("Wine") << QByteArray(R"(env WINEPREFIX="/home/a/.wine" wine start /ProgIDOpen a.b %f)")
                              << list("env", "WINEPREFIX=/home/a/.wine", "wine", "start", "/ProgIDOpen", "a.b", file);
        QTest::newRow("code in quotes") << QByteArray(R"(app "%F" x)") << list("app", file, "x");
        QTest::newRow("quote inside a word") << QByteArray(R"(app --a="b c" %u)") << list("app", "--a=b c", file);
        QTest::newRow("script") << QByteArray(R"(sh -c "app '%f'")") << QStringList();
        QTest::newRow("part of a word") << QByteArray(R"(app --a="b c" --file=%f)") << QStringList();
        QTest::newRow("program") << QByteArray(R"("%f" --a="b c")") << QStringList();
        QTest::newRow("program is the name") << QByteArray("%c %f app odd") << QStringList();
        QTest::newRow("program has the icon") << QByteArray(R"(%i --a="b c" %f)") << QStringList();
        QTest::newRow("code without a meaning in the program") << QByteArray(R"(app%d --a="b c" %f)") << QStringList();
        QTest::newRow("program with a percent sign")
            << QByteArray(R"(app%% --a="b c" %f)") << list("app%", "--a=b c", file);
        QTest::newRow("two codes") << QByteArray(R"(app --a="b c" %f %F)") << QStringList();
        QTest::newRow("no code") << QByteArray(R"(app --a="b c")") << QStringList();
        QTest::newRow("valid, with no code") << QByteArray("app") << QStringList();
        QTest::newRow("no program") << QByteArray(R"("" --a="b c" %f)") << QStringList();
        QTest::newRow("relative program") << QByteArray(R"(bin/app --a="b c" %f)") << QStringList();
    }

    void documentsOfFaultyLines()
    {
        QFETCH(const QByteArray, line);
        QFETCH(const QStringList, command);
        const QString file = QStringLiteral("/a b/%c;$(x).txt");
        const auto commands = readExecDocuments(
            line, {.name = QStringLiteral("odd name"), .icon = {}, .location = {}, .documents = {file}});
        if (command.isEmpty()) {
            QVERIFY(!commands);
            QVERIFY(!commands.error().isEmpty());
        } else {
            QVERIFY2(commands, qPrintable(commands.error_or(QString())));
            QCOMPARE(*commands, QList<QStringList>{command});
        }
    }

    void documentsOfEachStart()
    {
        const auto read = [](const QByteArray& line, const QStringList& documents) {
            return readExecDocuments(line, {.name = {}, .icon = {}, .location = {}, .documents = documents});
        };
        const QStringList two = list("/a", "/b");
        using Commands = QList<QStringList>;
        for (const char* rest : {"", " \"--c=d\"e"}) { // valid, and one that breaks the rules
            const QStringList end = *rest ? list("--c=de") : QStringList();
            const auto lineOf = [rest](const char* code) {
                return QByteArray(QByteArray("app ") + code + rest);
            };
            QCOMPARE(read(lineOf("%f"), two).value(), (Commands{list("app", "/a") + end, list("app", "/b") + end}));
            QCOMPARE(read(lineOf("%u"), two).value(), (Commands{list("app", "/a") + end, list("app", "/b") + end}));
            QCOMPARE(read(lineOf("%F"), two).value(), (Commands{list("app", "/a", "/b") + end}));
            QCOMPARE(read(lineOf("%U"), two).value(), (Commands{list("app", "/a", "/b") + end}));
            QVERIFY(!read(lineOf("%F"), list("/a", "https://example.org")));
            QVERIFY(!read(lineOf("%f"), {}));
            QCOMPARE(execDocuments(lineOf("%f")).value(), ExecDocuments::Paths);
            QCOMPARE(execDocuments(lineOf("%F")).value(), ExecDocuments::Paths);
            QCOMPARE(execDocuments(lineOf("%u")).value(), ExecDocuments::Urls);
            QCOMPARE(execDocuments(lineOf("%U")).value(), ExecDocuments::Urls);
            QCOMPARE(execDocuments(lineOf("%%f")).value(), ExecDocuments::None);
        }
        QVERIFY(!execDocuments("sh -c \"app '%f'\""));
    }

    void randomArgumentsComeBack()
    {
        QRandomGenerator random(20261228);
        const QString letters = QStringLiteral("ab \"'\\`$%;&|<>*?#()~=\n\t\r/-\u00E9\u4E2D\u202E");
        for (int round = 0; round < 5000; ++round) {
            QStringList arguments{QStringLiteral("app")};
            QByteArray line = "app";
            const int count = random.bounded(6);
            for (int i = 0; i < count; ++i) {
                QString argument;
                const int length = random.bounded(12);
                for (int c = 0; c < length; ++c) {
                    argument.append(letters[random.bounded(int(letters.size()))]);
                }
                arguments.append(argument);
                line += QByteArray(1 + random.bounded(2), ' ') + quoted(argument);
            }
            const auto commands = parseExec(line, kFields);
            QVERIFY2(commands, line.constData());
            QCOMPARE(commands->constFirst(), arguments);
        }
    }

    void randomLinesDoNotCrash()
    {
        QRandomGenerator random(7);
        const QByteArray letters("a \"\\%fFuUick$n\xE9\0", 17);
        for (int round = 0; round < 20000; ++round) {
            QByteArray line;
            const int length = random.bounded(20);
            for (int c = 0; c < length; ++c) {
                line.append(letters[random.bounded(int(letters.size()))]);
            }
            if (const auto commands = parseExec(line, kFields)) {
                QVERIFY(!commands->constFirst().constFirst().isEmpty());
            }
        }
    }

    void textShowsEachArgument()
    {
        QCOMPARE(commandText(list("app", "a", "b")), QStringLiteral("app a b"));
        QCOMPARE(commandText(list("app", "a b")), QStringLiteral("app \"a b\""));
        QCOMPARE(commandText(list("app", "", "a\" \"b")), QStringLiteral("app \"\" \"a\\\" \\\"b\""));
        QCOMPARE(commandText(list("app", "\\")), QStringLiteral("app \"\\\\\""));
        QCOMPARE(commandText(list("app", QStringLiteral("a\u00A0b"))), QStringLiteral("app \"a\\u{A0}b\""));
        // Safe to show.
        QCOMPARE(commandText(list("app", QStringLiteral("a\nb\u202Ec"))), QStringLiteral("app \"a\\u{A}b\\u{202E}c\""));
        // The same characters in the file look different.
        QCOMPARE(commandText(list("app", "a\\u{A}b")), QStringLiteral("app \"a\\\\u{A}b\""));
        // A mark stays on its letter, and nowhere else.
        QCOMPARE(commandText(list("app", QStringLiteral("e\u0301"))), QStringLiteral("app \"e\u0301\""));
        QCOMPARE(commandText(list("app", QStringLiteral("\u0301"), QStringLiteral("a \u0338"))),
                 QStringLiteral("app \"\\u{301}\" \"a \\u{338}\""));
        // It would stand on the end of the escape.
        QCOMPARE(commandText(list("app", QStringLiteral("a\u200B\u0301b"))),
                 QStringLiteral("app \"a\\u{200B}\\u{301}b\""));
        const QString letters = QStringLiteral("gr\u00F6\u00DFe \u65E5\u672C \U0001F600");
        QCOMPARE(commandText(list("app", letters)), QString(QLatin1String("app \"") + letters + u'"'));
    }

    /// Languages use up to four marks on one letter. A higher stack can cover
    /// the lines above.
    void textEndsAHighStackOfMarks()
    {
        // Vietnamese, Hebrew with cantillation, Thai and Tibetan.
        const QStringList names = {
            QStringLiteral("Tie\u0302\u0301ng Vie\u0323\u0302t"),
            QStringLiteral("\u05E9\u05BC\u05C1\u05B8\u0596\u05DC\u05D5\u05B9\u05DD"),
            QStringLiteral("\u0E17\u0E35\u0E48\u0E19\u0E35\u0E49"),
            QStringLiteral("\u0F56\u0F66\u0F92\u0FB2\u0F74\u0F56\u0F66"),
        };
        for (const QString& name : names) {
            QCOMPARE(commandText({name}), QString(u'"' + name + u'"'));
        }
        const QString mark = QStringLiteral("\u0301");
        const QString escape = QStringLiteral("\\u{301}");
        QCOMPARE(commandText({QString(u'e' + mark.repeated(4) + u'e' + mark.repeated(4))}),
                 QString(QLatin1String("\"e") + mark.repeated(4) + u'e' + mark.repeated(4) + u'"'));
        QCOMPARE(commandText({QString(u'e' + mark.repeated(7) + u'e' + mark)}),
                 QString(QLatin1String("\"e") + mark.repeated(4) + escape.repeated(3) + u'e' + mark + u'"'));
    }

    /// The next lines of the command would be below the letters.
    void textEndsLettersThatJoinBelow()
    {
        const QString letter = QStringLiteral("\u1780");
        const QString below = QStringLiteral("\u17D2\u1780");
        const QString same = letter + below.repeated(2);
        QCOMPARE(commandText({same}), QString(u'"' + same + u'"'));
        QCOMPARE(commandText({QString(letter + below.repeated(5))}),
                 QString(u'"' + same + QLatin1String("\\u{17D2}") + same + u'"'));
        // One character can have two marks.
        const QString two = QStringLiteral("\u0344");
        QCOMPARE(commandText({QString(u'e' + two.repeated(3))}),
                 QString(QLatin1String("\"e") + two.repeated(2) + QLatin1String("\\u{344}\"")));
        // Each argument starts again.
        QCOMPARE(commandText({same, same}), QString(u'"' + same + QLatin1String("\" \"") + same + u'"'));
    }

    void textShowsWhatIsInvisible_data()
    {
        QTest::addColumn<uint>("character");
        for (const uint c : {0x01u, 0x7Fu, 0x85u, 0xA0u, 0xADu, 0x34Fu, 0x61Cu, 0x115Fu, 0x1160u, 0x17B4u, 0x180Bu,
                             0x180Eu, 0x180Fu, 0x2003u, 0x200Bu, 0x200Cu, 0x200Du, 0x200Fu, 0x2028u, 0x2029u, 0x202Eu,
                             0x2060u, 0x2065u, 0x2800u, 0x3000u, 0x3164u, 0xE000u, 0xFE0Fu, 0xFEFFu, 0xFFA0u, 0xFFF0u,
                             0xFFF9u, 0xFFFCu, 0xFFFFu, 0x1BCA0u, 0x1D159u, 0x1D173u, 0xE0001u, 0xE0069u, 0xE0100u,
                             0xE0FFFu, 0xF0000u, 0x11D45u, 0x11D97u, 0x13441u, 0x13442u,
                             // The text after these goes back over them.
                             0x1BC00u, 0x1BC9Fu, 0x1EC71u, 0x1ECB4u}) {
            QTest::addRow("U+%04X", c) << c;
        }
    }

    void textShowsWhatIsInvisible()
    {
        QFETCH(uint, character);
        QString text; // QString::fromUcs4() would drop a byte order mark
        text.append(QChar::fromUcs4(character));
        const QString shown = QStringLiteral("app \"%1\\u{%2}b\"");
        const QString number = QString::number(character, 16).toUpper();
        QCOMPARE(commandText({QStringLiteral("app"), QString(u'a' + text + u'b')}),
                 shown.arg(QStringLiteral("a"), number));
        QCOMPARE(commandText({QStringLiteral("app"), QString(text + u'b')}), shown.arg(QString(), number));
    }

    void keyOfAnApproval()
    {
        const auto key = [](const QByteArray& content, const QString& location, const QString& name) {
            auto app = parseAppFile(content, {});
            if (!app) {
                return QByteArray();
            }
            app->name = name;
            return approvalKey(content, *app, location);
        };
        const QString a = QStringLiteral("a");
        const QString ab = QStringLiteral("ab");
        const QByteArray start = "[Desktop Entry]\nType=Application\nName=x\n";
        const QByteArray plain = start + "Exec=app\n";
        QCOMPARE(key(plain, a, a), QCryptographicHash::hash(plain, QCryptographicHash::Sha256));
        QCOMPARE(key(plain, ab, ab), key(plain, a, a));
        for (const char* more : {"Exec=app %k\n", "Exec=app %c\n", "Exec=app --x=%k\n",
                                 "Exec=app\nActions=n;\n[Desktop Action n]\nName=n\nExec=app %k\n",
                                 "Exec=app\nActions=n;\n[Desktop Action n]\nName[xx]=n\nExec=app %c\n"}) {
            const QByteArray content = start + more;
            const QByteArray first = key(content, a, a);
            QCOMPARE(first, key(content, a, a));
            QVERIFY(first != QCryptographicHash::hash(content, QCryptographicHash::Sha256));
            QVERIFY(first != key(content, ab, a));
            QVERIFY(first != key(content, a, ab));
            // The border between the two values counts.
            QVERIFY(key(content, ab, a) != key(content, a, QStringLiteral("ba")));
            QVERIFY(key(content, ab, {}) != key(content, a, QStringLiteral("b")));
            QVERIFY(key(content, ab, {}) != key(content, {}, ab));
        }
    }

    // --- The file ---

    void appFile()
    {
        const auto file = parseAppFile(
            "# comment\n[Desktop Entry]\nType=Application\nName=App\nName[de]=Anwendung\n"
            "Icon=icon\nExec=app\\\\x \nTryExec=try\nPath=/p\\sq\nTerminal=true\n"
            "DBusActivatable=true\nActions=new;none;no-name;new;bad id;french;\n"
            "[Desktop Action other]\nName=Other\nExec=other\n"
            "[Desktop Action new]\nName=New\nName[de]=Neu\nIcon=plus\nExec=app --new\n"
            "[Desktop Action no-name]\nExec=app\n"
            "[Desktop Action french]\nName[fr]=Autre\nExec=app --french\n"
            "[Desktop Action new]\nName=Second\nExec=second\n"
            "[Desktop Entry]\nExec=second\n",
            {"de"});
        QVERIFY(file);
        QCOMPARE(file->name, QStringLiteral("Anwendung"));
        QCOMPARE(file->icon, QStringLiteral("icon"));
        QCOMPARE(file->exec, QByteArray("app\\\\x"));
        QCOMPARE(file->tryExec, QByteArray("try"));
        QCOMPARE(file->path, QByteArray("/p\\sq"));
        QVERIFY(file->isInTerminal);
        QVERIFY(file->isDBusActivatable);
        QCOMPARE(file->actions.size(), 2);
        // No name in this language.
        QCOMPARE(file->actions[1].name, QStringLiteral("french"));
        QCOMPARE(file->actions[1].exec, QByteArray("app --french"));
        QCOMPARE(file->actions[0].id, QStringLiteral("new"));
        QCOMPARE(file->actions[0].name, QStringLiteral("Neu"));
        QCOMPARE(file->actions[0].icon, QStringLiteral("plus"));
        QCOMPARE(file->actions[0].exec, QByteArray("app --new"));
    }

    void otherFiles()
    {
        QCOMPARE(parseAppFile("", {}).error(), DesktopFileError::NoEntryGroup);
        QCOMPARE(parseAppFile("Exec=a\n[Desktop Entry]\nType=Application\n", {}).error(),
                 DesktopFileError::NoEntryGroup);
        QCOMPARE(parseAppFile("[Desktop Action a]\nType=Application\n", {}).error(), DesktopFileError::NoEntryGroup);
        QCOMPARE(parseAppFile("[Desktop Entry]\nType=Link\nURL=a:b\n", {}).error(), DesktopFileError::OtherType);
        QCOMPARE(parseAppFile("[Desktop Entry]\nExec=a\n", {}).error(), DesktopFileError::OtherType);
    }

    void manyActions()
    {
        QByteArray list;
        QByteArray groups;
        for (int i = 0; i < 1000; ++i) {
            const QByteArray id = "a" + QByteArray::number(i);
            list += id + ';';
            groups += "[Desktop Action " + id + "]\nName=x\nExec=app\n";
        }
        const auto file =
            parseAppFile(QByteArray("[Desktop Entry]\nType=Application\nActions=" + list + '\n' + groups), {});
        QVERIFY(file);
        QCOMPARE(file->actions.size(), kMaxAppActions);
    }
};

QTEST_GUILESS_MAIN(ExecLineTest)

#include "test_execline.moc"
