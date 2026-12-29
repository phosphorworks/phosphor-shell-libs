// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorDesktopLaunch/LetterStack.h>

#include <QChar>
#include <QList>
#include <QString>

#include <algorithm>
#include <array>

namespace PhosphorDesktopLaunch {

namespace {

constexpr int kMaxMarks = 4;
constexpr int kMaxMarksWhenJoined = 6;
/// The category of some marks says that they have a width, but they go below
/// the letter.
constexpr int kMaxWideMarks = 6;
constexpr int kMaxJoinedLetters = 2;

/// The combining class of the marks that join the next letter to this one.
constexpr int kJoinerClass = 9;
/// These have the same class, but they end a syllable and join nothing.
constexpr std::array<char32_t, 24> kEndsSyllable{
    0x0E3A,  0x0EBA,  0x0F84, 0x103A,  0x1714,  0x1715,  0x1734,  0x1BAA,  0x1BF2,  0x1BF3,  0xA953,  0xABED,
    0x11134, 0x112EA, 0xA82C, 0x11070, 0x113CE, 0x113CF, 0x1172B, 0x1193D, 0x11A34, 0x11D44, 0x11F41, 0x1612F,
};

/// One character can have several marks.
int marksIn(char32_t c)
{
    const QList<uint> parts = QString::fromUcs4(&c, 1).normalized(QString::NormalizationForm_D).toUcs4();
    return int(std::ranges::count_if(parts, [](uint part) {
        return QChar::isMark(part);
    }));
}

/// The scripts from Devanagari to Sinhala.
bool isOfIndia(char32_t c)
{
    return c >= 0x0900 && c <= 0x0DFF;
}

} // namespace

bool LetterStack::isTooHigh(char32_t c)
{
    const QChar::Category category = QChar::category(c);
    if (category == QChar::Other_Format || category == QChar::Other_NotAssigned) {
        // It does not start a new letter, or it is not known that it does.
        return false;
    }
    if (!QChar::isMark(c)) {
        if (m_joinsNext && QChar::isLetter(c)) {
            ++m_joinedLetters;
            m_joinsNext = false;
        } else {
            *this = {};
        }
        return false;
    }
    const bool joins = QChar::combiningClass(c) == kJoinerClass && !std::ranges::contains(kEndsSyllable, c);
    bool isHigh = false;
    if (category == QChar::Mark_SpacingCombining && !joins) {
        isHigh = ++m_wideMarks > kMaxWideMarks;
    } else {
        m_marks += marksIn(c);
        isHigh = m_marks > (m_joinedLetters > 0 ? kMaxMarksWhenJoined : kMaxMarks)
            || (joins && !isOfIndia(c) && m_joinedLetters >= kMaxJoinedLetters);
    }
    m_joinsNext = joins && !isHigh;
    return isHigh;
}

bool movesTextBack(char32_t c)
{
    return (c >= 0x1BC00 && c <= 0x1BCAF) || (c >= 0x1EC70 && c <= 0x1ECBF);
}

} // namespace PhosphorDesktopLaunch
