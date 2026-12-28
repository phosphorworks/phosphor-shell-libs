// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceFiles/FileName.h>

#include <QChar>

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

} // namespace

QString displayText(QStringView text)
{
    QString shown = text.toString();
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (isUnsafeForDisplay(text[i].unicode())) {
            shown[i] = QChar::ReplacementCharacter;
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
