// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

namespace PhosphorDesktopLaunch {

/// Finds the marks that make a letter so high or so low that it covers the
/// other lines. Give it each character of a text in turn.
///
/// A letter can have four marks, and six more marks that have a width. A mark
/// can also join the next letter to this one. Two more letters can join, or as
/// many as six marks permit in the scripts of India, which mostly put them
/// side by side.
class LetterStack
{
public:
    /// True for a mark that must not show.
    [[nodiscard]] bool isTooHigh(char32_t c);

private:
    int m_marks = 0;
    int m_wideMarks = 0;
    int m_joinedLetters = 0;
    bool m_joinsNext = false;
};

/// True for Duployan shorthand and the Indic Siyaq numbers. The text after them
/// goes back, so they can move a text and what is around it out of the line.
[[nodiscard]] bool movesTextBack(char32_t c);

} // namespace PhosphorDesktopLaunch
