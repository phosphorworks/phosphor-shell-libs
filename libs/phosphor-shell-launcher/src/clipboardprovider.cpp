// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/ClipboardProvider.h>

#include "fuzzyinternal_p.h"

#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QLocale>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory_resource>

namespace {
Q_LOGGING_CATEGORY(lcClipboard, "phosphor.launcher.clipboard")

/// The types that the clipboard service reads as text.
bool isText(const QString& mimeType)
{
    return mimeType.startsWith(QLatin1String("text/")) || mimeType == QLatin1String("UTF8_STRING")
        || mimeType == QLatin1String("STRING") || mimeType == QLatin1String("TEXT");
}

/// "640 B", "2.4 MB" or "48 MB", as the cards of the desktop write a size. A unit has 1000 of the one before.
QString sizeText(qint64 bytes)
{
    const std::array units{QCoreApplication::translate("PhosphorShellLauncher", "%1 B"),
                           QCoreApplication::translate("PhosphorShellLauncher", "%1 kB"),
                           QCoreApplication::translate("PhosphorShellLauncher", "%1 MB"),
                           QCoreApplication::translate("PhosphorShellLauncher", "%1 GB")};
    auto value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (std::round(value) >= 1000.0 && unit + 1 < units.size()) {
        value /= 1000.0;
        ++unit;
    }
    const double tenths = std::round(value * 10.0) / 10.0;
    const bool isWhole = tenths >= 10.0 || tenths == std::floor(tenths);
    return units[unit].arg(isWhole ? QString::number(std::llround(value)) : QLocale().toString(tenths, 'f', 1));
}

} // namespace

namespace PhosphorShellLauncher {

using PhosphorRegistry::LauncherResult;

ClipboardProvider::ClipboardProvider(QObject* service, QObject* parent)
    : ILauncherProvider(parent)
    , m_service(service)
{
    if (m_service) {
        m_history = m_service->property("history").value<QAbstractItemModel*>();
    }
    if (!m_history) {
        qCWarning(lcClipboard) << "no clipboard history model; provider is inert";
        return;
    }
    m_previewRole = role("preview");
    m_mimeRole = role("mimeType");
    m_timestampRole = role("timestamp");
    m_sizeRole = role("size");
    // The role names are the whole duck-typed contract with the service. A
    // model missing any of them would yield invalid data for every row, and
    // an empty result id in particular would make an activation act on the
    // wrong entry. Go inert loudly instead, matching WindowsProvider.
    if (m_previewRole < 0 || m_mimeRole < 0 || m_timestampRole < 0) {
        qCWarning(lcClipboard) << "clipboard history model does not expose the preview/mimeType/timestamp roles; "
                                  "provider is inert";
        m_history = nullptr;
        return;
    }
    // Any change to history changes the answer to the current query, most
    // visibly for the empty query that lists everything.
    const auto refresh = [this] {
        recompute();
    };
    connect(m_history, &QAbstractItemModel::rowsInserted, this, refresh);
    connect(m_history, &QAbstractItemModel::rowsRemoved, this, refresh);
    connect(m_history, &QAbstractItemModel::modelReset, this, refresh);
    connect(m_history, &QAbstractItemModel::dataChanged, this, refresh);
    connect(m_history, &QAbstractItemModel::layoutChanged, this, refresh);
    connect(m_history, &QAbstractItemModel::rowsMoved, this, refresh);
}

ClipboardProvider::~ClipboardProvider() = default;

QString ClipboardProvider::id() const
{
    return QStringLiteral("clipboard");
}

QString ClipboardProvider::displayName() const
{
    return QCoreApplication::translate("PhosphorShellLauncher", "Clipboard");
}

QString ClipboardProvider::iconName() const
{
    return QStringLiteral("edit-paste");
}

bool ClipboardProvider::listsOnEmptyQuery() const
{
    return true;
}

void ClipboardProvider::setMaximumResults(int count)
{
    m_maximumResults = std::max(1, count);
}

int ClipboardProvider::maximumResults() const
{
    return m_maximumResults;
}

int ClipboardProvider::role(const char* name) const
{
    if (!m_history) {
        return -1;
    }
    const QHash<int, QByteArray> roles = m_history->roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        if (it.value() == name) {
            return it.key();
        }
    }
    return -1;
}

void ClipboardProvider::setQuery(const QString& query)
{
    m_query = query;
    recompute();
}

void ClipboardProvider::recompute()
{
    // See AppsProvider::recompute: this runs on every clipboard change for
    // the whole session, including while the launcher is closed, and an
    // unconditional emission would reset the model each time.
    const QList<LauncherResult> previous = std::move(m_results);
    m_results.clear();
    if (m_history) {
        const int rows = std::max(0, m_history->rowCount());
        struct ScoredRow
        {
            int row = 0;
            int score = 0;
        };

        std::array<std::byte, 4096> scratchBuf;
        std::pmr::monotonic_buffer_resource arena(scratchBuf.data(), scratchBuf.size());
        std::pmr::vector<ScoredRow> scored(&arena);

        const bool emptyQuery = m_query.isEmpty();
        if (emptyQuery) {
            // Unranked history order: only the first m_maximumResults entries survive.
            const int take = std::min(rows, m_maximumResults);
            scored.reserve(static_cast<std::size_t>(take));
            for (int row = 0; row < take; ++row) {
                scored.push_back({row, 0});
            }
        } else {
            // Score every row, then apply the cap after ranking.
            scored.reserve(static_cast<std::size_t>(rows));
            const bool smartCase = FuzzyMatcher::patternIsCaseSensitive(m_query);
            const Detail::PreparedPattern prepared(m_query, smartCase);
            for (int row = 0; row < rows; ++row) {
                const QModelIndex idx = m_history->index(row, 0);
                const auto score = Detail::matchScorePrepared(prepared, titleAt(idx));
                if (score) {
                    scored.push_back({row, *score});
                }
            }
            const auto cmp = [](const ScoredRow& a, const ScoredRow& b) {
                if (a.score != b.score) {
                    return a.score > b.score;
                }
                return a.row < b.row;
            };
            const std::size_t limit = static_cast<std::size_t>(m_maximumResults);
            if (scored.size() > limit) {
                std::partial_sort(scored.begin(), scored.begin() + static_cast<std::ptrdiff_t>(limit), scored.end(),
                                  cmp);
                scored.resize(limit);
            } else {
                std::sort(scored.begin(), scored.end(), cmp);
            }
        }

        if (!scored.empty()) {
            const QString icon = iconName();
            const QString primaryLabel = QCoreApplication::translate("PhosphorShellLauncher", "Copy");
            const QString alternateLabel = QCoreApplication::translate("PhosphorShellLauncher", "Remove from history");
            m_results.reserve(static_cast<qsizetype>(scored.size()));
            for (const ScoredRow& s : scored) {
                const QModelIndex idx = m_history->index(s.row, 0);
                LauncherResult r;
                // Timestamp AND row, because two entries captured in the same
                // instant render the same timestamp.
                r.id = m_history->data(idx, m_timestampRole).toString() + u'#' + QString::number(s.row);
                r.title = titleAt(idx);
                r.subtitle = sizeTextAt(idx);
                r.iconName = icon;
                r.score = s.score;
                r.primaryActionLabel = primaryLabel;
                r.alternateActionLabel = alternateLabel;
                // Pruning is something a user does several times in a row.
                r.alternateIsRepeatable = true;
                m_results.append(std::move(r));
            }
        }
    }
    if (m_results == previous) {
        return;
    }
    Q_EMIT resultsChanged();
}

QString ClipboardProvider::titleAt(const QModelIndex& index) const
{
    const QString type = m_history->data(index, m_mimeRole).toString();
    if (isText(type)) {
        // One line per row. The entry itself keeps its newlines.
        return m_history->data(index, m_previewRole).toString().simplified();
    }
    return type.startsWith(QLatin1String("image/"))
        ? QCoreApplication::translate("PhosphorShellLauncher", "Image")
        : QCoreApplication::translate("PhosphorShellLauncher", "Copied data");
}

QString ClipboardProvider::sizeTextAt(const QModelIndex& index) const
{
    if (m_sizeRole < 0 || isText(m_history->data(index, m_mimeRole).toString())) {
        return {};
    }
    return sizeText(m_history->data(index, m_sizeRole).toLongLong());
}

QList<LauncherResult> ClipboardProvider::results() const
{
    return m_results;
}

int ClipboardProvider::rowFor(const QString& resultId) const
{
    if (!m_history) {
        return -1;
    }
    const int rows = m_history->rowCount();
    // The id is "<timestamp>#<row as it was when the row was built>". The
    // timestamp is what identifies the ENTRY, since history shifts under the
    // user between typing and Enter; the row only breaks a tie between two
    // entries captured in the same instant.
    const qsizetype hash = resultId.lastIndexOf(u'#');
    const QString stamp = hash < 0 ? resultId : resultId.left(hash);
    const int hintedRow = hash < 0 ? -1 : resultId.mid(hash + 1).toInt();
    int firstMatch = -1;
    for (int row = 0; row < rows; ++row) {
        if (m_history->data(m_history->index(row, 0), m_timestampRole).toString() != stamp) {
            continue;
        }
        if (row == hintedRow) {
            return row;
        }
        if (firstMatch < 0) {
            firstMatch = row;
        }
    }
    return firstMatch;
}

bool ClipboardProvider::activate(const QString& resultId, Activation activation)
{
    if (!m_service) {
        return false;
    }
    // Re-resolve at activation time; see the header for why not an index.
    const int row = rowFor(resultId);
    if (row < 0) {
        qCWarning(lcClipboard) << "activate: entry no longer in history" << resultId;
        return false;
    }
    const char* method = activation == Activation::Primary ? "copy" : "remove";
    // The service reports whether it actually did the thing. Without that
    // return, an entry whose content or mime type is empty was silently
    // ignored while this reported success, and the surface closed on a copy
    // that never happened.
    bool done = false;
    if (!QMetaObject::invokeMethod(m_service, method, Q_RETURN_ARG(bool, done), Q_ARG(int, row))) {
        qCWarning(lcClipboard) << "activate: clipboard service has no bool" << method << "(int)";
        return false;
    }
    if (!done) {
        qCWarning(lcClipboard) << "activate: clipboard service refused" << method << "for row" << row;
    }
    return done;
}

} // namespace PhosphorShellLauncher
