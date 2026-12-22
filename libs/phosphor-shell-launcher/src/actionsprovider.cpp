// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/ActionsProvider.h>

#include <PhosphorShellLauncher/FuzzyMatcher.h>

#include <QCoreApplication>

#include <algorithm>
#include <utility>

namespace PhosphorShellLauncher {

using PhosphorRegistry::LauncherResult;

ActionsProvider::ActionsProvider(QList<Action> actions, QObject* parent)
    : ILauncherProvider(parent)
    , m_actions(std::move(actions))
    , m_results(matches())
{
}

ActionsProvider::~ActionsProvider() = default;

QString ActionsProvider::id() const
{
    return QStringLiteral("shell-actions");
}

QString ActionsProvider::displayName() const
{
    return QCoreApplication::translate("PhosphorShellLauncher", "Actions");
}

QString ActionsProvider::iconName() const
{
    return QStringLiteral("system-run");
}

QList<LauncherResult> ActionsProvider::matches() const
{
    if (m_blankQuery) {
        return {};
    }
    const bool caseSensitive = FuzzyMatcher::patternIsCaseSensitive(m_query);
    QList<LauncherResult> out;
    for (const Action& action : m_actions) {
        const std::optional<int> score = FuzzyMatcher::matchScore(m_query, action.title, caseSensitive);
        if (!score) {
            continue;
        }
        LauncherResult result;
        result.id = action.id;
        result.title = action.title;
        result.iconName = action.iconName;
        result.score = *score;
        result.primaryActionLabel = QCoreApplication::translate("PhosphorShellLauncher", "Run");
        out.append(std::move(result));
    }
    return out;
}

void ActionsProvider::setQuery(const QString& query)
{
    m_query = query.trimmed();
    m_blankQuery = m_query.isEmpty() && !query.isEmpty();
    // Each resultsChanged costs the model a full reset, so an equal list is
    // not reported.
    QList<LauncherResult> next = matches();
    if (next == m_results) {
        return;
    }
    m_results = std::move(next);
    Q_EMIT resultsChanged();
}

QList<LauncherResult> ActionsProvider::results() const
{
    return m_results;
}

bool ActionsProvider::activate(const QString& resultId, Activation activation)
{
    const bool known = std::any_of(m_actions.cbegin(), m_actions.cend(), [&resultId](const Action& action) {
        return action.id == resultId;
    });
    if (!known || activation != Activation::Primary) {
        return false;
    }
    Q_EMIT triggered(resultId);
    return true;
}

} // namespace PhosphorShellLauncher
