// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QChar>
#include <QStringView>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <optional>
#include <span>

namespace PhosphorShellLauncher::Detail {

constexpr int kMaxCandidateChars = 4096;
constexpr int kUnreachable = std::numeric_limits<int>::min() / 2;

enum class CharClass : uint8_t {
    White = 0,
    NonWord = 1,
    Delimiter = 2,
    Lower = 3,
    Upper = 4,
    Letter = 5,
    Number = 6,
};

constexpr std::array<uint8_t, 128> makeAsciiClassTable()
{
    std::array<uint8_t, 128> table{};
    for (int i = 0; i < 128; ++i) {
        if (i == ' ' || i == '\t') {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::White);
        } else if (i == '/' || i == ',' || i == ':' || i == ';' || i == '|') {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::Delimiter);
        } else if (i >= '0' && i <= '9') {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::Number);
        } else if (i >= 'a' && i <= 'z') {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::Lower);
        } else if (i >= 'A' && i <= 'Z') {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::Upper);
        } else {
            table[static_cast<std::size_t>(i)] = static_cast<uint8_t>(CharClass::NonWord);
        }
    }
    return table;
}

inline constexpr std::array<uint8_t, 128> kAsciiClass = makeAsciiClassTable();

constexpr bool isWordClass(CharClass cls)
{
    return cls == CharClass::Lower || cls == CharClass::Upper || cls == CharClass::Letter || cls == CharClass::Number;
}

constexpr uint8_t computeBonus(CharClass prev, CharClass cur)
{
    if (isWordClass(cur)) {
        switch (prev) {
        case CharClass::White:
            return static_cast<uint8_t>(FuzzyMatcher::BonusBoundaryWhite);
        case CharClass::Delimiter:
            return static_cast<uint8_t>(FuzzyMatcher::BonusBoundaryDelimiter);
        case CharClass::NonWord:
            return static_cast<uint8_t>(FuzzyMatcher::BonusBoundary);
        default:
            break;
        }
        if (prev == CharClass::Lower && cur == CharClass::Upper) {
            return static_cast<uint8_t>(FuzzyMatcher::BonusCamel123);
        }
        if (prev != CharClass::Number && cur == CharClass::Number) {
            return static_cast<uint8_t>(FuzzyMatcher::BonusCamel123);
        }
        return 0;
    }
    switch (cur) {
    case CharClass::White:
        return static_cast<uint8_t>(FuzzyMatcher::BonusBoundaryWhite);
    case CharClass::Delimiter:
        return static_cast<uint8_t>(FuzzyMatcher::BonusBoundaryDelimiter);
    case CharClass::NonWord:
        return static_cast<uint8_t>(FuzzyMatcher::BonusNonWord);
    default:
        return 0;
    }
}

constexpr std::array<std::array<uint8_t, 7>, 7> makeBonusTable()
{
    std::array<std::array<uint8_t, 7>, 7> table{};
    for (int p = 0; p < 7; ++p) {
        for (int c = 0; c < 7; ++c) {
            table[static_cast<std::size_t>(p)][static_cast<std::size_t>(c)] =
                computeBonus(static_cast<CharClass>(p), static_cast<CharClass>(c));
        }
    }
    return table;
}

inline constexpr std::array<std::array<uint8_t, 7>, 7> kBonusTable = makeBonusTable();

inline CharClass classOf(char16_t codeUnit)
{
    if (codeUnit < 128) {
        return static_cast<CharClass>(kAsciiClass[codeUnit]);
    }
    const QChar c(codeUnit);
    if (c.isDigit()) {
        return CharClass::Number;
    }
    if (c.isLetter()) {
        if (c.isLower()) {
            return CharClass::Lower;
        }
        if (c.isUpper()) {
            return CharClass::Upper;
        }
        return CharClass::Letter;
    }
    return CharClass::NonWord;
}

inline uint8_t bonusFor(CharClass prev, CharClass cur)
{
    return kBonusTable[static_cast<std::size_t>(prev)][static_cast<std::size_t>(cur)];
}

inline char16_t foldCodeUnit(char16_t codeUnit, bool caseSensitive)
{
    if (caseSensitive) {
        return codeUnit;
    }
    if (codeUnit < 128) {
        return (codeUnit >= u'A' && codeUnit <= u'Z') ? static_cast<char16_t>(codeUnit + 32) : codeUnit;
    }
    return QChar(codeUnit).toLower().unicode();
}

// Pre-folded query pattern kept on the stack for normal pattern lengths.
// Reusable across all candidates in a single keystroke pass.
struct PreparedPattern
{
    static constexpr std::size_t kInlineCapacity = 128;

    std::array<char16_t, kInlineCapacity> inlineBuf{};
    std::pmr::vector<char16_t> overflowBuf;
    int length = 0;
    bool caseSensitive = false;

    PreparedPattern(QStringView pattern, bool cs, std::pmr::memory_resource* mr = std::pmr::get_default_resource())
        : overflowBuf(mr)
        , length(static_cast<int>(std::min<qsizetype>(pattern.size(), kMaxCandidateChars + 1)))
        , caseSensitive(cs)
    {
        if (length == 0 || length > kMaxCandidateChars) {
            return;
        }
        char16_t* dst = nullptr;
        if (static_cast<std::size_t>(length) <= kInlineCapacity) {
            dst = inlineBuf.data();
        } else {
            overflowBuf.resize(static_cast<std::size_t>(length));
            dst = overflowBuf.data();
        }
        const QChar* src = pattern.constData();
        for (int i = 0; i < length; ++i) {
            dst[i] = foldCodeUnit(src[i].unicode(), caseSensitive);
        }
    }

    PreparedPattern(const PreparedPattern&) = delete;
    PreparedPattern& operator=(const PreparedPattern&) = delete;
    PreparedPattern(PreparedPattern&&) = delete;
    PreparedPattern& operator=(PreparedPattern&&) = delete;

    [[nodiscard]] const char16_t* data() const noexcept
    {
        if (length == 0 || length > kMaxCandidateChars) {
            return nullptr;
        }
        return static_cast<std::size_t>(length) <= kInlineCapacity ? inlineBuf.data() : overflowBuf.data();
    }
};

// Run the 2-row score-only DP over a pre-narrowed slice [0, width) whose
// first char matches p[0] and last char matches p[n-1].
[[nodiscard]] inline std::optional<int> runScoreDp(const PreparedPattern& pattern, const char16_t* tw,
                                                   const uint8_t* bw, int width, std::pmr::memory_resource* arena)
{
    const int n = pattern.length;
    const char16_t* p = pattern.data();
    if (n == 1) {
        int bestScore = kUnreachable;
        const char16_t p0 = p[0];
        for (int j = 0; j < width; ++j) {
            if (tw[j] == p0) {
                const int s =
                    FuzzyMatcher::ScoreMatch + static_cast<int>(bw[j]) * FuzzyMatcher::BonusFirstCharMultiplier;
                if (s > bestScore) {
                    bestScore = s;
                }
            }
        }
        return bestScore == kUnreachable ? std::nullopt : std::optional<int>(bestScore);
    }

    std::pmr::vector<int> prevScore(static_cast<std::size_t>(width), kUnreachable, arena);
    std::pmr::vector<int> curScore(static_cast<std::size_t>(width), kUnreachable, arena);
    std::pmr::vector<int16_t> prevConsec(static_cast<std::size_t>(width), 0, arena);
    std::pmr::vector<int16_t> curConsec(static_cast<std::size_t>(width), 0, arena);

    const char16_t p0 = p[0];
    for (int j = 0; j < width; ++j) {
        if (tw[j] == p0) {
            prevScore[static_cast<std::size_t>(j)] =
                FuzzyMatcher::ScoreMatch + static_cast<int>(bw[j]) * FuzzyMatcher::BonusFirstCharMultiplier;
            prevConsec[static_cast<std::size_t>(j)] = 1;
        }
    }

    for (int i = 1; i < n; ++i) {
        const char16_t piChar = p[i];
        int gapped = kUnreachable;
        for (int j = 0; j < width; ++j) {
            if (j >= 2) {
                if (gapped != kUnreachable) {
                    gapped += FuzzyMatcher::ScoreGapExtension;
                }
                const int fresh = prevScore[static_cast<std::size_t>(j - 2)];
                if (fresh != kUnreachable && fresh + FuzzyMatcher::ScoreGapStart > gapped) {
                    gapped = fresh + FuzzyMatcher::ScoreGapStart;
                }
            }
            if (tw[j] != piChar) {
                curScore[static_cast<std::size_t>(j)] = kUnreachable;
                curConsec[static_cast<std::size_t>(j)] = 0;
                continue;
            }

            int best = kUnreachable;
            int16_t bestConsec = 0;
            const int curBonus = static_cast<int>(bw[j]);

            if (j >= 1 && prevScore[static_cast<std::size_t>(j - 1)] != kUnreachable) {
                int run = static_cast<int>(prevConsec[static_cast<std::size_t>(j - 1)]) + 1;
                int bonus = curBonus;
                const int firstBonus = static_cast<int>(bw[j - run + 1]);
                if (bonus >= FuzzyMatcher::BonusBoundary && bonus > firstBonus) {
                    run = 1;
                } else {
                    bonus = std::max(bonus, std::max(FuzzyMatcher::BonusConsecutive, firstBonus));
                }
                best = prevScore[static_cast<std::size_t>(j - 1)] + FuzzyMatcher::ScoreMatch + bonus;
                bestConsec = static_cast<int16_t>(run);
            }

            if (gapped != kUnreachable) {
                const int candidateScore = gapped + FuzzyMatcher::ScoreMatch + curBonus;
                if (candidateScore > best) {
                    best = candidateScore;
                    bestConsec = 1;
                }
            }

            curScore[static_cast<std::size_t>(j)] = best;
            curConsec[static_cast<std::size_t>(j)] = bestConsec;
        }
        std::swap(prevScore, curScore);
        std::swap(prevConsec, curConsec);
    }

    int bestScore = kUnreachable;
    for (int j = 0; j < width; ++j) {
        if (prevScore[static_cast<std::size_t>(j)] > bestScore) {
            bestScore = prevScore[static_cast<std::size_t>(j)];
        }
    }
    if (bestScore == kUnreachable) {
        return std::nullopt;
    }
    return bestScore;
}

// Score a pre-indexed candidate slice (already case-folded if !caseSensitive,
// with precomputed boundary bonuses) against a prepared pattern.
// Uses a 2-row stack DP with zero heap allocations for candidates up to 512 chars.
[[nodiscard]] inline std::optional<int>
matchScorePreindexed(const PreparedPattern& pattern, std::span<const char16_t> text, std::span<const uint8_t> bonuses)
{
    const int n = pattern.length;
    const int m = static_cast<int>(
        std::min<std::size_t>(std::min(text.size(), bonuses.size()), static_cast<std::size_t>(kMaxCandidateChars)));
    if (n == 0) {
        return 0;
    }
    const char16_t* p = pattern.data();
    if (!p || m == 0 || n > m) {
        return std::nullopt;
    }

    const char16_t* t = text.data();
    const uint8_t* b = bonuses.data();

    int first = -1;
    int pi = 0;
    int lastMatchForward = -1;
    for (int j = 0; j < m; ++j) {
        if (t[j] == p[pi]) {
            if (pi == 0) {
                first = j;
            }
            ++pi;
            if (pi == n) {
                lastMatchForward = j;
                break;
            }
        }
    }
    if (pi < n) {
        return std::nullopt;
    }

    int last = lastMatchForward;
    const char16_t pLast = p[n - 1];
    for (int j = m - 1; j > lastMatchForward; --j) {
        if (t[j] == pLast) {
            last = j;
            break;
        }
    }

    const int width = last - first + 1;
    std::array<std::byte, 6400> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    return runScoreDp(pattern, t + first, b + first, width, &arena);
}

// Score a raw QStringView candidate against a prepared pattern without
// constructing match positions. Rejects non-matches before allocating or
// computing boundary bonuses.
[[nodiscard]] inline std::optional<int> matchScorePrepared(const PreparedPattern& pattern, QStringView candidate)
{
    const int n = pattern.length;
    const int m = static_cast<int>(std::min<qsizetype>(candidate.size(), kMaxCandidateChars));
    if (n == 0) {
        return 0;
    }
    const char16_t* p = pattern.data();
    if (!p || m == 0 || n > m) {
        return std::nullopt;
    }

    const QChar* raw = candidate.constData();
    const bool cs = pattern.caseSensitive;

    int first = -1;
    int pi = 0;
    int lastMatchForward = -1;
    for (int j = 0; j < m; ++j) {
        if (foldCodeUnit(raw[j].unicode(), cs) == p[pi]) {
            if (pi == 0) {
                first = j;
            }
            ++pi;
            if (pi == n) {
                lastMatchForward = j;
                break;
            }
        }
    }
    if (pi < n) {
        return std::nullopt;
    }

    int last = lastMatchForward;
    const char16_t pLast = p[n - 1];
    for (int j = m - 1; j > lastMatchForward; --j) {
        if (foldCodeUnit(raw[j].unicode(), cs) == pLast) {
            last = j;
            break;
        }
    }

    const int width = last - first + 1;
    std::array<std::byte, 8192> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());
    std::pmr::vector<char16_t> folded(static_cast<std::size_t>(width), &arena);
    std::pmr::vector<uint8_t> bonuses(static_cast<std::size_t>(width), &arena);

    CharClass prev = (first == 0) ? CharClass::White : classOf(raw[first - 1].unicode());
    for (int k = 0; k < width; ++k) {
        const char16_t codeUnit = raw[first + k].unicode();
        folded[static_cast<std::size_t>(k)] = foldCodeUnit(codeUnit, cs);
        const CharClass cur = classOf(codeUnit);
        bonuses[static_cast<std::size_t>(k)] = bonusFor(prev, cur);
        prev = cur;
    }

    return runScoreDp(pattern, folded.data(), bonuses.data(), width, &arena);
}

} // namespace PhosphorShellLauncher::Detail
