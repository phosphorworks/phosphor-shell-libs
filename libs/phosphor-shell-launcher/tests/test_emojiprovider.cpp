// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorRegistry/ILauncherProvider.h>
#include <PhosphorShellLauncher/EmojiProvider.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>
#include <PhosphorShellLauncher/LauncherModel.h>

#include <QDir>
#include <QFile>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

using PhosphorRegistry::ILauncherProvider;
using PhosphorRegistry::LauncherResult;
using PhosphorShellLauncher::EmojiCategory;
using PhosphorShellLauncher::EmojiEntry;
using PhosphorShellLauncher::EmojiProvider;
using PhosphorShellLauncher::EmojiToneMode;
using PhosphorShellLauncher::FuzzyMatcher;
using PhosphorShellLauncher::LauncherModel;
using Activation = ILauncherProvider::Activation;

namespace {

class StubAppsProvider : public ILauncherProvider
{
    Q_OBJECT

public:
    explicit StubAppsProvider(QObject* parent = nullptr)
        : ILauncherProvider(parent)
    {
    }

    QString id() const override
    {
        return QStringLiteral("apps");
    }

    QString displayName() const override
    {
        return QStringLiteral("Applications");
    }

    QString iconName() const override
    {
        return QStringLiteral("applications-all");
    }

    void setQuery(const QString& query) override
    {
        m_results.clear();
        if (!query.isEmpty()) {
            const auto score = FuzzyMatcher::matchScore(query, QStringLiteral("Firefox"));
            if (score) {
                LauncherResult r;
                r.id = QStringLiteral("firefox");
                r.title = QStringLiteral("Firefox");
                r.subtitle = QStringLiteral("Web Browser");
                r.iconName = QStringLiteral("firefox");
                r.score = *score;
                r.primaryActionLabel = QStringLiteral("Open");
                m_results.append(std::move(r));
            }
        }
        Q_EMIT resultsChanged();
    }

    QList<LauncherResult> results() const override
    {
        return m_results;
    }

    bool activate(const QString&, Activation) override
    {
        return true;
    }

private:
    QList<LauncherResult> m_results;
};

} // namespace

class EmojiProviderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void catalogIntegrityAndCategories();
    void colonPrefixAndInlineSearchRanking();
    void keywordSearchMatchesCldrAnnotations();
    void emptyAndBareColonQueries();
    void fitzpatrickSkinToneGeneration();
    void toneCyclingUpdatesResultsAndRecent();
    void copyEmojiUpdatesRecentAndCallsWriter();
    void failedClipboardWriterDoesNotRecordRecent();
    void statePersistenceRoundTrip();
    void oversizedStateFileIsRejected();
    void toneChangeUpdatesCachesBeforeSignalAndFiltersRecentSignal();
    void oversizedQueryBailsOutCleanly();
    void launcherModelIntegration();
};

void EmojiProviderTest::catalogIntegrityAndCategories()
{
    const int total = EmojiProvider::catalogSize();
    QVERIFY2(total >= 1800 && total <= 2000, qPrintable(QStringLiteral("Unexpected catalog size: %1").arg(total)));

    EmojiProvider provider;
    QCOMPARE(provider.id(), QStringLiteral("emoji"));
    QCOMPARE(provider.displayName(), QStringLiteral("Emoji"));
    QVERIFY(!provider.listsOnEmptyQuery());
    QCOMPARE(provider.totalCount(), total);

    const QVariantList cats = provider.categories();
    QCOMPARE(cats.size(), 9);
    QCOMPARE(cats.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("recent"));

    QSet<QString> seenCodes;
    int toneCapableCount = 0;
    int dualToneCount = 0;
    for (int i = 0; i < total; ++i) {
        const auto entry = EmojiProvider::entryAt(i);
        QVERIFY(entry.has_value());
        QVERIFY(!entry->glyph.isEmpty());
        QVERIFY(!entry->name.isEmpty());
        QVERIFY(entry->shortcode.startsWith(u':') && entry->shortcode.endsWith(u':'));
        QVERIFY2(!seenCodes.contains(entry->shortcode),
                 qPrintable(QStringLiteral("Duplicate shortcode: %1").arg(entry->shortcode)));
        seenCodes.insert(entry->shortcode);
        if (entry->supportsSkinTone()) {
            ++toneCapableCount;
        }
        if (entry->toneMode == EmojiToneMode::Dual) {
            ++dualToneCount;
        }
    }
    QVERIFY(toneCapableCount >= 300);
    QVERIFY(dualToneCount >= 7);

    int categorySum = 0;
    const QStringList categoryIds = {
        QStringLiteral("smileys"), QStringLiteral("people"),     QStringLiteral("nature"),  QStringLiteral("food"),
        QStringLiteral("travel"),  QStringLiteral("activities"), QStringLiteral("objects"), QStringLiteral("symbols"),
    };
    for (const QString& cid : categoryIds) {
        const QVariantList items = provider.itemsForCategory(cid);
        QVERIFY2(!items.isEmpty(), qPrintable(QStringLiteral("Empty category: %1").arg(cid)));
        categorySum += static_cast<int>(items.size());
    }
    QCOMPARE(categorySum, total);
    QVERIFY(provider.itemsForCategory(QStringLiteral("nonexistent")).isEmpty());
}

void EmojiProviderTest::colonPrefixAndInlineSearchRanking()
{
    EmojiProvider provider;
    provider.setMaximumInlineResults(4);
    provider.setMaximumGridResults(24);

    // Colon query: :fire ranks Fire first and returns full grid results.
    provider.setQuery(QStringLiteral(":fire"));
    const QList<LauncherResult> colonResults = provider.results();
    QVERIFY(colonResults.size() > 4);
    QCOMPARE(colonResults.first().id, QStringLiteral(":fire:"));
    QCOMPARE(colonResults.first().title, QStringLiteral("Fire"));
    QCOMPARE(colonResults.first().subtitle, QStringLiteral(":fire:"));
    QCOMPARE(colonResults.first().iconName, QStringLiteral("🔥"));
    QCOMPARE(colonResults.first().primaryActionLabel, QStringLiteral("Copy"));
    QVERIFY(!colonResults.first().hasAlternateAction());

    // Exact shortcode :heart ranks Red heart first.
    provider.setQuery(QStringLiteral(":heart"));
    QVERIFY(!provider.results().isEmpty());
    QCOMPARE(provider.results().first().id, QStringLiteral(":heart:"));
    QCOMPARE(provider.results().first().iconName, QStringLiteral("❤️"));

    // General (non-colon) query caps inline rows to maximumInlineResults while
    // searchItems carries the full grid matches.
    provider.setQuery(QStringLiteral("fire"));
    QCOMPARE(provider.results().size(), 4);
    QCOMPARE(provider.results().first().id, QStringLiteral(":fire:"));
    QVERIFY(provider.searchItems().size() > 4);

    // Unmatched query yields empty lists cleanly.
    provider.setQuery(QStringLiteral(":qwertyuiopxyz"));
    QVERIFY(provider.results().isEmpty());
    QVERIFY(provider.searchItems().isEmpty());
}

void EmojiProviderTest::keywordSearchMatchesCldrAnnotations()
{
    EmojiProvider provider;
    provider.setQuery(QStringLiteral(":flame"));
    const QList<LauncherResult> results = provider.results();
    QVERIFY(!results.isEmpty());
    const bool foundFire = std::any_of(results.cbegin(), results.cend(), [](const LauncherResult& r) {
        return r.id == QLatin1String(":fire:");
    });
    QVERIFY2(foundFire, "Keyword 'flame' should match :fire:");
}

void EmojiProviderTest::emptyAndBareColonQueries()
{
    EmojiProvider provider;
    provider.setQuery(QString());
    QVERIFY(provider.results().isEmpty());
    QVERIFY(provider.searchItems().isEmpty());

    provider.setQuery(QStringLiteral(":"));
    QVERIFY(provider.results().isEmpty());
    QVERIFY(provider.searchItems().isEmpty());

    provider.setQuery(QStringLiteral("  :  "));
    QVERIFY(provider.results().isEmpty());
    QVERIFY(provider.searchItems().isEmpty());
}

void EmojiProviderTest::fitzpatrickSkinToneGeneration()
{
    // Non-tone emoji stays unchanged for all tone indices.
    const auto fire = EmojiProvider::findByShortcode(u":fire:");
    QVERIFY(fire.has_value());
    QVERIFY(!fire->supportsSkinTone());
    QCOMPARE(EmojiProvider::applySkinTone(fire->glyph, fire->toneMode, 3), QStringLiteral("🔥"));

    // Standard supplementary-plane single-tone emoji.
    const auto wave = EmojiProvider::findByShortcode(u":wave:");
    QVERIFY(wave.has_value());
    QCOMPARE(wave->toneMode, EmojiToneMode::Single);
    QCOMPARE(EmojiProvider::applySkinTone(wave->glyph, wave->toneMode, 0), QStringLiteral("👋"));
    QCOMPARE(EmojiProvider::applySkinTone(wave->glyph, wave->toneMode, 1), QStringLiteral("👋🏻"));
    QCOMPARE(EmojiProvider::applySkinTone(wave->glyph, wave->toneMode, 3), QStringLiteral("👋🏽"));
    QCOMPARE(EmojiProvider::applySkinTone(wave->glyph, wave->toneMode, 5), QStringLiteral("👋🏿"));

    // BMP single-tone emoji (1 UTF-16 code unit base).
    const auto raisedHand = EmojiProvider::findByShortcode(u":raised_hand:");
    QVERIFY(raisedHand.has_value());
    QCOMPARE(EmojiProvider::applySkinTone(raisedHand->glyph, raisedHand->toneMode, 2), QStringLiteral("✋🏼"));

    // Base with trailing VS16 (U+FE0F) must strip VS16 before appending modifier.
    const auto splayed = EmojiProvider::findByShortcode(u":raised_hand_with_fingers_splayed:");
    QVERIFY(splayed.has_value());
    QCOMPARE(EmojiProvider::applySkinTone(splayed->glyph, splayed->toneMode, 1), QStringLiteral("🖐🏻"));
    QVERIFY(!EmojiProvider::applySkinTone(splayed->glyph, splayed->toneMode, 1).contains(QChar(0xFE0F)));

    // BMP base with VS16 (U+261D U+FE0F).
    const auto pointUp = EmojiProvider::findByShortcode(u":point_up:");
    QVERIFY(pointUp.has_value());
    QCOMPARE(EmojiProvider::applySkinTone(pointUp->glyph, pointUp->toneMode, 4), QStringLiteral("☝🏾"));

    // ZWJ sequence with VS16 on first code point (detective: U+1F575 U+FE0F U+200D U+2642 U+FE0F).
    const QString detective = QStringLiteral("🕵️‍♂️");
    QCOMPARE(EmojiProvider::applySkinTone(detective, EmojiToneMode::Single, 1), QStringLiteral("🕵🏻‍♂️"));

    // Dual-tone ZWJ sequence (people holding hands).
    const QString holdingHands = QStringLiteral("🧑‍🤝‍🧑");
    QCOMPARE(EmojiProvider::applySkinTone(holdingHands, EmojiToneMode::Dual, 3),
             QStringLiteral("🧑🏽‍🤝‍🧑🏽"));

    // Dual-tone with trailing VS16 strips trailing VS16 before appending the second tone.
    const QString dualTrailingVs16 = QStringLiteral("🧑\u200D🤝\u200D🧑\uFE0F");
    QCOMPARE(EmojiProvider::applySkinTone(dualTrailingVs16, EmojiToneMode::Dual, 2),
             QStringLiteral("🧑🏼‍🤝‍🧑🏼"));

    // Single-scalar input marked Dual must not emit two adjacent modifiers.
    QCOMPARE(EmojiProvider::applySkinTone(QStringLiteral("👋"), EmojiToneMode::Dual, 1), QStringLiteral("👋🏻"));
    QCOMPARE(EmojiProvider::applySkinTone(QStringLiteral("🖐️"), EmojiToneMode::Dual, 1), QStringLiteral("🖐🏻"));
}

void EmojiProviderTest::toneCyclingUpdatesResultsAndRecent()
{
    EmojiProvider provider;
    QStringList copied;
    provider.setClipboardWriter([&copied](const QString& text) {
        copied.append(text);
        return true;
    });

    provider.setQuery(QStringLiteral(":wave"));
    QVERIFY(!provider.results().isEmpty());
    QCOMPARE(provider.results().first().iconName, QStringLiteral("👋"));

    QSignalSpy toneSpy(&provider, &EmojiProvider::toneChanged);
    provider.cycleTone();
    QCOMPARE(provider.tone(), 1);
    QCOMPARE(toneSpy.count(), 1);
    QVERIFY(!provider.results().isEmpty());
    QCOMPARE(provider.results().first().iconName, QStringLiteral("👋🏻"));
    QCOMPARE(provider.glyphWithTone(QStringLiteral(":wave:"), 4), QStringLiteral("👋🏾"));

    for (int i = 0; i < 5; ++i) {
        provider.cycleTone();
    }
    QCOMPARE(provider.tone(), 0);
    QVERIFY(!provider.results().isEmpty());
    QCOMPARE(provider.results().first().iconName, QStringLiteral("👋"));
}

void EmojiProviderTest::copyEmojiUpdatesRecentAndCallsWriter()
{
    EmojiProvider provider;
    QStringList copied;
    provider.setClipboardWriter([&copied](const QString& text) {
        copied.append(text);
        return true;
    });
    provider.setTone(3);

    QSignalSpy copiedSpy(&provider, &EmojiProvider::emojiCopied);
    QSignalSpy recentSpy(&provider, &EmojiProvider::recentChanged);

    QVERIFY(provider.copyEmoji(QStringLiteral(":wave:")));
    QCOMPARE(copied, QStringList{QStringLiteral("👋🏽")});
    QCOMPARE(copiedSpy.count(), 1);
    QCOMPARE(copiedSpy.first().at(0).toString(), QStringLiteral("👋🏽"));
    QCOMPARE(copiedSpy.first().at(1).toString(), QStringLiteral("Waving hand"));
    QCOMPARE(copiedSpy.first().at(2).toString(), QStringLiteral(":wave:"));
    QCOMPARE(recentSpy.count(), 1);
    QCOMPARE(provider.recentIds(), QStringList{QStringLiteral(":wave:")});

    QVERIFY(provider.copyEmoji(QStringLiteral(":fire:")));
    QCOMPARE(provider.recentIds(), (QStringList{QStringLiteral(":fire:"), QStringLiteral(":wave:")}));

    // Re-copying moves an existing entry to the front without duplicating it.
    QVERIFY(provider.copyEmoji(QStringLiteral(":wave:")));
    QCOMPARE(provider.recentIds(), (QStringList{QStringLiteral(":wave:"), QStringLiteral(":fire:")}));

    // Cap at MaxRecentCount.
    for (int i = 0; i < EmojiProvider::MaxRecentCount + 5; ++i) {
        const auto entry = EmojiProvider::entryAt(i);
        QVERIFY(entry.has_value());
        QVERIFY(provider.copyEmoji(entry->shortcode));
    }
    QCOMPARE(provider.recentIds().size(), EmojiProvider::MaxRecentCount);

    // Unknown shortcode is refused.
    QVERIFY(!provider.copyEmoji(QStringLiteral(":not_a_real_emoji:")));

    // Alternate activation is refused. Primary on an offered row succeeds.
    provider.setQuery(QStringLiteral(":fire"));
    QVERIFY(!provider.activate(QStringLiteral(":fire:"), Activation::Alternate));
    QVERIFY(provider.activate(QStringLiteral(":fire:"), Activation::Primary));
    QVERIFY(!provider.activate(QStringLiteral(":wave:"), Activation::Primary));
}

void EmojiProviderTest::failedClipboardWriterDoesNotRecordRecent()
{
    EmojiProvider provider;
    provider.setClipboardWriter([](const QString&) {
        return false;
    });

    QSignalSpy copiedSpy(&provider, &EmojiProvider::emojiCopied);
    QVERIFY(!provider.copyEmoji(QStringLiteral(":fire:")));
    QCOMPARE(copiedSpy.count(), 0);
    QVERIFY(provider.recentIds().isEmpty());
}

void EmojiProviderTest::statePersistenceRoundTrip()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString statePath = tempDir.filePath(QStringLiteral("nested/emoji-state.json"));

    {
        EmojiProvider writer;
        writer.setClipboardWriter([](const QString&) {
            return true;
        });
        writer.setStateFilePath(statePath);
        writer.setTone(4);
        QVERIFY(writer.copyEmoji(QStringLiteral(":fire:")));
        QVERIFY(writer.copyEmoji(QStringLiteral(":wave:")));
    }

    QVERIFY(QFile::exists(statePath));

    EmojiProvider reader;
    reader.setStateFilePath(statePath);
    QCOMPARE(reader.tone(), 4);
    QCOMPARE(reader.recentIds(), (QStringList{QStringLiteral(":wave:"), QStringLiteral(":fire:")}));
    QCOMPARE(reader.recentItems().size(), 2);
    QCOMPARE(reader.recentItems().first().toMap().value(QStringLiteral("glyph")).toString(), QStringLiteral("👋🏾"));
}

void EmojiProviderTest::oversizedStateFileIsRejected()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString statePath = tempDir.filePath(QStringLiteral("oversized.json"));

    QFile file(statePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    // Exceed kMaxStateFileBytes (64 KiB).
    QByteArray big(70 * 1024, ' ');
    big.prepend("{\"tone\":3,\"recent\":[\":fire:\"]}");
    QCOMPARE(file.write(big), big.size());
    file.close();

    EmojiProvider provider;
    provider.setStateFilePath(statePath);
    QCOMPARE(provider.tone(), 0);
    QVERIFY(provider.recentIds().isEmpty());
}

void EmojiProviderTest::toneChangeUpdatesCachesBeforeSignalAndFiltersRecentSignal()
{
    EmojiProvider provider;
    provider.setClipboardWriter([](const QString&) {
        return true;
    });
    provider.setQuery(QStringLiteral(":wave"));
    QVERIFY(!provider.results().isEmpty());

    // Tone-less recent items must not trigger recentChanged() on tone change.
    provider.setRecentIds({QStringLiteral(":fire:"), QStringLiteral(":blush:")});
    QSignalSpy recentSpy(&provider, &EmojiProvider::recentChanged);

    QString observedResultGlyph;
    QString observedSearchGlyph;
    connect(&provider, &EmojiProvider::toneChanged, &provider, [&] {
        if (!provider.results().isEmpty()) {
            observedResultGlyph = provider.results().first().iconName;
        }
        if (!provider.searchItems().isEmpty()) {
            observedSearchGlyph = provider.searchItems().first().toMap().value(QStringLiteral("glyph")).toString();
        }
    });

    provider.setTone(3);
    QCOMPARE(observedResultGlyph, QStringLiteral("👋🏽"));
    QCOMPARE(observedSearchGlyph, QStringLiteral("👋🏽"));
    QCOMPARE(recentSpy.count(), 0);

    // Adding a tone-capable recent causes tone changes to emit recentChanged().
    provider.setRecentIds({QStringLiteral(":wave:")});
    recentSpy.clear();
    provider.setTone(5);
    QCOMPARE(observedResultGlyph, QStringLiteral("👋🏿"));
    QCOMPARE(observedSearchGlyph, QStringLiteral("👋🏿"));
    QCOMPARE(recentSpy.count(), 1);
}

void EmojiProviderTest::oversizedQueryBailsOutCleanly()
{
    EmojiProvider provider;
    const QString hugeQuery = QStringLiteral(":") + QString(5000, u'a');
    provider.setQuery(hugeQuery);
    QVERIFY(provider.results().isEmpty());
    QVERIFY(provider.searchItems().isEmpty());
}

void EmojiProviderTest::launcherModelIntegration()
{
    LauncherModel model;
    StubAppsProvider apps;
    EmojiProvider emoji;
    emoji.setClipboardWriter([](const QString&) {
        return true;
    });

    model.addProvider(&apps);
    model.addProvider(&emoji);

    QCOMPARE(model.emojiProvider(), &emoji);

    // On empty query, All shows nothing from emoji, but Tab cycling reaches "emoji".
    QCOMPARE(model.rowCount(), 0);
    model.cycleProviderFilter(1);
    QCOMPARE(model.providerFilter(), QStringLiteral("emoji"));

    // Setting filter to "emoji" stays pinned even when query is empty or unmatched.
    model.setQuery(QStringLiteral(":no_match_zzz"));
    QCOMPARE(model.providerFilter(), QStringLiteral("emoji"));

    // Inline "All" search for "fire": Firefox (apps) sorts ahead of Fire (emoji)
    // on equal score via registration order, with emoji rows right underneath.
    model.setProviderFilter(QString());
    model.setQuery(QStringLiteral("fire"));
    QVERIFY(model.rowCount() >= 2);
    QCOMPARE(model.data(model.index(0), LauncherModel::ProviderIdRole).toString(), QStringLiteral("apps"));
    QCOMPARE(model.data(model.index(0), LauncherModel::TitleRole).toString(), QStringLiteral("Firefox"));
    QCOMPARE(model.data(model.index(1), LauncherModel::ProviderIdRole).toString(), QStringLiteral("emoji"));
    QCOMPARE(model.data(model.index(1), LauncherModel::TitleRole).toString(), QStringLiteral("Fire"));
    QCOMPARE(model.data(model.index(1), LauncherModel::SubtitleRole).toString(), QStringLiteral(":fire:"));
    QCOMPARE(model.data(model.index(1), LauncherModel::IconNameRole).toString(), QStringLiteral("🔥"));

    // "actions" filter excludes emoji.
    model.setProviderFilter(QStringLiteral("actions"));
    QCOMPARE(model.rowCount(), 0);
}

QTEST_GUILESS_MAIN(EmojiProviderTest)
#include "test_emojiprovider.moc"
