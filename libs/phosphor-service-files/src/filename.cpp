// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileName.h>

#include <PhosphorDesktopLaunch/LetterStack.h>

#include <QChar>

#include <algorithm>

namespace PhosphorServiceFiles {

namespace {

bool isUnsafeForDisplay(char16_t c)
{
    return c < 0x20 || (c >= 0x7F && c <= 0x9F) // control characters
        || c == 0x2028 || c == 0x2029 // line and paragraph separator
        || c == 0x061C || c == 0x200E || c == 0x200F // direction marks
        || (c >= 0x202A && c <= 0x202E) // direction embeddings and overrides
        || (c >= 0x2060 && c <= 0x206F) // direction isolates, and invisible marks
        // More characters that show nothing. The joiners U+200C and U+200D stay, and so does
        // the break U+200B, because Khmer has no spaces between the words.
        || c == 0x00AD || c == 0x034F || c == 0x115F || c == 0x1160 || c == 0x180E || c == 0x3164 || c == 0xFEFF
        || c == 0xFFA0 || (c >= 0xFFF0 && c <= 0xFFF8) || c == 0xFFFC;
}

struct Character
{
    char32_t code = 0;
    qsizetype size = 1;
};

Character characterAt(QStringView text, qsizetype i)
{
    if (text.size() - i > 1 && text[i].isHighSurrogate() && text[i + 1].isLowSurrogate()) {
        return {QChar::surrogateToUcs4(text[i], text[i + 1]), 2};
    }
    return {text[i].unicode(), 1};
}

} // namespace

QString displayText(QStringView text)
{
    QString shown = text.toString();
    PhosphorDesktopLaunch::LetterStack stack;
    for (qsizetype i = 0; i < text.size();) {
        const auto [c, size] = characterAt(text, i);
        if (stack.isTooHigh(c) || PhosphorDesktopLaunch::movesTextBack(c)
            || (size == 1 && isUnsafeForDisplay(text[i].unicode()))) {
            std::fill_n(shown.begin() + i, size, QChar(QChar::ReplacementCharacter));
        }
        i += size;
    }
    return shown;
}

bool hasVisibleText(QStringView text)
{
    for (qsizetype i = 0; i < text.size();) {
        const auto [c, size] = characterAt(text, i);
        // The empty pattern of Braille, the blanks of the hieroglyphs and the place of an object
        // show nothing.
        const bool isBlank = c == 0x2800 || c == 0xFFFC || c == 0x13441 || c == 0x13442;
        if (!isBlank && (QChar::isLetterOrNumber(c) || QChar::isPunct(c) || QChar::isSymbol(c))) {
            return true;
        }
        i += size;
    }
    return false;
}

std::expected<void, FileNameError> checkFileName(QStringView name)
{
    if (name.isEmpty()) {
        return std::unexpected(FileNameError::Empty);
    }
    if (name.contains(u'/')) {
        return std::unexpected(FileNameError::HasSlash);
    }
    if (name.contains(QChar(u'\0'))) {
        return std::unexpected(FileNameError::HasNul);
    }
    if (name == u"." || name == u"..") {
        return std::unexpected(FileNameError::IsDotOrDotDot);
    }
    if (!name.isValidUtf16()) {
        return std::unexpected(FileNameError::NotUnicode);
    }
    if (name.toUtf8().size() > kMaxFileNameBytes) {
        return std::unexpected(FileNameError::TooLong);
    }
    return {};
}

} // namespace PhosphorServiceFiles
