// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/AppsProvider.h>
#include <PhosphorShellLauncher/CalculatorProvider.h>
#include <PhosphorShellLauncher/ClipboardProvider.h>
#include <PhosphorShellLauncher/DesktopEntry.h>
#include <PhosphorShellLauncher/FuzzyMatcher.h>
#include <PhosphorShellLauncher/LauncherModel.h>
#include <PhosphorShellLauncher/WindowsProvider.h>

#include <QAbstractListModel>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <cstdlib>
#include <new>

namespace {

thread_local bool g_countAllocs = false;
thread_local quint64 g_allocCount = 0;
thread_local quint64 g_allocBytes = 0;

struct AllocScope
{
    AllocScope()
    {
        g_allocCount = 0;
        g_allocBytes = 0;
        g_countAllocs = true;
    }
    ~AllocScope()
    {
        g_countAllocs = false;
    }
    quint64 count() const
    {
        return g_allocCount;
    }
    quint64 bytes() const
    {
        return g_allocBytes;
    }
};

#if defined(__SANITIZE_ADDRESS__)
#define LAUNCHER_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LAUNCHER_UNDER_ASAN 1
#endif
#endif

#if defined(__GNUC__) && !defined(__clang__)
#define BENCH_NOINLINE __attribute__((noinline))
#else
#define BENCH_NOINLINE
#endif

void logAllocs(const char* name, quint64 count, quint64 bytes)
{
#if defined(LAUNCHER_UNDER_ASAN)
    Q_UNUSED(count);
    Q_UNUSED(bytes);
    qInfo() << name << "allocs: n/a (ASan)";
#else
    qInfo() << name << "allocs:" << count << "bytes:" << bytes;
#endif
}

} // namespace

#if !defined(LAUNCHER_UNDER_ASAN)
BENCH_NOINLINE void* operator new(std::size_t size)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    void* ptr = std::malloc(size == 0 ? 1 : size);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

BENCH_NOINLINE void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    return std::malloc(size == 0 ? 1 : size);
}

BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment)
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    void* ptr = std::aligned_alloc(align, allocSize);
    if (!ptr) {
        std::abort();
    }
    return ptr;
}

BENCH_NOINLINE void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept
{
    if (g_countAllocs) {
        ++g_allocCount;
        g_allocBytes += size;
    }
    const std::size_t align = std::max(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t allocSize = size == 0 ? align : ((size + align - 1) / align) * align;
    return std::aligned_alloc(align, allocSize);
}

BENCH_NOINLINE void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::size_t) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::align_val_t) noexcept
{
    std::free(ptr);
}

BENCH_NOINLINE void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept
{
    std::free(ptr);
}
#endif

namespace {

using PhosphorShellLauncher::AppsProvider;
using PhosphorShellLauncher::CalculatorProvider;
using PhosphorShellLauncher::ClipboardProvider;
using PhosphorShellLauncher::DesktopEntryScanner;
using PhosphorShellLauncher::FuzzyMatcher;
using PhosphorShellLauncher::LauncherModel;
using PhosphorShellLauncher::WindowsProvider;

struct ClipboardRow
{
    QString preview;
    QString mimeType;
    QString timestamp;
};

class BenchClipboardHistory : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        PreviewRole = Qt::UserRole + 1,
        MimeRole,
        TimestampRole
    };

    explicit BenchClipboardHistory(QList<ClipboardRow> rows, QObject* parent = nullptr)
        : QAbstractListModel(parent)
        , m_rows(std::move(rows))
    {
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
            return {};
        }
        const auto& r = m_rows.at(index.row());
        switch (role) {
        case PreviewRole:
            return r.preview;
        case MimeRole:
            return r.mimeType;
        case TimestampRole:
            return r.timestamp;
        default:
            return {};
        }
    }

    QHash<int, QByteArray> roleNames() const override
    {
        static const QHash<int, QByteArray> kRoles{
            {PreviewRole, QByteArrayLiteral("preview")},
            {MimeRole, QByteArrayLiteral("mimeType")},
            {TimestampRole, QByteArrayLiteral("timestamp")},
        };
        return kRoles;
    }

private:
    QList<ClipboardRow> m_rows;
};

class BenchClipboardService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* history READ history CONSTANT)

public:
    explicit BenchClipboardService(QList<ClipboardRow> rows, QObject* parent = nullptr)
        : QObject(parent)
        , m_history(new BenchClipboardHistory(std::move(rows), this))
    {
    }

    QAbstractItemModel* history() const
    {
        return m_history;
    }

    Q_INVOKABLE bool copy(int)
    {
        return true;
    }

    Q_INVOKABLE bool remove(int)
    {
        return true;
    }

private:
    BenchClipboardHistory* m_history;
};

class BenchToplevel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString appId READ appId NOTIFY appIdChanged)

public:
    BenchToplevel(QString title, QString appId, QObject* parent = nullptr)
        : QObject(parent)
        , m_title(std::move(title))
        , m_appId(std::move(appId))
    {
    }

    QString title() const
    {
        return m_title;
    }
    QString appId() const
    {
        return m_appId;
    }
    Q_INVOKABLE void activate()
    {
    }

Q_SIGNALS:
    void titleChanged();
    void appIdChanged();

private:
    QString m_title;
    QString m_appId;
};

class BenchToplevelModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        ToplevelRole = Qt::UserRole + 1
    };

    explicit BenchToplevelModel(int count, QObject* parent = nullptr)
        : QAbstractListModel(parent)
    {
        m_rows.reserve(count);
        for (int i = 0; i < count; ++i) {
            m_rows.append(new BenchToplevel(QStringLiteral("Workspace %1 - DocumentEditor %2.cpp").arg(i % 8).arg(i),
                                            QStringLiteral("org.example.editor%1").arg(i % 12), this));
        }
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || role != ToplevelRole || index.row() < 0 || index.row() >= m_rows.size()) {
            return {};
        }
        return QVariant::fromValue(static_cast<QObject*>(m_rows.at(index.row())));
    }

    QHash<int, QByteArray> roleNames() const override
    {
        static const QHash<int, QByteArray> kRoles{{ToplevelRole, QByteArrayLiteral("toplevel")}};
        return kRoles;
    }

private:
    QList<BenchToplevel*> m_rows;
};

bool populateDesktopDir(const QString& dirPath, int count)
{
    static const char* const kLocales[] = {"af", "ar", "bg", "ca", "cs", "da", "de", "el",    "es",    "et",
                                           "eu", "fi", "fr", "gl", "he", "hr", "hu", "id",    "it",    "ja",
                                           "ko", "lt", "lv", "nb", "nl", "pl", "pt", "ro",    "ru",    "sk",
                                           "sl", "sr", "sv", "th", "tr", "uk", "vi", "zh_CN", "zh_TW", "pt_BR"};
    static const char* const kPrefixes[] = {"Alpha",    "Bravo",    "Carbon", "Delta", "Echo",   "Firefox", "Gamma",
                                            "Helios",   "Inkscape", "Juno",   "Krita", "Libre",  "Mercury", "Nova",
                                            "Obsidian", "Prism",    "Quartz", "Rust",  "Studio", "Terminal"};
    static const char* const kNouns[] = {"Browser", "Editor", "Viewer", "Player", "Manager",
                                         "Monitor", "Studio", "Client", "Tool",   "Console"};

    for (int i = 0; i < count; ++i) {
        const QString filePath = QDir(dirPath).filePath(QStringLiteral("org.example.app-%1.desktop").arg(i));
        QFile file(filePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            return false;
        }
        const QByteArray prefix = kPrefixes[i % 20];
        const QByteArray noun = kNouns[(i / 20) % 10];
        QByteArray content;
        content.reserve(2048);
        content += "[Desktop Entry]\n";
        content += "Type=Application\n";
        content += "Name=" + prefix + " " + noun + " " + QByteArray::number(i) + "\n";
        for (const char* loc : kLocales) {
            content += "Name[";
            content += loc;
            content += "]=" + prefix + " " + noun + " (" + loc + ")\n";
        }
        content += "GenericName=" + noun + " Utility\n";
        content += "Comment=Manage and inspect " + noun + " workloads\n";
        for (const char* loc : kLocales) {
            content += "Comment[";
            content += loc;
            content += "]=Localized comment for ";
            content += loc;
            content += "\n";
        }
        content += "Icon=application-x-executable\n";
        content += "Exec=/usr/bin/true %u\n";
        content += "Keywords=work;system;utility;" + prefix.toLower() + ";" + noun.toLower() + ";desktop;\n";
        content += "Categories=Utility;System;\n";
        file.write(content);
    }
    return true;
}

QList<ClipboardRow> makeClipboardRows(int count)
{
    QList<ClipboardRow> rows;
    rows.reserve(count);
    for (int i = 0; i < count; ++i) {
        rows.append(
            {QStringLiteral("https://git.example.invalid/project-%1/commit/abcdef%2 --rebase").arg(i).arg(i * 17),
             QStringLiteral("text/plain"), QString::number(1700000000 + i)});
    }
    return rows;
}

} // namespace

class TestLauncherBenchmark : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void fuzzyMatch500Candidates();
    void desktopEntryScan400Files();
    void appsProviderKeystrokes();
    void windowsAndClipboardKeystrokes();
    void launcherModelQueryAndReads();

private:
    QTemporaryDir m_desktopDir;
    QStringList m_candidates;
    QStringList m_queries;
};

void TestLauncherBenchmark::initTestCase()
{
    QVERIFY(m_desktopDir.isValid());
    QVERIFY(populateDesktopDir(m_desktopDir.path(), 400));

    m_candidates.reserve(500);
    for (int i = 0; i < 500; ++i) {
        m_candidates.append(
            QStringLiteral("System/App%1 CamelCaseTool_v%2 Browser Terminal Editor").arg(i).arg(i % 17));
    }
    m_queries = {QStringLiteral("f"),    QStringLiteral("fi"),    QStringLiteral("fir"),
                 QStringLiteral("fire"), QStringLiteral("firef"), QStringLiteral("term"),
                 QStringLiteral("edit"), QStringLiteral("cct"),   QStringLiteral("zzqx")};
}

void TestLauncherBenchmark::fuzzyMatch500Candidates()
{
    const auto runOnce = [this]() {
        int matched = 0;
        for (const QString& q : std::as_const(m_queries)) {
            const bool cs = FuzzyMatcher::patternIsCaseSensitive(q);
            for (const QString& c : std::as_const(m_candidates)) {
                if (const auto m = FuzzyMatcher::match(q, c, cs)) {
                    matched += m->score;
                }
            }
        }
        return matched;
    };

    // Warm once, then measure allocations outside QBENCHMARK.
    QVERIFY(runOnce() != 0);
    {
        AllocScope scope;
        QVERIFY(runOnce() != 0);
        logAllocs("fuzzyMatch500Candidates", scope.count(), scope.bytes());
    }

    int sink = 0;
    QBENCHMARK {
        sink = runOnce();
    }
    QVERIFY(sink != 0);
}

void TestLauncherBenchmark::desktopEntryScan400Files()
{
    const auto runOnce = [this]() {
        return DesktopEntryScanner::scan({m_desktopDir.path()}, QStringLiteral("de_DE.UTF-8"), {QStringLiteral("KDE")})
            .size();
    };

    QCOMPARE(runOnce(), 400);
    {
        AllocScope scope;
        QCOMPARE(runOnce(), 400);
        logAllocs("desktopEntryScan400Files", scope.count(), scope.bytes());
    }

    qsizetype count = 0;
    QBENCHMARK {
        count = runOnce();
    }
    QCOMPARE(count, 400);
}

void TestLauncherBenchmark::appsProviderKeystrokes()
{
    AppsProvider provider({m_desktopDir.path()}, QStringLiteral("en_US.UTF-8"), {QStringLiteral("KDE")});
    QCOMPARE(provider.entries().size(), 400);

    const auto runOnce = [this, &provider]() {
        qsizetype rows = 0;
        for (const QString& q : std::as_const(m_queries)) {
            provider.setQuery(q);
            rows += provider.results().size();
        }
        provider.setQuery(QString());
        return rows;
    };

    QVERIFY(runOnce() > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce() > 0);
        logAllocs("appsProviderKeystrokes", scope.count(), scope.bytes());
    }

    qsizetype totalRows = 0;
    QBENCHMARK {
        totalRows = runOnce();
    }
    QVERIFY(totalRows > 0);
}

void TestLauncherBenchmark::windowsAndClipboardKeystrokes()
{
    BenchToplevelModel toplevels(60);
    WindowsProvider windows(&toplevels);
    BenchClipboardService clipboardService(makeClipboardRows(150));
    ClipboardProvider clipboard(&clipboardService);

    const auto runOnce = [this, &windows, &clipboard]() {
        qsizetype rows = 0;
        for (const QString& q : std::as_const(m_queries)) {
            windows.setQuery(q);
            clipboard.setQuery(q);
            rows += windows.results().size() + clipboard.results().size();
        }
        windows.setQuery(QString());
        clipboard.setQuery(QString());
        return rows;
    };

    QVERIFY(runOnce() > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce() > 0);
        logAllocs("windowsAndClipboardKeystrokes", scope.count(), scope.bytes());
    }

    qsizetype totalRows = 0;
    QBENCHMARK {
        totalRows = runOnce();
    }
    QVERIFY(totalRows > 0);
}

void TestLauncherBenchmark::launcherModelQueryAndReads()
{
    LauncherModel model;
    auto* apps =
        new AppsProvider({m_desktopDir.path()}, QStringLiteral("en_US.UTF-8"), {QStringLiteral("KDE")}, &model);
    auto* toplevels = new BenchToplevelModel(60, &model);
    auto* windows = new WindowsProvider(toplevels, &model);
    auto* clipboardService = new BenchClipboardService(makeClipboardRows(150), &model);
    auto* clipboard = new ClipboardProvider(clipboardService, &model);
    auto* calc = new CalculatorProvider(&model);

    model.addProvider(apps);
    model.addProvider(windows);
    model.addProvider(clipboard);
    model.addProvider(calc);

    static constexpr int kRoles[] = {
        LauncherModel::TitleRole,
        LauncherModel::SubtitleRole,
        LauncherModel::IconNameRole,
        LauncherModel::ProviderIdRole,
        LauncherModel::ProviderNameRole,
        LauncherModel::ProviderIconRole,
        LauncherModel::ResultIdRole,
        LauncherModel::PrimaryActionLabelRole,
        LauncherModel::AlternateActionLabelRole,
        LauncherModel::HasAlternateActionRole,
        LauncherModel::ScoreRole,
    };

    const auto runOnce = [this, &model]() {
        qsizetype r = 0;
        for (const QString& q : std::as_const(m_queries)) {
            model.setQuery(q);
            const auto roles = model.roleNames();
            r += roles.size();
            const int rows = model.rowCount();
            for (int row = 0; row < rows; ++row) {
                const QModelIndex idx = model.index(row, 0);
                for (int role : kRoles) {
                    if (model.data(idx, role).isValid()) {
                        ++r;
                    }
                }
            }
        }
        model.setQuery(QString());
        return r;
    };

    QVERIFY(runOnce() > 0);
    {
        AllocScope scope;
        QVERIFY(runOnce() > 0);
        logAllocs("launcherModelQueryAndReads", scope.count(), scope.bytes());
    }

    qsizetype reads = 0;
    QBENCHMARK {
        reads = runOnce();
    }
    QVERIFY(reads > 0);
}

QTEST_GUILESS_MAIN(TestLauncherBenchmark)

#include "test_launcher_benchmark.moc"
