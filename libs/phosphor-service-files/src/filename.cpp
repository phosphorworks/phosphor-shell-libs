// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileName.h>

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
        // More characters that show nothing. The joiners U+200C and U+200D stay.
        || c == 0x00AD || c == 0x034F || c == 0x115F || c == 0x1160 || c == 0x180E || c == 0x200B || c == 0x3164
        || c == 0xFEFF || c == 0xFFA0;
}

/// The most marks on one letter that take no width of their own. A higher stack
/// can cover the lines above it.
constexpr int kMaxMarks = 4;

} // namespace

QString displayText(QStringView text)
{
    QString shown = text.toString();
    int marks = 0;
    for (qsizetype i = 0, next = 0; i < text.size(); i = next) {
        const bool isPair = text.size() - i > 1 && text[i].isHighSurrogate() && text[i + 1].isLowSurrogate();
        next = i + (isPair ? 2 : 1);
        const char32_t c = isPair ? QChar::surrogateToUcs4(text[i], text[i + 1]) : text[i].unicode();
        const QChar::Category category = QChar::category(c);
        const bool stacks = category == QChar::Mark_NonSpacing || category == QChar::Mark_Enclosing;
        if (stacks) {
            ++marks;
        } else if (category != QChar::Mark_SpacingCombining && category != QChar::Other_Format
                   && category != QChar::Other_NotAssigned) {
            // The others do not start a new letter, or it is not known that they do.
            marks = 0;
        }
        if ((stacks && marks > kMaxMarks) || (!isPair && isUnsafeForDisplay(text[i].unicode()))) {
            std::fill(shown.begin() + i, shown.begin() + next, QChar(QChar::ReplacementCharacter));
        }
    }
    return shown;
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
