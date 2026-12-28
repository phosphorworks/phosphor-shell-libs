// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "execline.h"

#include "desktopfile.h"
#include "nametext.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace PhosphorServiceFiles {

namespace {

/// The characters that need quotes. A space divides the arguments.
constexpr QStringView kReserved = u"\t\n\"'\\><~|&;$*?#()`";
/// The characters that need a backslash in quotes.
constexpr QStringView kEscaped = u"\"`$\\";
constexpr QStringView kFileCodes = u"fFuU";
constexpr QStringView kDeprecatedCodes = u"dDnNvm";

/// One argument with its quotes resolved, and its field codes not.
struct Word
{
    QString text;
    bool isQuoted = false;
};

std::unexpected<QString> problem(const QString& what)
{
    return std::unexpected<QString>(QLatin1String("The command of the app is not valid: ") + what);
}

std::expected<Word, QString> takeQuotedWord(QStringView& line)
{
    Word word{.text = {}, .isQuoted = true};
    for (qsizetype i = 1; i < line.size(); ++i) {
        const QChar c = line[i];
        if (c == u'"') {
            line = line.sliced(i + 1);
            if (!line.isEmpty() && line[0] != u' ') {
                return problem(QStringLiteral("there is text directly behind a quoted argument"));
            }
            return word;
        }
        if (c == u'\\') {
            if (i + 1 == line.size() || !kEscaped.contains(line[i + 1])) {
                return problem(QStringLiteral("a backslash in quotes escapes a character that needs none"));
            }
            word.text.append(line[++i]);
        } else if (kEscaped.contains(c)) {
            return problem(QStringLiteral("the character %1 in quotes has no backslash").arg(c));
        } else {
            word.text.append(c);
        }
    }
    return problem(QStringLiteral("a quote has no end"));
}

std::expected<Word, QString> takePlainWord(QStringView& line)
{
    qsizetype end = 0;
    for (; end < line.size() && line[end] != u' '; ++end) {
        if (kReserved.contains(line[end])) {
            return problem(QStringLiteral("the character U+%1 is not in quotes")
                               .arg(uint(line[end].unicode()), 4, 16, QLatin1Char('0')));
        }
    }
    const Word word{.text = line.first(end).toString(), .isQuoted = false};
    line = line.sliced(end);
    return word;
}

std::expected<QList<Word>, QString> wordsOf(QStringView line)
{
    QList<Word> words;
    while (!line.isEmpty()) {
        if (line[0] == u' ') {
            line = line.sliced(1);
            continue;
        }
        auto word = line[0] == u'"' ? takeQuotedWord(line) : takePlainWord(line);
        if (!word) {
            return std::unexpected(word.error());
        }
        words.append(std::move(*word));
    }
    return words;
}

/// Puts the values of the field codes into the words, for one start.
class Expansion
{
public:
    /// `document` is the one of this start for `%f` and `%u`, or null.
    Expansion(const ExecFields& fields, const QString* document)
        : m_fields(fields)
        , m_document(document)
    {
    }

    [[nodiscard]] std::expected<QStringList, QString> run(const QList<Word>& words)
    {
        for (const Word& word : words) {
            if (auto done = add(word); !done) {
                return std::unexpected(done.error());
            }
        }
        return std::move(m_arguments);
    }

private:
    [[nodiscard]] std::expected<void, QString> add(const Word& word)
    {
        QString text;
        // A code that is gone leaves no empty argument.
        bool isGone = false;
        for (qsizetype i = 0; i < word.text.size(); ++i) {
            if (word.text[i] != u'%') {
                text.append(word.text[i]);
                continue;
            }
            const QChar code = ++i < word.text.size() ? word.text[i] : QChar();
            if (code == u'%') {
                text.append(code);
                continue;
            }
            if (word.isQuoted) {
                return problem(QStringLiteral("there is a field code in quotes"));
            }
            // The first word is the name of the program. A value of the file
            // must not select it.
            if (m_isFirst) {
                return problem(QStringLiteral("the name of the program has a field code"));
            }
            const bool isAlone = word.text.size() == 2;
            if (code == u'F' || code == u'U' || code == u'i') {
                if (!isAlone) {
                    return problem(QStringLiteral("%%1 is not an argument of its own").arg(code));
                }
                if (code != u'i') {
                    m_arguments += m_fields.documents;
                } else if (!m_fields.icon.isEmpty()) {
                    if (!fits(m_fields.icon)) {
                        return tooLong();
                    }
                    m_arguments << QStringLiteral("--icon") << m_fields.icon;
                }
                return {};
            }
            if (code == u'c' || code == u'k') {
                const QString& value = code == u'c' ? m_fields.name : m_fields.location;
                if (!fits(value)) {
                    return tooLong();
                }
                text.append(value);
            } else if (code == u'f' || code == u'u') {
                isGone = isGone || !m_document;
                text.append(m_document ? *m_document : QString());
            } else if (!code.isNull() && kDeprecatedCodes.contains(code)) {
                isGone = true;
            } else {
                return problem(QStringLiteral("it has an unknown field code"));
            }
        }
        m_isFirst = false;
        if (!text.isEmpty() || !isGone) {
            m_arguments.append(text);
        }
        return {};
    }

    /// Counts one more value of the file.
    [[nodiscard]] bool fits(const QString& value)
    {
        m_fieldCharacters += value.size();
        return m_fieldCharacters <= kMaxFieldCharacters;
    }

    static std::unexpected<QString> tooLong()
    {
        return problem(QStringLiteral("its field codes give more than %1 characters").arg(kMaxFieldCharacters));
    }

    const ExecFields& m_fields;
    const QString* m_document;
    qsizetype m_fieldCharacters = 0;
    QStringList m_arguments;
    bool m_isFirst = true;
};

/// The field codes for documents in the words, such as "f".
QString documentCodes(const QList<Word>& words)
{
    QString codes;
    for (const Word& word : words) {
        for (qsizetype i = 0; i + 1 < word.text.size(); ++i) {
            if (word.text[i] == u'%') {
                ++i;
                if (kFileCodes.contains(word.text[i])) {
                    codes.append(word.text[i]);
                }
            }
        }
    }
    return codes;
}

} // namespace

std::expected<QList<QStringList>, QString> parseExec(QByteArrayView value, const ExecFields& fields)
{
    if (value.size() > kMaxValueBytes) {
        return problem(QStringLiteral("it is longer than %1 bytes").arg(kMaxValueBytes));
    }
    // A text cannot hold other bytes, so another program than the one of the
    // file would start.
    if (!value.isValidUtf8()) {
        return problem(QStringLiteral("it is not UTF-8"));
    }
    // QString::fromUtf8() drops a byte order mark, and the program without it is
    // another one.
    const QString line = decodeUtf8(unescapedValue(value));
    const auto words = wordsOf(line);
    if (!words) {
        return std::unexpected(words.error());
    }
    if (words->isEmpty()) {
        return problem(QStringLiteral("it is empty"));
    }
    const QString codes = documentCodes(*words);
    if (codes.size() > 1) {
        return problem(QStringLiteral("it has more than one field code for documents"));
    }
    const bool wantsFiles = codes == QLatin1String("f") || codes == QLatin1String("F");
    if (wantsFiles && !std::ranges::all_of(fields.documents, [](const QString& document) {
            return document.startsWith(u'/');
        })) {
        return std::unexpected(QStringLiteral("The app opens only files, and a document is a URL"));
    }

    const bool startsOneForEach =
        (codes == QLatin1String("f") || codes == QLatin1String("u")) && !fields.documents.isEmpty();
    QList<QStringList> commands;
    for (qsizetype i = 0; i < (startsOneForEach ? fields.documents.size() : 1); ++i) {
        auto command = Expansion(fields, startsOneForEach ? &fields.documents[i] : nullptr).run(*words);
        if (!command) {
            return std::unexpected(command.error());
        }
        const QString& program = command->constFirst();
        // A relative path would depend on the working folder. The
        // specification forbids "=", which env(1) reads as a variable.
        if (program.isEmpty() || program.contains(u'=') || (program.contains(u'/') && !program.startsWith(u'/'))) {
            return problem(QStringLiteral("its program is no name and no absolute path"));
        }
        // The system would cut the argument there, and start another command
        // than the user saw.
        if (std::ranges::any_of(*command, [](const QString& argument) {
                return argument.contains(QChar(u'\0'));
            })) {
            return problem(QStringLiteral("it has a NUL character"));
        }
        commands.append(std::move(*command));
    }
    return commands;
}

namespace {

/// The characters that show nothing or a blank, and that their category does
/// not tell: the default ignorable characters of Unicode and some blanks.
bool isBlank(char32_t c)
{
    struct Range
    {
        char32_t first;
        char32_t last;
    };
    constexpr std::array ranges{
        Range{0x034F, 0x034F},   Range{0x115F, 0x1160},   Range{0x17B4, 0x17B5},   Range{0x180B, 0x180F},
        Range{0x2065, 0x2065},   Range{0x2800, 0x2800},   Range{0x3164, 0x3164},   Range{0xFE00, 0xFE0F},
        Range{0xFFA0, 0xFFA0},   Range{0xFFF0, 0xFFF8},   Range{0xFFFC, 0xFFFC},   Range{0x11D45, 0x11D45},
        Range{0x11D97, 0x11D97}, Range{0x13441, 0x13442}, Range{0x1D159, 0x1D159}, Range{0xE0000, 0xE0FFF},
    };
    return std::ranges::any_of(ranges, [c](const Range& range) {
        return c >= range.first && c <= range.last;
    });
}

/// The most combining marks on one letter. A higher stack can cover the lines
/// above it.
constexpr int kMaxMarks = 4;

/// True when the user can see the character. `canTakeMark` tells that a
/// combining mark has a letter to stand on.
bool isVisible(char32_t c, bool canTakeMark)
{
    switch (QChar::category(c)) {
    case QChar::Other_Control:
    case QChar::Other_Format:
    case QChar::Other_Surrogate:
    case QChar::Other_PrivateUse:
    case QChar::Other_NotAssigned:
    case QChar::Separator_Line:
    case QChar::Separator_Paragraph:
        return false;
    case QChar::Separator_Space:
        return c == U' ';
    case QChar::Mark_NonSpacing:
    case QChar::Mark_SpacingCombining:
    case QChar::Mark_Enclosing:
        return canTakeMark && !isBlank(c);
    default:
        return !isBlank(c);
    }
}

} // namespace

QString commandText(const QStringList& arguments)
{
    // Each other character can look like a space or a quote.
    const auto isPlain = [](QChar c) {
        return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9')
            || QStringView(u"_@%+=:,./-").contains(c);
    };
    QStringList shown;
    for (const QString& argument : arguments) {
        if (!argument.isEmpty() && std::ranges::all_of(argument, isPlain)) {
            shown.append(argument);
            continue;
        }
        QString quoted(u'"');
        // The marks that the last letter can still take.
        int freeMarks = 0;
        const QList<uint> characters = argument.toUcs4();
        for (const char32_t c : characters) {
            if (!isVisible(c, freeMarks > 0)) {
                // A backslash of the argument is always a double one, so this
                // is never a text of the file.
                quoted.append(QStringLiteral("\\u{%1}").arg(QString::number(uint(c), 16).toUpper()));
                freeMarks = 0;
                continue;
            }
            if (c < 0x80 && kEscaped.contains(QChar(c))) {
                quoted.append(u'\\');
            }
            quoted.append(QChar::fromUcs4(c));
            freeMarks = QChar::isMark(c) ? freeMarks - 1 : QChar::isLetterOrNumber(c) ? kMaxMarks : 0;
        }
        shown.append(quoted + u'"');
    }
    return shown.join(u' ');
}

} // namespace PhosphorServiceFiles
