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
    m_sections = m_store.sections();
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
    syncSectionsAndRebuild();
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

void ShortcutReferenceModel::setAvailableModes(const QVariantList& modes)
{
    if (m_availableModes == modes) {
        return;
    }
    m_availableModes = modes;
    m_store.setAvailableModes(m_availableModes, m_modesKnown);
    const QPointer<ShortcutReferenceModel> self(this);
    syncSectionsAndRebuild();
    if (self) {
        Q_EMIT availableModesChanged();
    }
}

void ShortcutReferenceModel::setModesKnown(bool known)
{
    if (m_modesKnown == known) {
        return;
    }
    m_modesKnown = known;
    m_store.setAvailableModes(m_availableModes, m_modesKnown);
    const QPointer<ShortcutReferenceModel> self(this);
    syncSectionsAndRebuild();
    if (self) {
        Q_EMIT modesKnownChanged();
    }
}

void ShortcutReferenceModel::setScope(const QString& scope)
{
    const auto idx = m_store.resolveScope(scope);
    if (idx == ShortcutReferenceStore::kInvalidScope) {
        return;
    }
    const QString canonical = m_store.scopeIdAt(idx);
    if (canonical.isEmpty() || m_scope == canonical) {
        return;
    }
    m_scope = canonical;
    ++m_scopeRevision;
    const uint64_t scopeRev = m_scopeRevision;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self && m_scopeRevision == scopeRev) {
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

QString ShortcutReferenceModel::canonicalScope(const QString& scope) const
{
    const auto idx = m_store.resolveScope(scope);
    if (idx != ShortcutReferenceStore::kInvalidScope) {
        return m_store.scopeIdAt(idx);
    }
    return ShortcutReferenceStore::canonicalScopeId(scope);
}

bool ShortcutReferenceModel::event(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        m_store.retranslate();
        const QPointer<ShortcutReferenceModel> self(this);
        syncSectionsAndRebuild();
        if (!self) {
            return true;
        }
    }
    return QObject::event(event);
}

void ShortcutReferenceModel::syncSectionsAndRebuild()
{
    const bool sectionsDiffer = m_sections != m_store.sections();
    if (sectionsDiffer) {
        m_sections = m_store.sections();
        ++m_sectionsRevision;
    }
    const auto idx = m_store.resolveScope(m_scope);
    const QString fallback = m_sections.isEmpty() ? QStringLiteral("general")
                                                  : m_sections.first().toMap().value(QLatin1String("id")).toString();
    const QString resolved = idx != ShortcutReferenceStore::kInvalidScope ? m_store.scopeIdAt(idx) : QString();
    const QString nextScope = !resolved.isEmpty() ? resolved : fallback;
    const bool scopeDiffer = m_scope != nextScope;
    if (scopeDiffer) {
        m_scope = nextScope;
        ++m_scopeRevision;
    }
    const uint64_t sectionsRev = m_sectionsRevision;
    const uint64_t scopeRev = m_scopeRevision;
    const QPointer<ShortcutReferenceModel> self(this);
    rebuild();
    if (self && sectionsDiffer && m_sectionsRevision == sectionsRev) {
        Q_EMIT sectionsChanged();
    }
    if (self && scopeDiffer && m_scopeRevision == scopeRev) {
        Q_EMIT scopeChanged();
    }
}

void ShortcutReferenceModel::rebuild()
{
    QVariantList result;
    const int resultCount =
        m_store.buildGroups(m_scope, m_query, m_assignedOnly, m_layoutsAvailable, result, m_everywhere);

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
