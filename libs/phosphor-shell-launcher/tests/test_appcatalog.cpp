// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppCatalog.h>
#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QtTest/QtTest>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <memory_resource>
#include <new>

using namespace Qt::StringLiterals;

namespace {

thread_local bool g_trackAllocs = false;
thread_local quint64 g_allocCount = 0;

#if defined(__SANITIZE_ADDRESS__)
#define LAUNCHER_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LAUNCHER_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define TEST_NOINLINE __attribute__((noinline))
#else
#define TEST_NOINLINE
#endif

} // namespace

#if !defined(LAUNCHER_UNDER_ASAN)
TEST_NOINLINE void* operator new(std::size_t size)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

TEST_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_trackAllocs) {
        ++g_allocCount;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

TEST_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

TEST_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

namespace {

using PhosphorShellLauncher::AppCatalog;
using PhosphorShellLauncher::AppHandle;
using PhosphorShellLauncher::AppsProvider;
using PhosphorShellLauncher::DesktopEntry;
using PhosphorShellLauncher::FuzzyMatcher;
using PhosphorShellLauncher::ScoredApp;

DesktopEntry makeEntry(const QString& id, const QString& name, const QString& genericName = {},
                       const QStringList& keywords = {})
{
    DesktopEntry e;
    e.id = id;
    e.name = name;
    e.genericName = genericName;
    e.keywords = keywords;
    e.icon = id;
    e.exec = QStringLiteral("/usr/bin/true");
    return e;
}

} // namespace

class TestAppCatalog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void generationalHandlesInvalidateAcrossReplaceAll();
    void matchScoreMatchesFullMatchAcrossCases_data();
    void matchScoreMatchesFullMatchAcrossCases();
    void queryRanksAndCapsDeterministically();
    void appsWithOneScoreAreInTheOrderOfTheirNames();
    void steadyStateQueryAndMatchScoreAllocateZeroHeapMemory();
};

void TestAppCatalog::generationalHandlesInvalidateAcrossReplaceAll()
{
    AppCatalog catalog;
    QVERIFY(catalog.isEmpty());
    QCOMPARE(catalog.size(), std::size_t{0});
    QVERIFY(!catalog.isValid(AppHandle{}));
    QCOMPARE(catalog.entry(AppHandle{}), nullptr);

    catalog.replaceAll({makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox")),
                        makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))});
    QCOMPARE(catalog.size(), std::size_t{2});

    const AppHandle ff1 = catalog.findById(QStringLiteral("firefox"));
    const AppHandle kt1 = catalog.findById(QStringLiteral("kitty"));
    QVERIFY(ff1.isValid());
    QVERIFY(kt1.isValid());
    QVERIFY(catalog.isValid(ff1));
    const DesktopEntry* ffEntry = catalog.entry(ff1);
    const DesktopEntry* ktEntry = catalog.entry(kt1);
    QVERIFY(ffEntry != nullptr);
    QVERIFY(ktEntry != nullptr);
    QCOMPARE(ffEntry->name, QStringLiteral("Firefox"));
    QCOMPARE(ktEntry->name, QStringLiteral("kitty"));
    QVERIFY(!catalog.findById(QStringLiteral("missing")).isValid());

    const QList<DesktopEntry> sameSummary{makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox")),
                                          makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))};
    QVERIFY(catalog.matchesSummary(sameSummary));

    // Negative matchesSummary cases: size, id, name, and icon mismatch.
    QVERIFY(!catalog.matchesSummary({makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox"))}));
    QVERIFY(!catalog.matchesSummary({makeEntry(QStringLiteral("other"), QStringLiteral("Firefox")),
                                     makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));
    QVERIFY(!catalog.matchesSummary({makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox Nightly")),
                                     makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));
    DesktopEntry iconChanged = makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox"));
    iconChanged.icon = QStringLiteral("different-icon");
    QVERIFY(!catalog.matchesSummary({iconChanged, makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));
    // The command decides if a link on the desktop is a link to the app.
    DesktopEntry commandChanged = makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox"));
    commandChanged.exec = QStringLiteral("/opt/another/firefox");
    QVERIFY(!catalog.matchesSummary({commandChanged, makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));
    DesktopEntry pathChanged = makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox"));
    pathChanged.path = QStringLiteral("/opt/another");
    QVERIFY(!catalog.matchesSummary({pathChanged, makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));
    DesktopEntry terminalChanged = makeEntry(QStringLiteral("firefox"), QStringLiteral("Firefox"));
    terminalChanged.terminal = !terminalChanged.terminal;
    QVERIFY(!catalog.matchesSummary({terminalChanged, makeEntry(QStringLiteral("kitty"), QStringLiteral("kitty"))}));

    catalog.replaceAll({makeEntry(QStringLiteral("kate"), QStringLiteral("Kate"))});
    QCOMPARE(catalog.size(), std::size_t{1});
    QVERIFY(!catalog.isValid(ff1));
    QVERIFY(!catalog.isValid(kt1));
    QCOMPARE(catalog.entry(ff1), nullptr);

    const AppHandle kate = catalog.findById(QStringLiteral("kate"));
    QVERIFY(kate.isValid());
    QVERIFY(catalog.isValid(kate));
    const DesktopEntry* kateEntry = catalog.entry(kate);
    QVERIFY(kateEntry != nullptr);
    QCOMPARE(kateEntry->name, QStringLiteral("Kate"));
    // Reused slot must have bumped generation so old handles cannot alias it.
    QVERIFY(kate != ff1);
    QVERIFY(kate != kt1);
}

void TestAppCatalog::matchScoreMatchesFullMatchAcrossCases_data()
{
    QTest::addColumn<QString>("pattern");
    QTest::addColumn<QString>("candidate");
    QTest::addColumn<bool>("caseSensitive");

    QTest::newRow("empty-pattern") << QString() << QStringLiteral("Firefox") << false;
    QTest::newRow("empty-candidate") << QStringLiteral("a") << QString() << false;
    QTest::newRow("single-char-boundary") << QStringLiteral("v") << QStringLiteral("fooView") << false;
    QTest::newRow("single-char-nonmatch") << QStringLiteral("z") << QStringLiteral("fooView") << false;
    QTest::newRow("prefix") << QStringLiteral("fire") << QStringLiteral("Firefox") << false;
    QTest::newRow("embedded") << QStringLiteral("fire") << QStringLiteral("Wildfire") << false;
    QTest::newRow("best-alignment") << QStringLiteral("ffo") << QStringLiteral("fx fox") << false;
    QTest::newRow("delimiter") << QStringLiteral("bar") << QStringLiteral("foo/bar:baz") << false;
    QTest::newRow("case-sensitive-miss") << QStringLiteral("FIRE") << QStringLiteral("firefox") << true;
    QTest::newRow("case-sensitive-hit") << QStringLiteral("Fire") << QStringLiteral("Firefox") << true;
    QTest::newRow("unicode-insensitive") << QStringLiteral("über") << QStringLiteral("Übersicht") << false;
    QTest::newRow("unicode-sensitive-miss") << QStringLiteral("über") << QStringLiteral("Übersicht") << true;
    QTest::newRow("overflow-pattern-200-chars")
        << QStringLiteral("ab").repeated(100) << (QStringLiteral("axb ").repeated(100) + QStringLiteral("tail"))
        << false;
    QTest::newRow("long-truncated") << QStringLiteral("aa") << (QStringLiteral("a").repeated(5000) + u'z') << false;
    QTest::newRow("long-past-cap") << QStringLiteral("z") << (QStringLiteral("a").repeated(5000) + u'z') << false;
    QTest::newRow("pattern-longer-than-cap")
        << QStringLiteral("a").repeated(4100) << QStringLiteral("a").repeated(4096) << false;
}

void TestAppCatalog::matchScoreMatchesFullMatchAcrossCases()
{
    QFETCH(QString, pattern);
    QFETCH(QString, candidate);
    QFETCH(bool, caseSensitive);

    const auto full = FuzzyMatcher::match(pattern, candidate, caseSensitive);
    const auto scoreOnly = FuzzyMatcher::matchScore(pattern, candidate, caseSensitive);
    QCOMPARE(scoreOnly.has_value(), full.has_value());
    if (full.has_value()) {
        QCOMPARE(*scoreOnly, full->score);
    }
}

void TestAppCatalog::queryRanksAndCapsDeterministically()
{
    AppCatalog catalog;
    catalog.replaceAll({
        makeEntry(QStringLiteral("archive"), QStringLiteral("Archive Tool"), {}, {QStringLiteral("files")}),
        makeEntry(QStringLiteral("files"), QStringLiteral("Files"), QStringLiteral("File Manager"), {}),
        makeEntry(QStringLiteral("zebra"), QStringLiteral("Zebra"), QStringLiteral("Viewer"),
                  {QStringLiteral("files")}),
    });

    std::array<std::byte, 4096> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<ScoredApp> out(&arena);

    catalog.query(QStringLiteral("files"), false, 2, AppsProvider::SecondaryFieldPenalty, out);
    QCOMPARE(out.size(), std::size_t{2});
    const DesktopEntry* first = catalog.entry(out[0].handle);
    const DesktopEntry* second = catalog.entry(out[1].handle);
    QVERIFY(first != nullptr);
    QVERIFY(second != nullptr);
    QCOMPARE(first->id, QStringLiteral("files"));
    QCOMPARE(second->id, QStringLiteral("archive"));

    catalog.query(QString(), true, 2, AppsProvider::SecondaryFieldPenalty, out);
    QCOMPARE(out.size(), std::size_t{2});
    const DesktopEntry* emptyFirst = catalog.entry(out[0].handle);
    const DesktopEntry* emptySecond = catalog.entry(out[1].handle);
    QVERIFY(emptyFirst != nullptr);
    QVERIFY(emptySecond != nullptr);
    QCOMPARE(emptyFirst->id, QStringLiteral("archive"));
    QCOMPARE(emptySecond->id, QStringLiteral("files"));

    // Empty pattern with listOnEmptyQuery=false yields no rows.
    catalog.query(QString(), false, 10, AppsProvider::SecondaryFieldPenalty, out);
    QVERIFY(out.empty());

    // Non-positive maximumResults yields no rows.
    catalog.query(QStringLiteral("files"), false, 0, AppsProvider::SecondaryFieldPenalty, out);
    QVERIFY(out.empty());
    catalog.query(QStringLiteral("files"), false, -5, AppsProvider::SecondaryFieldPenalty, out);
    QVERIFY(out.empty());
}

// ctest runs this with no locale too. The order is the same there.
void TestAppCatalog::appsWithOneScoreAreInTheOrderOfTheirNames()
{
    AppCatalog catalog;
    QList<DesktopEntry> entries;
    for (const QString& name :
         {u"Zoom"_s, u"kitty"_s, u"Écran"_s, u"Tool 10"_s, u"Alacritty"_s, u"Tool 2"_s, u"files"_s, u"Firefox"_s}) {
        entries.append(makeEntry(name, name));
    }
    // Two apps can have one name. Then the first one stays the first.
    entries.append(makeEntry(u"kitty 2"_s, u"kitty"_s));
    catalog.replaceAll(std::move(entries));

    std::pmr::vector<ScoredApp> out;
    catalog.query(QString(), true, 20, AppsProvider::SecondaryFieldPenalty, out);
    QStringList ids;
    for (const ScoredApp& app : out) {
        ids.append(catalog.entry(app.handle)->id);
    }
    QCOMPARE(ids,
             (QStringList{u"Alacritty"_s, u"Écran"_s, u"files"_s, u"Firefox"_s, u"kitty"_s, u"kitty 2"_s, u"Tool 2"_s,
                          u"Tool 10"_s, u"Zoom"_s}));
}

void TestAppCatalog::steadyStateQueryAndMatchScoreAllocateZeroHeapMemory()
{
    AppCatalog catalog;
    QList<DesktopEntry> entries;
    entries.reserve(200);
    for (int i = 0; i < 200; ++i) {
        entries.append(makeEntry(QStringLiteral("app-%1").arg(i), QStringLiteral("App %1 Browser Terminal").arg(i),
                                 QStringLiteral("System Utility"),
                                 {QStringLiteral("work"), QStringLiteral("tool"), QStringLiteral("browser")}));
    }

#if !defined(LAUNCHER_UNDER_ASAN)
    // Positive cross-DSO baseline: verify the hook intercepts allocations made
    // inside libPhosphorShellLauncher.so (AppCatalog::replaceAll).
    g_allocCount = 0;
    g_trackAllocs = true;
    catalog.replaceAll(std::move(entries));
    g_trackAllocs = false;
    QVERIFY2(g_allocCount >= 1, "global operator new hook must observe shared-library allocations");
#else
    catalog.replaceAll(std::move(entries));
#endif

    std::array<std::byte, 16384> buf;
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());
    std::pmr::vector<ScoredApp> out(&arena);
    out.reserve(256);

    const QString query1 = QStringLiteral("term");
    const QString query2 = QStringLiteral("App");
    const QString query3 = QStringLiteral("zzqx");
    const QString candidate = QStringLiteral("System/CamelCaseTool Browser Terminal");

    g_allocCount = 0;
    g_trackAllocs = true;

    catalog.query(query1, false, 24, AppsProvider::SecondaryFieldPenalty, out);
    const std::size_t hits1 = out.size();
    catalog.query(query2, false, 24, AppsProvider::SecondaryFieldPenalty, out);
    const std::size_t hits2 = out.size();
    catalog.query(query3, false, 24, AppsProvider::SecondaryFieldPenalty, out);
    const std::size_t hits3 = out.size();
    const auto s1 = FuzzyMatcher::matchScore(query1, candidate, false);
    const auto s2 = FuzzyMatcher::matchScore(query3, candidate, false);

    g_trackAllocs = false;
    const quint64 allocs = g_allocCount;

    QCOMPARE(hits1, std::size_t{24});
    QCOMPARE(hits2, std::size_t{24});
    QCOMPARE(hits3, std::size_t{0});
    QVERIFY(s1.has_value());
    QVERIFY(!s2.has_value());
#if !defined(LAUNCHER_UNDER_ASAN)
    QCOMPARE(allocs, quint64{0});
#else
    Q_UNUSED(allocs);
#endif
}

QTEST_GUILESS_MAIN(TestAppCatalog)

#include "test_appcatalog.moc"
