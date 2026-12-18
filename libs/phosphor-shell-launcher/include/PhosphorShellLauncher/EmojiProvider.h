// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <PhosphorRegistry/ILauncherProvider.h>
#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVariantList>

#include <cstdint>
#include <functional>
#include <optional>

namespace PhosphorShellLauncher {

enum class EmojiCategory : uint8_t {
    Smileys = 0,
    People,
    Nature,
    Food,
    Travel,
    Activities,
    Objects,
    Symbols,
};

enum class EmojiToneMode : uint8_t {
    None = 0,
    Single,
    Dual,
};

struct PHOSPHORSHELLLAUNCHER_EXPORT EmojiEntry
{
    QString glyph;
    QString name;
    QString shortcode;
    QString keywords;
    EmojiCategory category = EmojiCategory::Smileys;
    EmojiToneMode toneMode = EmojiToneMode::None;

    [[nodiscard]] bool supportsSkinTone() const
    {
        return toneMode != EmojiToneMode::None;
    }

    [[nodiscard]] bool operator==(const EmojiEntry& other) const = default;
};

// CLDR RGI emoji provider for the launcher.
//
// In general "All" mode, non-empty queries return ranked inline emoji rows
// beside applications and windows (using the shared FuzzyMatcher score scale).
// Typing a leading colon (":fire") or selecting the "emoji" filter opens the
// full category browse and search grid backed by this provider's QML properties.
//
// Activation writes the tone-adjusted UTF-8 glyph through a configurable
// clipboard writer callback (defaulting to QGuiApplication::clipboard() when a
// GUI application is present), updates the MRU recent list, persists optional
// state to disk, and emits emojiCopied().
class PHOSPHORSHELLLAUNCHER_EXPORT EmojiProvider : public PhosphorRegistry::ILauncherProvider
{
    Q_OBJECT
    Q_PROPERTY(int tone READ tone WRITE setTone NOTIFY toneChanged)
    Q_PROPERTY(QVariantList categories READ categories CONSTANT)
    Q_PROPERTY(QVariantList recentItems READ recentItems NOTIFY recentChanged)
    Q_PROPERTY(QVariantList searchItems READ searchItems NOTIFY searchItemsChanged)
    Q_PROPERTY(int totalCount READ totalCount CONSTANT)

public:
    using ClipboardWriter = std::function<bool(const QString&)>;

    static constexpr int MaxToneIndex = 5;
    static constexpr int MaxRecentCount = 16;

    explicit EmojiProvider(QObject* parent = nullptr);
    ~EmojiProvider() override;

    [[nodiscard]] QString id() const override;
    [[nodiscard]] QString displayName() const override;
    [[nodiscard]] QString iconName() const override;
    [[nodiscard]] bool listsOnEmptyQuery() const override;

    void setQuery(const QString& query) override;
    [[nodiscard]] QList<PhosphorRegistry::LauncherResult> results() const override;
    [[nodiscard]] bool activate(const QString& resultId, Activation activation) override;

    [[nodiscard]] int tone() const;
    void setTone(int toneIndex);
    Q_INVOKABLE void cycleTone();

    [[nodiscard]] QVariantList categories() const;
    [[nodiscard]] QVariantList recentItems() const;
    [[nodiscard]] QVariantList searchItems() const;
    [[nodiscard]] int totalCount() const;

    [[nodiscard]] Q_INVOKABLE QVariantList itemsForCategory(const QString& categoryId) const;
    [[nodiscard]] Q_INVOKABLE QString glyphWithTone(const QString& emojiId, int toneIndex) const;
    [[nodiscard]] Q_INVOKABLE bool copyEmoji(const QString& emojiId);

    void setClipboardWriter(ClipboardWriter writer);

    void setStateFilePath(const QString& path);
    [[nodiscard]] QString stateFilePath() const;

    [[nodiscard]] QStringList recentIds() const;
    void setRecentIds(const QStringList& ids);

    void setMaximumInlineResults(int count);
    [[nodiscard]] int maximumInlineResults() const;

    void setMaximumGridResults(int count);
    [[nodiscard]] int maximumGridResults() const;

    // Static access to the packed CLDR RGI base emoji catalog.
    [[nodiscard]] static int catalogSize();
    [[nodiscard]] static std::optional<EmojiEntry> entryAt(int index);
    [[nodiscard]] static std::optional<EmojiEntry> findByShortcode(QStringView shortcode);
    [[nodiscard]] static QString categoryId(EmojiCategory category);
    [[nodiscard]] static QString applySkinTone(QStringView baseGlyph, EmojiToneMode mode, int toneIndex);

Q_SIGNALS:
    void toneChanged();
    void recentChanged();
    void searchItemsChanged();
    void emojiCopied(const QString& glyph, const QString& name, const QString& shortcode);

private:
    struct RecomputeDiff
    {
        bool searchChanged = false;
        bool resultsChanged = false;
    };

    RecomputeDiff rebuildResults();
    void emitRecomputeDiff(RecomputeDiff diff);
    void recompute();
    void loadState();
    void saveState() const;
    void recordRecent(const QString& shortcode);
    [[nodiscard]] QVariantMap itemMapForIndex(int catalogIndex) const;

    QString m_query;
    QList<PhosphorRegistry::LauncherResult> m_results;
    QVariantList m_searchItems;
    QStringList m_recentIds;
    QString m_stateFilePath;
    ClipboardWriter m_clipboardWriter;
    int m_tone = 0;
    int m_maximumInlineResults = 6;
    int m_maximumGridResults = 64;
};

} // namespace PhosphorShellLauncher
