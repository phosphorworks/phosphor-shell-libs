// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include "fuzzyinternal_p.h"

#include <QChar>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory_resource>

namespace PhosphorShellLauncher {

int FuzzyMatcher::perfectScore(int length)
{
    if (length <= 0) {
        return 0;
    }
    // First character at a whitespace boundary with the doubled bonus,
    // every following character consecutive and inheriting that bonus.
    const int first = ScoreMatch + BonusBoundaryWhite * BonusFirstCharMultiplier;
    const int rest = ScoreMatch + BonusBoundaryWhite;
    return first + (length - 1) * rest;
}

bool FuzzyMatcher::patternIsCaseSensitive(QStringView pattern)
{
    // fzf's smart case: an all-lower-case pattern matches case-insensitively,
    // and the moment the user types a capital they mean it.
    const QChar* data = pattern.constData();
    const qsizetype size = pattern.size();
    for (qsizetype i = 0; i < size; ++i) {
        const char16_t u = data[i].unicode();
        if (u < 128) {
            if (u >= u'A' && u <= u'Z') {
                return true;
            }
        } else if (data[i].isUpper()) {
            return true;
        }
    }
    return false;
}

std::optional<int> FuzzyMatcher::matchScore(QStringView pattern, QStringView candidate, bool caseSensitive)
{
    if (pattern.isEmpty()) {
        return 0;
    }
    const int m = static_cast<int>(std::min<qsizetype>(candidate.size(), Detail::kMaxCandidateChars));
    if (m == 0 || pattern.size() > m) {
        return std::nullopt;
    }
    Detail::PreparedPattern prepared(pattern, caseSensitive);
    return Detail::matchScorePrepared(prepared, candidate.left(m));
}

std::optional<FuzzyMatch> FuzzyMatcher::match(QStringView pattern, QStringView candidate, bool caseSensitive)
{
    const qsizetype rawN = pattern.size();
    const int m = static_cast<int>(std::min<qsizetype>(candidate.size(), Detail::kMaxCandidateChars));
    if (rawN == 0) {
        return FuzzyMatch{0, {}};
    }
    if (m == 0 || rawN > m) {
        return std::nullopt;
    }
    const int n = static_cast<int>(rawN);

    Detail::PreparedPattern prepared(pattern, caseSensitive);
    const char16_t* p = prepared.data();
    const QChar* raw = candidate.constData();

    // Early-out subsequence check directly on raw characters before allocating
    // or computing boundary bonuses. Narrow the DP window to [first, last].
    int first = -1;
    int pi = 0;
    int lastMatchForward = -1;
    for (int j = 0; j < m; ++j) {
        if (Detail::foldCodeUnit(raw[j].unicode(), caseSensitive) == p[pi]) {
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
        if (Detail::foldCodeUnit(raw[j].unicode(), caseSensitive) == pLast) {
            last = j;
            break;
        }
    }

    const int width = last - first + 1;
    // Stack arena covers normal pattern and candidate sizes with zero heap allocations
    // for DP working memory.
    std::array<std::byte, 16384> stackBuf;
    std::pmr::monotonic_buffer_resource arena(stackBuf.data(), stackBuf.size());

    std::pmr::vector<char16_t> t(static_cast<std::size_t>(width), &arena);
    std::pmr::vector<uint8_t> bonus(static_cast<std::size_t>(width), &arena);

    Detail::CharClass prev = (first == 0) ? Detail::CharClass::White : Detail::classOf(raw[first - 1].unicode());
    for (int k = 0; k < width; ++k) {
        const char16_t codeUnit = raw[first + k].unicode();
        t[static_cast<std::size_t>(k)] = Detail::foldCodeUnit(codeUnit, caseSensitive);
        const Detail::CharClass cur = Detail::classOf(codeUnit);
        bonus[static_cast<std::size_t>(k)] = Detail::bonusFor(prev, cur);
        prev = cur;
    }

    if (n == 1) {
        int bestScore = Detail::kUnreachable;
        int bestPos = -1;
        const char16_t p0 = p[0];
        for (int k = 0; k < width; ++k) {
            if (t[static_cast<std::size_t>(k)] == p0) {
                const int s =
                    ScoreMatch + static_cast<int>(bonus[static_cast<std::size_t>(k)]) * BonusFirstCharMultiplier;
                if (s > bestScore) {
                    bestScore = s;
                    bestPos = k;
                }
            }
        }
        if (bestPos < 0) {
            return std::nullopt;
        }
        FuzzyMatch result;
        result.score = bestScore;
        result.positions = {first + bestPos};
        return result;
    }

    std::pmr::vector<int> prevScore(static_cast<std::size_t>(width), Detail::kUnreachable, &arena);
    std::pmr::vector<int> curScore(static_cast<std::size_t>(width), Detail::kUnreachable, &arena);
    std::pmr::vector<int16_t> prevConsec(static_cast<std::size_t>(width), 0, &arena);
    std::pmr::vector<int16_t> curConsec(static_cast<std::size_t>(width), 0, &arena);
    const std::size_t parentCells = static_cast<std::size_t>(n) * static_cast<std::size_t>(width);
    std::pmr::vector<int16_t> parent(parentCells, -1, &arena);

    const auto at = [width](int i, int j) -> std::size_t {
        return static_cast<std::size_t>(i) * static_cast<std::size_t>(width) + static_cast<std::size_t>(j);
    };

    const char16_t p0 = p[0];
    for (int j = 0; j < width; ++j) {
        if (t[static_cast<std::size_t>(j)] == p0) {
            prevScore[static_cast<std::size_t>(j)] =
                ScoreMatch + static_cast<int>(bonus[static_cast<std::size_t>(j)]) * BonusFirstCharMultiplier;
            prevConsec[static_cast<std::size_t>(j)] = 1;
        }
    }

    for (int i = 1; i < n; ++i) {
        const char16_t piChar = p[i];
        int gapped = Detail::kUnreachable;
        int16_t gappedFrom = -1;
        for (int j = 0; j < width; ++j) {
            if (j >= 2) {
                if (gapped != Detail::kUnreachable) {
                    gapped += ScoreGapExtension;
                }
                const int fresh = prevScore[static_cast<std::size_t>(j - 2)];
                if (fresh != Detail::kUnreachable && fresh + ScoreGapStart > gapped) {
                    gapped = fresh + ScoreGapStart;
                    gappedFrom = static_cast<int16_t>(j - 2);
                }
            }
            if (t[static_cast<std::size_t>(j)] != piChar) {
                curScore[static_cast<std::size_t>(j)] = Detail::kUnreachable;
                curConsec[static_cast<std::size_t>(j)] = 0;
                continue;
            }

            int best = Detail::kUnreachable;
            int16_t bestConsec = 0;
            int16_t bestParent = -1;
            const int curBonus = static_cast<int>(bonus[static_cast<std::size_t>(j)]);

            if (j >= 1 && prevScore[static_cast<std::size_t>(j - 1)] != Detail::kUnreachable) {
                int run = static_cast<int>(prevConsec[static_cast<std::size_t>(j - 1)]) + 1;
                int b = curBonus;
                const int firstBonus = static_cast<int>(bonus[static_cast<std::size_t>(j - run + 1)]);
                if (b >= BonusBoundary && b > firstBonus) {
                    run = 1;
                } else {
                    b = std::max(b, std::max(BonusConsecutive, firstBonus));
                }
                best = prevScore[static_cast<std::size_t>(j - 1)] + ScoreMatch + b;
                bestConsec = static_cast<int16_t>(run);
                bestParent = static_cast<int16_t>(j - 1);
            }

            if (gapped != Detail::kUnreachable) {
                const int candidateScore = gapped + ScoreMatch + curBonus;
                if (candidateScore > best) {
                    best = candidateScore;
                    bestConsec = 1;
                    bestParent = gappedFrom;
                }
            }

            curScore[static_cast<std::size_t>(j)] = best;
            curConsec[static_cast<std::size_t>(j)] = bestConsec;
            parent[at(i, j)] = bestParent;
        }
        std::swap(prevScore, curScore);
        std::swap(prevConsec, curConsec);
    }

    int bestScore = Detail::kUnreachable;
    int bestEnd = -1;
    for (int j = 0; j < width; ++j) {
        if (prevScore[static_cast<std::size_t>(j)] > bestScore) {
            bestScore = prevScore[static_cast<std::size_t>(j)];
            bestEnd = j;
        }
    }
    if (bestEnd < 0) {
        return std::nullopt;
    }

    FuzzyMatch result;
    result.score = bestScore;
    result.positions.resize(n);
    for (int i = n - 1, j = bestEnd; i >= 0; --i) {
        result.positions[i] = first + j;
        j = parent[at(i, j)];
    }
    return result;
}

} // namespace PhosphorShellLauncher
