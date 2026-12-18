// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/EmojiProvider.h>

#include "emojidata_p.h"
#include "fuzzyinternal_p.h"

#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>
#include <QSaveFile>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <utility>
#include <vector>

namespace {
Q_LOGGING_CATEGORY(lcEmoji, "phosphor.launcher.emoji")

constexpr qint64 kMaxStateFileBytes = 64 * 1024;

struct DecodedEmoji
{
    QString glyph;
    QString name;
    QString nameLower;
    QString shortcode;
    QString codeBody;
    QString keywords;
    QString displayKeywords;
    PhosphorShellLauncher::EmojiCategory category = PhosphorShellLauncher::EmojiCategory::Smileys;
    PhosphorShellLauncher::EmojiToneMode toneMode = PhosphorShellLauncher::EmojiToneMode::None;
};

QString formatDisplayKeywords(const QString& keywords, const QString& nameLower)
{
    const QStringList parts = keywords.split(u' ', Qt::SkipEmptyParts);
    QStringList kept;
    kept.reserve(4);
    for (const QString& part : parts) {
        if (part.size() < 3 || part == nameLower) {
            continue;
        }
        kept.append(part);
        if (kept.size() == 4) {
            break;
        }
    }
    if (kept.isEmpty()) {
        for (const QString& part : parts) {
            if (part.size() <= 1 && !part[0].isLetterOrNumber()) {
                continue;
            }
            kept.append(part);
            if (kept.size() == 4) {
                break;
            }
        }
    }
    return kept.join(QStringLiteral(" · "));
}

struct EmojiCatalogIndex
{
    std::vector<DecodedEmoji> entries;
    QHash<QString, int> byShortcode;
    std::array<std::vector<int>, 8> byCategory;

    EmojiCatalogIndex()
    {
        using namespace PhosphorShellLauncher;
        using namespace PhosphorShellLauncher::Detail;

        entries.reserve(kEmojiEntryCount);
        byShortcode.reserve(static_cast<qsizetype>(kEmojiEntryCount));

        for (std::size_t i = 0; i < kEmojiEntryCount; ++i) {
            const RawEmojiEntry& raw = kEmojiEntries[i];
            const std::string_view glyphSv = emojiPoolSlice(raw.glyphOffset, raw.glyphLength);
            const std::string_view nameSv = emojiPoolSlice(raw.nameOffset, raw.nameLength);
            const std::string_view codeSv = emojiPoolSlice(raw.shortcodeOffset, raw.shortcodeLength);
            const std::string_view kwSv = emojiPoolSlice(raw.keywordsOffset, raw.keywordsLength);

            DecodedEmoji item;
            item.glyph = QString::fromUtf8(glyphSv.data(), static_cast<qsizetype>(glyphSv.size()));
            item.name = QString::fromUtf8(nameSv.data(), static_cast<qsizetype>(nameSv.size()));
            item.nameLower = item.name.toLower();
            item.shortcode = QString::fromUtf8(codeSv.data(), static_cast<qsizetype>(codeSv.size()));
            if (item.shortcode.size() >= 2 && item.shortcode.startsWith(u':') && item.shortcode.endsWith(u':')) {
                item.codeBody = item.shortcode.mid(1, item.shortcode.size() - 2);
            } else {
                item.codeBody = item.shortcode;
            }
            item.keywords = QString::fromUtf8(kwSv.data(), static_cast<qsizetype>(kwSv.size()));
            item.displayKeywords = formatDisplayKeywords(item.keywords, item.nameLower);
            item.category = static_cast<EmojiCategory>(raw.category < 8u ? raw.category : 7u);
            item.toneMode = static_cast<EmojiToneMode>(raw.toneMode <= 2u ? raw.toneMode : 0u);

            const int idx = static_cast<int>(i);
            byShortcode.insert(item.shortcode, idx);
            byCategory[static_cast<std::size_t>(item.category)].push_back(idx);
            entries.push_back(std::move(item));
        }
    }
};

const EmojiCatalogIndex& sharedCatalog()
{
    static const EmojiCatalogIndex index;
    return index;
}

bool hasToneCapableRecent(const QStringList& recentIds)
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    for (const QString& id : recentIds) {
        const auto it = catalog.byShortcode.constFind(id);
        if (it != catalog.byShortcode.cend()
            && catalog.entries[static_cast<std::size_t>(it.value())].toneMode
                != PhosphorShellLauncher::EmojiToneMode::None) {
            return true;
        }
    }
    return false;
}

bool defaultWriteClipboard(const QString& text)
{
    if (text.isEmpty()) {
        return false;
    }
    auto* gui = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    QClipboard* clipboard = gui ? gui->clipboard() : nullptr;
    if (!clipboard) {
        return false;
    }
    clipboard->setText(text);
    return true;
}

struct ParsedEmojiQuery
{
    QString term;
    bool hasColonPrefix = false;
};

ParsedEmojiQuery parseQuery(const QString& rawQuery)
{
    const QString trimmed = rawQuery.trimmed();
    ParsedEmojiQuery parsed;
    if (trimmed.startsWith(u':')) {
        parsed.hasColonPrefix = true;
        qsizetype start = 0;
        while (start < trimmed.size() && trimmed[start] == u':') {
            ++start;
        }
        QString body = trimmed.mid(start).trimmed();
        if (body.endsWith(u':') && body.size() > 1) {
            body.chop(1);
        }
        parsed.term = body.trimmed();
    } else {
        parsed.term = trimmed;
    }
    return parsed;
}

int categoryIndexFromId(const QString& id)
{
    if (id == QLatin1String("smileys")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Smileys);
    }
    if (id == QLatin1String("people")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::People);
    }
    if (id == QLatin1String("nature")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Nature);
    }
    if (id == QLatin1String("food")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Food);
    }
    if (id == QLatin1String("travel")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Travel);
    }
    if (id == QLatin1String("activities")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Activities);
    }
    if (id == QLatin1String("objects")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Objects);
    }
    if (id == QLatin1String("symbols")) {
        return static_cast<int>(PhosphorShellLauncher::EmojiCategory::Symbols);
    }
    return -1;
}

} // namespace

namespace PhosphorShellLauncher {

using PhosphorRegistry::LauncherResult;

EmojiProvider::EmojiProvider(QObject* parent)
    : ILauncherProvider(parent)
    , m_clipboardWriter(&defaultWriteClipboard)
{
}

EmojiProvider::~EmojiProvider() = default;

QString EmojiProvider::id() const
{
    return QStringLiteral("emoji");
}

QString EmojiProvider::displayName() const
{
    return QCoreApplication::translate("PhosphorShellLauncher", "Emoji");
}

QString EmojiProvider::iconName() const
{
    return QStringLiteral("face-smile");
}

bool EmojiProvider::listsOnEmptyQuery() const
{
    return false;
}

int EmojiProvider::tone() const
{
    return m_tone;
}

void EmojiProvider::setTone(int toneIndex)
{
    const int clamped = std::clamp(toneIndex, 0, MaxToneIndex);
    if (m_tone == clamped) {
        return;
    }
    m_tone = clamped;
    saveState();

    // Refresh cached results before emitting toneChanged() so any observer
    // reading results() or searchItems() inside its slot sees the new tone.
    const RecomputeDiff diff = rebuildResults();
    const bool notifyRecent = hasToneCapableRecent(m_recentIds);

    const QPointer<EmojiProvider> selfGuard(this);
    Q_EMIT toneChanged();
    if (!selfGuard) {
        return;
    }
    if (notifyRecent) {
        Q_EMIT recentChanged();
        if (!selfGuard) {
            return;
        }
    }
    emitRecomputeDiff(diff);
}

void EmojiProvider::cycleTone()
{
    setTone((m_tone + 1) % (MaxToneIndex + 1));
}

QVariantList EmojiProvider::categories() const
{
    static const QVariantList kCategories = {
        QVariantMap{{QStringLiteral("id"), QStringLiteral("recent")},
                    {QStringLiteral("glyph"), QStringLiteral("🕒")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Recent")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("smileys")},
                    {QStringLiteral("glyph"), QStringLiteral("😊")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Smileys")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("people")},
                    {QStringLiteral("glyph"), QStringLiteral("👋")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "People")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("nature")},
                    {QStringLiteral("glyph"), QStringLiteral("🌿")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Nature")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("food")},
                    {QStringLiteral("glyph"), QStringLiteral("🍕")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Food")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("travel")},
                    {QStringLiteral("glyph"), QStringLiteral("🚀")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Travel")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("activities")},
                    {QStringLiteral("glyph"), QStringLiteral("⚽")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Activities")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("objects")},
                    {QStringLiteral("glyph"), QStringLiteral("💡")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Objects")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("symbols")},
                    {QStringLiteral("glyph"), QStringLiteral("✨")},
                    {QStringLiteral("name"), QCoreApplication::translate("PhosphorShellLauncher", "Symbols")}},
    };
    return kCategories;
}

QVariantList EmojiProvider::recentItems() const
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    QVariantList out;
    out.reserve(m_recentIds.size());
    for (const QString& shortcode : m_recentIds) {
        const auto it = catalog.byShortcode.constFind(shortcode);
        if (it != catalog.byShortcode.cend()) {
            out.append(itemMapForIndex(it.value()));
        }
    }
    return out;
}

QVariantList EmojiProvider::searchItems() const
{
    return m_searchItems;
}

int EmojiProvider::totalCount() const
{
    return catalogSize();
}

QVariantList EmojiProvider::itemsForCategory(const QString& categoryId) const
{
    const int catIdx = categoryIndexFromId(categoryId);
    if (catIdx < 0) {
        return {};
    }
    const EmojiCatalogIndex& catalog = sharedCatalog();
    const std::vector<int>& indices = catalog.byCategory[static_cast<std::size_t>(catIdx)];
    QVariantList out;
    out.reserve(static_cast<qsizetype>(indices.size()));
    for (int idx : indices) {
        out.append(itemMapForIndex(idx));
    }
    return out;
}

QString EmojiProvider::glyphWithTone(const QString& emojiId, int toneIndex) const
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    const auto it = catalog.byShortcode.constFind(emojiId);
    if (it == catalog.byShortcode.cend()) {
        return {};
    }
    const DecodedEmoji& entry = catalog.entries[static_cast<std::size_t>(it.value())];
    return applySkinTone(entry.glyph, entry.toneMode, toneIndex);
}

bool EmojiProvider::copyEmoji(const QString& emojiId)
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    const auto it = catalog.byShortcode.constFind(emojiId);
    if (it == catalog.byShortcode.cend()) {
        qCWarning(lcEmoji) << "copyEmoji: unknown emoji id" << emojiId;
        return false;
    }
    const DecodedEmoji& entry = catalog.entries[static_cast<std::size_t>(it.value())];
    const QString glyph = applySkinTone(entry.glyph, entry.toneMode, m_tone);
    const QString name = entry.name;
    const QString shortcode = entry.shortcode;

    const QPointer<EmojiProvider> selfGuard(this);
    if (!m_clipboardWriter || !m_clipboardWriter(glyph)) {
        qCWarning(lcEmoji) << "copyEmoji: clipboard writer refused" << emojiId;
        return false;
    }
    if (!selfGuard) {
        return true;
    }
    recordRecent(shortcode);
    if (!selfGuard) {
        return true;
    }
    Q_EMIT emojiCopied(glyph, name, shortcode);
    return true;
}

void EmojiProvider::setClipboardWriter(ClipboardWriter writer)
{
    m_clipboardWriter = writer ? std::move(writer) : ClipboardWriter(&defaultWriteClipboard);
}

void EmojiProvider::setStateFilePath(const QString& path)
{
    if (m_stateFilePath == path) {
        return;
    }
    m_stateFilePath = path;
    loadState();
}

QString EmojiProvider::stateFilePath() const
{
    return m_stateFilePath;
}

QStringList EmojiProvider::recentIds() const
{
    return m_recentIds;
}

void EmojiProvider::setRecentIds(const QStringList& ids)
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    QStringList sanitized;
    sanitized.reserve(std::min<qsizetype>(ids.size(), MaxRecentCount));
    for (const QString& id : ids) {
        if (sanitized.size() >= MaxRecentCount) {
            break;
        }
        if (catalog.byShortcode.contains(id) && !sanitized.contains(id)) {
            sanitized.append(id);
        }
    }
    if (m_recentIds == sanitized) {
        return;
    }
    m_recentIds = std::move(sanitized);
    saveState();
    Q_EMIT recentChanged();
}

void EmojiProvider::setMaximumInlineResults(int count)
{
    const int clamped = std::max(1, count);
    if (m_maximumInlineResults == clamped) {
        return;
    }
    m_maximumInlineResults = clamped;
    recompute();
}

int EmojiProvider::maximumInlineResults() const
{
    return m_maximumInlineResults;
}

void EmojiProvider::setMaximumGridResults(int count)
{
    const int clamped = std::max(1, count);
    if (m_maximumGridResults == clamped) {
        return;
    }
    m_maximumGridResults = clamped;
    recompute();
}

int EmojiProvider::maximumGridResults() const
{
    return m_maximumGridResults;
}

int EmojiProvider::catalogSize()
{
    return static_cast<int>(Detail::kEmojiEntryCount);
}

std::optional<EmojiEntry> EmojiProvider::entryAt(int index)
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    if (index < 0 || static_cast<std::size_t>(index) >= catalog.entries.size()) {
        return std::nullopt;
    }
    const DecodedEmoji& d = catalog.entries[static_cast<std::size_t>(index)];
    return EmojiEntry{d.glyph, d.name, d.shortcode, d.keywords, d.category, d.toneMode};
}

std::optional<EmojiEntry> EmojiProvider::findByShortcode(QStringView shortcode)
{
    const EmojiCatalogIndex& catalog = sharedCatalog();
    QString key = shortcode.toString();
    if (!key.startsWith(u':')) {
        key.prepend(u':');
    }
    if (!key.endsWith(u':')) {
        key.append(u':');
    }
    const auto it = catalog.byShortcode.constFind(key);
    if (it == catalog.byShortcode.cend()) {
        return std::nullopt;
    }
    return entryAt(it.value());
}

QString EmojiProvider::categoryId(EmojiCategory category)
{
    switch (category) {
    case EmojiCategory::Smileys:
        return QStringLiteral("smileys");
    case EmojiCategory::People:
        return QStringLiteral("people");
    case EmojiCategory::Nature:
        return QStringLiteral("nature");
    case EmojiCategory::Food:
        return QStringLiteral("food");
    case EmojiCategory::Travel:
        return QStringLiteral("travel");
    case EmojiCategory::Activities:
        return QStringLiteral("activities");
    case EmojiCategory::Objects:
        return QStringLiteral("objects");
    case EmojiCategory::Symbols:
        return QStringLiteral("symbols");
    }
    return QStringLiteral("symbols");
}

QString EmojiProvider::applySkinTone(QStringView baseGlyph, EmojiToneMode mode, int toneIndex)
{
    if (mode == EmojiToneMode::None || toneIndex <= 0 || toneIndex > MaxToneIndex || baseGlyph.isEmpty()) {
        return baseGlyph.toString();
    }

    // Fitzpatrick modifiers U+1F3FB..U+1F3FF as a UTF-16 surrogate pair.
    const QChar modifier[2] = {QChar(0xD83C), QChar(static_cast<char16_t>(0xDFFB + (toneIndex - 1)))};
    const QStringView modifierView(modifier, 2);

    // Advance past the first Unicode scalar value (1 code unit for BMP, 2 for
    // supplementary plane), replacing an immediately following VS16 (U+FE0F)
    // as required by Unicode UTS #51 emoji modifier sequences.
    qsizetype firstCpLen = 1;
    if (baseGlyph.size() >= 2 && baseGlyph[0].isHighSurrogate() && baseGlyph[1].isLowSurrogate()) {
        firstCpLen = 2;
    }
    qsizetype restStart = firstCpLen;
    if (restStart < baseGlyph.size() && baseGlyph[restStart] == QChar(0xFE0F)) {
        ++restStart;
    }
    qsizetype restEnd = baseGlyph.size();
    if (mode == EmojiToneMode::Dual && restEnd > restStart && baseGlyph[restEnd - 1] == QChar(0xFE0F)) {
        --restEnd;
    }

    const bool appendSecondTone = (mode == EmojiToneMode::Dual && restEnd > restStart);
    QString out;
    out.reserve(firstCpLen + (restEnd - restStart) + (appendSecondTone ? 4 : 2));
    out.append(baseGlyph.left(firstCpLen));
    out.append(modifierView);
    out.append(baseGlyph.mid(restStart, restEnd - restStart));
    if (appendSecondTone) {
        out.append(modifierView);
    }
    return out;
}

void EmojiProvider::setQuery(const QString& query)
{
    if (m_query == query) {
        return;
    }
    m_query = query;
    recompute();
}

QList<LauncherResult> EmojiProvider::results() const
{
    return m_results;
}

bool EmojiProvider::activate(const QString& resultId, Activation activation)
{
    if (activation != Activation::Primary) {
        return false;
    }
    const bool offered = std::any_of(m_results.cbegin(), m_results.cend(), [&resultId](const LauncherResult& r) {
        return r.id == resultId;
    });
    if (!offered) {
        qCWarning(lcEmoji) << "activate: unknown or unoffered emoji result" << resultId;
        return false;
    }
    return copyEmoji(resultId);
}

EmojiProvider::RecomputeDiff EmojiProvider::rebuildResults()
{
    const QList<LauncherResult> previousResults = std::move(m_results);
    const QVariantList previousSearch = std::move(m_searchItems);
    m_results.clear();
    m_searchItems.clear();

    const ParsedEmojiQuery parsed = parseQuery(m_query);
    if (!parsed.term.isEmpty() && parsed.term.size() <= Detail::kMaxCandidateChars) {
        const EmojiCatalogIndex& catalog = sharedCatalog();
        const bool smartCase = FuzzyMatcher::patternIsCaseSensitive(parsed.term);
        const Detail::PreparedPattern prepared(parsed.term, smartCase);
        const QString termLower = parsed.term.toLower();
        const int perfect = FuzzyMatcher::perfectScore(static_cast<int>(parsed.term.size()));

        struct ScoredEmoji
        {
            int catalogIndex = 0;
            int score = 0;
            // Higher tier wins on equal score: 3=exact, 2=prefix, 1=name/code, 0=keyword.
            uint8_t tier = 0;
            int nameLength = 0;
        };

        std::array<std::byte, 16384> scratchBuf;
        std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
        std::pmr::vector<ScoredEmoji> scored(&arena);
        scored.reserve(128);

        constexpr int kMinScore = std::numeric_limits<int>::min();

        for (std::size_t i = 0; i < catalog.entries.size(); ++i) {
            const DecodedEmoji& entry = catalog.entries[i];

            const auto nameMatch = Detail::matchScorePrepared(prepared, entry.name);
            const auto codeMatch = Detail::matchScorePrepared(prepared, entry.codeBody);
            const auto kwMatch = Detail::matchScorePrepared(prepared, entry.keywords);
            if (!nameMatch && !codeMatch && !kwMatch) {
                continue;
            }

            const bool exact = (entry.nameLower == termLower || entry.codeBody == termLower);
            const bool prefix = !exact && (nameMatch || codeMatch)
                && (entry.nameLower.startsWith(termLower) || entry.codeBody.startsWith(termLower));

            int finalScore = 0;
            uint8_t tier = 0;
            if (exact) {
                finalScore = perfect;
                tier = 3;
            } else if (prefix) {
                const int best = std::max(nameMatch.value_or(kMinScore), codeMatch.value_or(kMinScore));
                finalScore = std::min(perfect - 2, best - 2);
                tier = 2;
            } else if (nameMatch || codeMatch) {
                const int best = std::max(nameMatch.value_or(kMinScore), codeMatch.value_or(kMinScore));
                finalScore = std::min(perfect - 6, best - 8);
                tier = 1;
            } else {
                // Keyword-only match carries a secondary-field penalty matching AppsProvider.
                finalScore = std::min(perfect - 16, *kwMatch - 20);
                tier = 0;
            }

            scored.push_back(ScoredEmoji{static_cast<int>(i), finalScore, tier, static_cast<int>(entry.name.size())});
        }

        const auto cmp = [](const ScoredEmoji& a, const ScoredEmoji& b) {
            if (a.score != b.score) {
                return a.score > b.score;
            }
            if (a.tier != b.tier) {
                return a.tier > b.tier;
            }
            if (a.nameLength != b.nameLength) {
                return a.nameLength < b.nameLength;
            }
            return a.catalogIndex < b.catalogIndex;
        };

        const std::size_t gridLimit = static_cast<std::size_t>(m_maximumGridResults);
        if (scored.size() > gridLimit) {
            std::partial_sort(scored.begin(), scored.begin() + static_cast<std::ptrdiff_t>(gridLimit), scored.end(),
                              cmp);
            scored.resize(gridLimit);
        } else {
            std::sort(scored.begin(), scored.end(), cmp);
        }

        m_searchItems.reserve(static_cast<qsizetype>(scored.size()));
        for (const ScoredEmoji& item : scored) {
            m_searchItems.append(itemMapForIndex(item.catalogIndex));
        }

        const std::size_t rowLimit = parsed.hasColonPrefix
            ? scored.size()
            : std::min<std::size_t>(scored.size(), static_cast<std::size_t>(m_maximumInlineResults));
        const QString copyLabel = QCoreApplication::translate("PhosphorShellLauncher", "Copy");
        m_results.reserve(static_cast<qsizetype>(rowLimit));
        for (std::size_t i = 0; i < rowLimit; ++i) {
            const ScoredEmoji& s = scored[i];
            const DecodedEmoji& entry = catalog.entries[static_cast<std::size_t>(s.catalogIndex)];
            LauncherResult r;
            r.id = entry.shortcode;
            r.title = entry.name;
            r.subtitle = entry.shortcode;
            // The launcher surface renders emoji rows with Text.NativeRendering
            // directly from iconName when providerId == "emoji".
            r.iconName = applySkinTone(entry.glyph, entry.toneMode, m_tone);
            r.score = s.score;
            r.primaryActionLabel = copyLabel;
            m_results.append(std::move(r));
        }
    }

    return RecomputeDiff{m_searchItems != previousSearch, m_results != previousResults};
}

void EmojiProvider::emitRecomputeDiff(RecomputeDiff diff)
{
    const QPointer<EmojiProvider> selfGuard(this);
    if (diff.searchChanged) {
        Q_EMIT searchItemsChanged();
        if (!selfGuard) {
            return;
        }
    }
    if (diff.resultsChanged) {
        Q_EMIT resultsChanged();
    }
}

void EmojiProvider::recompute()
{
    emitRecomputeDiff(rebuildResults());
}

QVariantMap EmojiProvider::itemMapForIndex(int catalogIndex) const
{
    const DecodedEmoji& entry = sharedCatalog().entries[static_cast<std::size_t>(catalogIndex)];
    QVariantMap map;
    map.insert(QStringLiteral("id"), entry.shortcode);
    map.insert(QStringLiteral("glyph"), applySkinTone(entry.glyph, entry.toneMode, m_tone));
    map.insert(QStringLiteral("baseGlyph"), entry.glyph);
    map.insert(QStringLiteral("name"), entry.name);
    map.insert(QStringLiteral("shortcode"), entry.shortcode);
    map.insert(QStringLiteral("keywords"), entry.keywords);
    map.insert(QStringLiteral("displayKeywords"), entry.displayKeywords);
    map.insert(QStringLiteral("category"), categoryId(entry.category));
    map.insert(QStringLiteral("supportsSkinTone"), entry.toneMode != EmojiToneMode::None);
    return map;
}

void EmojiProvider::recordRecent(const QString& shortcode)
{
    const int existing = m_recentIds.indexOf(shortcode);
    if (existing == 0) {
        return;
    }
    if (existing > 0) {
        m_recentIds.removeAt(existing);
    }
    m_recentIds.prepend(shortcode);
    while (m_recentIds.size() > MaxRecentCount) {
        m_recentIds.removeLast();
    }
    saveState();
    Q_EMIT recentChanged();
}

void EmojiProvider::loadState()
{
    if (m_stateFilePath.isEmpty()) {
        return;
    }
    const QFileInfo info(m_stateFilePath);
    if (!info.exists()) {
        return;
    }
    if (!info.isFile()) {
        qCWarning(lcEmoji) << "loadState: not a regular file" << m_stateFilePath;
        return;
    }
    QFile file(m_stateFilePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcEmoji) << "loadState: could not open" << m_stateFilePath << file.errorString();
        return;
    }
    if (file.isSequential() || file.size() > kMaxStateFileBytes) {
        qCWarning(lcEmoji) << "loadState: refusing oversized or non-seekable state file" << m_stateFilePath;
        return;
    }
    const QByteArray payload = file.read(kMaxStateFileBytes + 1);
    if (payload.size() > kMaxStateFileBytes) {
        qCWarning(lcEmoji) << "loadState: state file exceeds size limit" << m_stateFilePath;
        return;
    }
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(lcEmoji) << "loadState: invalid JSON in" << m_stateFilePath << err.errorString();
        return;
    }
    const QJsonObject obj = doc.object();
    const int loadedTone = std::clamp(obj.value(QLatin1String("tone")).toInt(0), 0, MaxToneIndex);
    const EmojiCatalogIndex& catalog = sharedCatalog();
    QStringList loadedRecent;
    const QJsonArray arr = obj.value(QLatin1String("recent")).toArray();
    loadedRecent.reserve(std::min<qsizetype>(arr.size(), MaxRecentCount));
    for (const QJsonValue& val : arr) {
        if (loadedRecent.size() >= MaxRecentCount) {
            break;
        }
        const QString id = val.toString();
        if (catalog.byShortcode.contains(id) && !loadedRecent.contains(id)) {
            loadedRecent.append(id);
        }
    }

    const bool toneDidChange = (m_tone != loadedTone);
    const bool recentDidChange = (m_recentIds != loadedRecent);
    m_tone = loadedTone;
    m_recentIds = std::move(loadedRecent);

    const RecomputeDiff diff = toneDidChange ? rebuildResults() : RecomputeDiff{};
    const bool notifyRecent = recentDidChange || (toneDidChange && hasToneCapableRecent(m_recentIds));

    const QPointer<EmojiProvider> selfGuard(this);
    if (toneDidChange) {
        Q_EMIT toneChanged();
        if (!selfGuard) {
            return;
        }
    }
    if (notifyRecent) {
        Q_EMIT recentChanged();
        if (!selfGuard) {
            return;
        }
    }
    if (toneDidChange) {
        emitRecomputeDiff(diff);
    }
}

void EmojiProvider::saveState() const
{
    if (m_stateFilePath.isEmpty()) {
        return;
    }
    const QFileInfo info(m_stateFilePath);
    if (!QDir().mkpath(info.absolutePath())) {
        qCWarning(lcEmoji) << "saveState: could not create directory" << info.absolutePath();
        return;
    }
    QJsonObject obj;
    obj.insert(QLatin1String("tone"), m_tone);
    QJsonArray arr;
    for (const QString& id : m_recentIds) {
        arr.append(id);
    }
    obj.insert(QLatin1String("recent"), arr);

    QSaveFile out(m_stateFilePath);
    if (!out.open(QIODevice::WriteOnly)) {
        qCWarning(lcEmoji) << "saveState: could not open" << m_stateFilePath << out.errorString();
        return;
    }
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        qCWarning(lcEmoji) << "saveState: short write to" << m_stateFilePath << out.errorString();
        return;
    }
    if (!out.commit()) {
        qCWarning(lcEmoji) << "saveState: failed to commit" << m_stateFilePath << out.errorString();
    }
}

} // namespace PhosphorShellLauncher
