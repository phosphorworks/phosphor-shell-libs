// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorDesktopLaunch/ExecLine.h>

#include <PhosphorDesktopLaunch/ValueText.h>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace PhosphorDesktopLaunch {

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
        if (end > 0 && line[end] == u'"') {
            return problem(QStringLiteral("a quote starts inside an argument, as in the links of Wine"));
        }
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

enum class Backslashes : quint8 {
    /// Each one outside quotes escapes the character behind it.
    Escape,
    /// Each one outside quotes stands for itself.
    Plain,
};

/// Divides a line that breaks the rules. With `Backslashes::Escape`, there is no
/// result when a backslash outside quotes has nothing to escape.
std::optional<QList<Word>> divide(QStringView line, Backslashes backslashes)
{
    QList<Word> words;
    std::optional<Word> word;
    bool isInQuotes = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (!isInQuotes && c.isSpace()) {
            if (word) {
                words.append(*std::exchange(word, std::nullopt));
            }
            continue;
        }
        if (!word) {
            word.emplace();
        }
        if (c == u'"') {
            isInQuotes = !isInQuotes;
            continue;
        }
        if (c == u'\\' && (isInQuotes || backslashes == Backslashes::Escape)) {
            const QChar next = i + 1 < line.size() ? line[i + 1] : QChar();
            if (isInQuotes ? kEscaped.contains(next) : next == u' ' || kReserved.contains(next)) {
                word->text.append(next);
                ++i;
                continue;
            }
            if (!isInQuotes) {
                return std::nullopt;
            }
        }
        word->text.append(c);
    }
    if (word) {
        words.append(*word);
    }
    return words;
}

/// Refuses nothing. Wine escapes each backslash and each special character. So a
/// backslash with nothing to escape tells that the line has plain ones, such as
/// `C:\Games\(new)\a.exe`.
QList<Word> wordsOfFaultyLine(QStringView line)
{
    if (auto words = divide(line, Backslashes::Escape)) {
        return *std::move(words);
    }
    return divide(line, Backslashes::Plain).value_or(QList<Word>());
}

enum class Rules : quint8 {
    /// Each fault is an error.
    Strict,
    /// A field code with no meaning is left out.
    Lenient,
};

/// Puts the values of the field codes into the words, for one start.
class Expansion
{
public:
    /// `document` is the one of this start for `%f` and `%u`, or null.
    Expansion(const ExecFields& fields, const QString* document, Rules rules)
        : m_fields(fields)
        , m_document(document)
        , m_isStrict(rules == Rules::Strict)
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
            if (!m_isStrict && i + 1 == word.text.size()) {
                text.append(u'%');
                continue;
            }
            const QChar code = ++i < word.text.size() ? word.text[i] : QChar();
            if (code == u'%') {
                text.append(code);
                continue;
            }
            const bool isAlone = word.text.size() == 2;
            if (!m_isStrict && !hasMeaning(code, isAlone)) {
                isGone = true;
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
            if (code == u'F' || code == u'U' || code == u'i') {
                if (!isAlone) {
                    return problem(QStringLiteral("%%1 is not an argument of its own").arg(code));
                }
                if (code != u'i') {
                    m_arguments += m_fields.documents;
                } else if (!m_fields.icon.isEmpty() && !isLeftOut(m_fields.icon)) {
                    if (!fits(m_fields.icon)) {
                        return tooLong();
                    }
                    m_arguments << QStringLiteral("--icon") << m_fields.icon;
                }
                return {};
            }
            if (code == u'c' || code == u'k') {
                const QString& value = code == u'c' ? m_fields.name : m_fields.location;
                if (isLeftOut(value)) {
                    isGone = true;
                    continue;
                }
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
        if (!text.isEmpty() || !isGone) {
            m_arguments.append(text);
        }
        m_isFirst = m_arguments.isEmpty();
        return {};
    }

    /// True when a faulty line gets the value of the code. A longer word can be
    /// a script for a shell, and a name with a quote would break it.
    [[nodiscard]] bool hasMeaning(QChar code, bool isAlone) const
    {
        if (m_isFirst) {
            return false;
        }
        switch (code.unicode()) {
        case u'c':
            return isAlone && m_fieldCharacters + m_fields.name.size() <= kMaxFieldCharacters;
        case u'k':
            return isAlone && m_fieldCharacters + m_fields.location.size() <= kMaxFieldCharacters;
        case u'i':
            return isAlone && m_fieldCharacters + m_fields.icon.size() <= kMaxFieldCharacters;
        case u'f':
        case u'u':
            return isAlone && m_document;
        case u'F':
        case u'U':
            return isAlone && !m_fields.documents.isEmpty();
        default:
            return false;
        }
    }

    [[nodiscard]] bool isLeftOut(const QString& value) const
    {
        return m_fields.hasOnlyPlainValues && !isPlainWord(value);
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
    bool m_isStrict;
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

/// The system would cut the argument there, and start another command than the
/// line says.
bool hasNul(const QStringList& command)
{
    return std::ranges::any_of(command, [](const QString& argument) {
        return argument.contains(QChar(u'\0'));
    });
}

/// A relative path would depend on the working folder. The specification
/// forbids "=", which env(1) reads as a variable.
bool isProgram(const QString& program)
{
    return !program.isEmpty() && !program.contains(u'=') && (!program.contains(u'/') || program.startsWith(u'/'));
}

std::unexpected<QString> wrongProgram()
{
    return problem(QStringLiteral("its program is no name and no absolute path"));
}

/// The line of a file that can come from anywhere.
std::expected<QString, QString> lineOf(QByteArrayView value)
{
    if (value.size() > kMaxValueBytes) {
        return problem(QStringLiteral("it is longer than %1 bytes").arg(kMaxValueBytes));
    }
    // A text cannot hold other bytes, so another program than the one of the
    // file would start.
    if (!value.isValidUtf8()) {
        return problem(QStringLiteral("it is not UTF-8"));
    }
    return execLine(value);
}

/// The commands for the words, one for each start. `codes` has the field codes
/// for documents, and one at most.
std::expected<QList<QStringList>, QString> commandsOf(const QList<Word>& words, QStringView codes,
                                                      const ExecFields& fields, Rules rules)
{
    const bool wantsFiles = codes == u"f" || codes == u"F";
    if (wantsFiles && !std::ranges::all_of(fields.documents, [](const QString& document) {
            return document.startsWith(u'/');
        })) {
        return std::unexpected(QStringLiteral("The app opens only files, and a document is a URL"));
    }

    const bool startsOneForEach = (codes == u"f" || codes == u"u") && !fields.documents.isEmpty();
    QList<QStringList> commands;
    for (qsizetype i = 0; i < (startsOneForEach ? fields.documents.size() : 1); ++i) {
        auto command = Expansion(fields, startsOneForEach ? &fields.documents[i] : nullptr, rules).run(words);
        if (!command) {
            return std::unexpected(command.error());
        }
        if (command->isEmpty() || !isProgram(command->constFirst())) {
            return wrongProgram();
        }
        if (hasNul(*command)) {
            return problem(QStringLiteral("it has a NUL character"));
        }
        commands.append(std::move(*command));
    }
    return commands;
}

std::unexpected<QString> tooManyCodes()
{
    return problem(QStringLiteral("it has more than one field code for documents"));
}

std::expected<QList<QStringList>, QString> parseLine(QStringView line, const ExecFields& fields)
{
    const auto words = wordsOf(line);
    if (!words) {
        return std::unexpected(words.error());
    }
    if (words->isEmpty()) {
        return problem(QStringLiteral("it is empty"));
    }
    const QString codes = documentCodes(*words);
    return codes.size() > 1 ? tooManyCodes() : commandsOf(*words, codes, fields, Rules::Strict);
}

/// The command with no document. The error is the reason why the line breaks
/// the rules.
std::expected<QStringList, QString> strictCommand(QStringView line, const ExecFields& noDocuments)
{
    auto valid = parseLine(line, noDocuments);
    if (!valid) {
        return std::unexpected(std::move(valid.error()));
    }
    // Such a blank needs no quotes, but no program has it in its name.
    const auto isOddBlank = [](QChar c) {
        return c.isSpace() && c != u' ';
    };
    if (std::ranges::any_of(valid->constFirst().constFirst(), isOddBlank)) {
        return problem(QStringLiteral("the name of the program has a blank that is no space"));
    }
    return std::move(valid->first());
}

/// A line for a start with documents.
struct DocumentLine
{
    QList<Word> words;
    /// Empty, or one field code.
    QString codes;
    Rules rules = Rules::Strict;
};

std::expected<DocumentLine, QString> documentLineOf(QByteArrayView value, ExecFields fields)
{
    const auto line = lineOf(value);
    if (!line) {
        return std::unexpected(line.error());
    }
    fields.documents.clear();
    const bool isValid = strictCommand(*line, fields).has_value();
    DocumentLine read{.words = isValid ? wordsOf(*line).value_or(QList<Word>()) : wordsOfFaultyLine(*line),
                      .codes = {},
                      .rules = isValid ? Rules::Strict : Rules::Lenient};
    read.codes = documentCodes(read.words);
    if (read.codes.size() > 1) {
        return tooManyCodes();
    }
    if (!isValid) {
        // The value of the code can be empty or another word, and then an
        // argument would be the program.
        if (!read.words.isEmpty() && QString(read.words[0].text).remove(QLatin1String("%%")).contains(u'%')) {
            return problem(QStringLiteral("it breaks the rules, and its program has a field code"));
        }
        for (qsizetype i = 1; i < read.words.size(); ++i) {
            if (!documentCodes({read.words[i]}).isEmpty() && read.words[i].text.size() != 2) {
                return problem(
                    QStringLiteral("it breaks the rules, and its field code for documents is no argument "
                                   "of its own"));
            }
        }
    }
    return read;
}

} // namespace

std::expected<QList<QStringList>, QString> parseExec(QByteArrayView value, const ExecFields& fields)
{
    const auto line = lineOf(value);
    return line ? parseLine(*line, fields) : std::unexpected(line.error());
}

QString execLine(QByteArrayView value)
{
    // It drops a byte order mark at the start, which is no part of the name of a
    // program.
    return QString::fromUtf8(unescapedValue(value, ";"));
}

std::expected<ExecCommand, QString> readExec(QStringView line, const ExecFields& fields)
{
    ExecFields noDocuments = fields;
    noDocuments.documents.clear();
    auto valid = strictCommand(line, noDocuments);
    if (valid) {
        return ExecCommand{.arguments = std::move(*valid), .fault = {}};
    }
    auto command = Expansion(noDocuments, nullptr, Rules::Lenient).run(wordsOfFaultyLine(line));
    if (!command) {
        return std::unexpected(command.error());
    }
    if (command->isEmpty() || command->constFirst().isEmpty()) {
        return problem(QStringLiteral("it names no program"));
    }
    if (hasNul(*command)) {
        return problem(QStringLiteral("it has a NUL character"));
    }
    return ExecCommand{.arguments = std::move(*command), .fault = std::move(valid.error())};
}

std::expected<ExecCommand, QString> readExecValue(QByteArrayView value, const ExecFields& fields)
{
    const auto line = lineOf(value);
    if (!line) {
        return std::unexpected(line.error());
    }
    auto command = readExec(*line, fields);
    if (command && !isProgram(command->arguments.constFirst())) {
        return wrongProgram();
    }
    return command;
}

std::expected<ExecDocuments, QString> execDocuments(QByteArrayView value)
{
    const auto line = documentLineOf(value, {});
    if (!line) {
        return std::unexpected(line.error());
    }
    return line->codes.isEmpty()                                                 ? ExecDocuments::None
        : line->codes == QLatin1String("f") || line->codes == QLatin1String("F") ? ExecDocuments::Paths
                                                                                 : ExecDocuments::Urls;
}

std::expected<QList<QStringList>, QString> readExecDocuments(QByteArrayView value, const ExecFields& fields)
{
    const auto line = documentLineOf(value, fields);
    if (!line) {
        return std::unexpected(line.error());
    }
    if (line->codes.isEmpty() || fields.documents.isEmpty()) {
        return std::unexpected(QStringLiteral("The command of the app takes no document"));
    }
    return commandsOf(line->words, line->codes, fields, line->rules);
}

bool isPlainWord(QStringView word)
{
    return std::ranges::all_of(word, [](QChar c) {
        return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9')
            || QStringView(u"_+:,./-").contains(c);
    });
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

} // namespace PhosphorDesktopLaunch
