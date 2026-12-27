// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "shortcutreferencemodel.h"

#include <QEvent>
#include <QPointer>

#include <utility>

namespace PhosphorShellDashboard {

ShortcutReferenceModel::ShortcutReferenceModel(QObject* parent)
    : QObject(parent)
{
    rebuild();
}

void ShortcutReferenceModel::setRows(const QVariantList& rows)
{
    if (m_rows == rows) {
        return;
    }
    m_rows = rows;
    m_store.setSourceRows(m_rows);
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT rowsChanged();
    }
}

void ShortcutReferenceModel::setShellBindings(const QVariantMap& shellBindings)
{
    if (m_shellBindings == shellBindings) {
        return;
    }
    m_shellBindings = shellBindings;
    m_store.setShellBindings(m_shellBindings);
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT shellBindingsChanged();
    }
}

void ShortcutReferenceModel::setOverviewAvailable(bool available)
{
    if (m_overviewAvailable == available) {
        return;
    }
    m_overviewAvailable = available;
    m_store.setOverviewAvailable(m_overviewAvailable);
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT overviewAvailableChanged();
    }
}

void ShortcutReferenceModel::setScope(const QString& scope)
{
    const auto parsed = ShortcutReferenceStore::parseScope(scope);
    if (!parsed || m_scopeKind == *parsed) {
        return;
    }
    m_scope = scope;
    m_scopeKind = *parsed;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT scopeChanged();
    }
}

void ShortcutReferenceModel::setQuery(const QString& query)
{
    if (m_query == query) {
        return;
    }
    m_query = query;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT queryChanged();
    }
}

void ShortcutReferenceModel::setEverywhere(bool everywhere)
{
    if (m_everywhere == everywhere) {
        return;
    }
    m_everywhere = everywhere;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT everywhereChanged();
    }
}

void ShortcutReferenceModel::setAssignedOnly(bool assignedOnly)
{
    if (m_assignedOnly == assignedOnly) {
        return;
    }
    m_assignedOnly = assignedOnly;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT assignedOnlyChanged();
    }
}

void ShortcutReferenceModel::setLayoutsAvailable(bool available)
{
    if (m_layoutsAvailable == available) {
        return;
    }
    m_layoutsAvailable = available;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self) {
        Q_EMIT layoutsAvailableChanged();
    }
}

QStringList ShortcutReferenceModel::keyPartsForTrigger(const QString& trigger) const
{
    return ShortcutReferenceStore::keyPartsForTrigger(trigger);
}

bool ShortcutReferenceModel::event(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        m_store.retranslate();
        const QPointer<ShortcutReferenceModel> self(this);
        rebuild();
        if (!self) {
            return true;
        }
    }
    return QObject::event(event);
}

void ShortcutReferenceModel::rebuild()
{
    QVariantList result;
    const int resultCount =
        m_store.buildGroups(m_scopeKind, m_query, m_assignedOnly, m_layoutsAvailable, result, m_everywhere);

    const bool groupsDiffer = result != m_groups;
    const bool countDiffers = resultCount != m_count;
    if (!groupsDiffer && !countDiffers) {
        return;
    }

    // Publish one coherent snapshot before notifying. A QML handler can
    // change the query from groupsChanged and immediately rebuild again.
    // Updating count after that signal would overwrite the newer result.
    if (groupsDiffer) {
        m_groups = std::move(result);
    }
    if (countDiffers) {
        m_count = resultCount;
    }

    if (groupsDiffer && countDiffers) {
        const QPointer<ShortcutReferenceModel> self(this);
        Q_EMIT groupsChanged();
        if (self) {
            Q_EMIT countChanged();
        }
    } else if (groupsDiffer) {
        Q_EMIT groupsChanged();
    } else {
        Q_EMIT countChanged();
    }
}

} // namespace PhosphorShellDashboard
