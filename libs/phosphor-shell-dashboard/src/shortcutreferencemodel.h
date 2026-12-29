// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "shortcutreferencestore.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace PhosphorShellDashboard {

// Thin QObject and QML adapter over ShortcutReferenceStore.
class ShortcutReferenceModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList rows READ rows WRITE setRows NOTIFY rowsChanged)
    Q_PROPERTY(QVariantMap shellBindings READ shellBindings WRITE setShellBindings NOTIFY shellBindingsChanged)
    // False leaves the action of the overview out of the actions of the shell.
    Q_PROPERTY(bool overviewAvailable READ overviewAvailable WRITE setOverviewAvailable NOTIFY overviewAvailableChanged)
    Q_PROPERTY(QVariantList availableModes READ availableModes WRITE setAvailableModes NOTIFY availableModesChanged)
    Q_PROPERTY(bool modesKnown READ modesKnown WRITE setModesKnown NOTIFY modesKnownChanged)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY sectionsChanged)
    Q_PROPERTY(QString scope READ scope WRITE setScope NOTIFY scopeChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // True lists the actions of all the modes, with the texts of scope.
    Q_PROPERTY(bool everywhere READ everywhere WRITE setEverywhere NOTIFY everywhereChanged)
    Q_PROPERTY(bool assignedOnly READ assignedOnly WRITE setAssignedOnly NOTIFY assignedOnlyChanged)
    Q_PROPERTY(bool layoutsAvailable READ layoutsAvailable WRITE setLayoutsAvailable NOTIFY layoutsAvailableChanged)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit ShortcutReferenceModel(QObject* parent = nullptr);

    [[nodiscard]] QVariantList rows() const
    {
        return m_rows;
    }
    [[nodiscard]] QVariantMap shellBindings() const
    {
        return m_shellBindings;
    }
    [[nodiscard]] bool overviewAvailable() const
    {
        return m_overviewAvailable;
    }
    [[nodiscard]] QVariantList availableModes() const
    {
        return m_availableModes;
    }
    [[nodiscard]] bool modesKnown() const
    {
        return m_modesKnown;
    }
    [[nodiscard]] QVariantList sections() const
    {
        return m_sections;
    }
    [[nodiscard]] QString scope() const
    {
        return m_scope;
    }
    [[nodiscard]] QString query() const
    {
        return m_query;
    }
    [[nodiscard]] bool everywhere() const
    {
        return m_everywhere;
    }
    [[nodiscard]] bool assignedOnly() const
    {
        return m_assignedOnly;
    }
    [[nodiscard]] bool layoutsAvailable() const
    {
        return m_layoutsAvailable;
    }
    [[nodiscard]] QVariantList groups() const
    {
        return m_groups;
    }
    [[nodiscard]] int count() const
    {
        return m_count;
    }

    [[nodiscard]] const ShortcutReferenceStore& store() const noexcept
    {
        return m_store;
    }

    void setRows(const QVariantList& rows);
    void setShellBindings(const QVariantMap& shellBindings);
    void setOverviewAvailable(bool available);
    void setAvailableModes(const QVariantList& modes);
    void setModesKnown(bool known);
    void setScope(const QString& scope);
    void setQuery(const QString& query);
    void setEverywhere(bool everywhere);
    void setAssignedOnly(bool assignedOnly);
    void setLayoutsAvailable(bool available);
    Q_INVOKABLE QStringList keyPartsForTrigger(const QString& trigger) const;
    Q_INVOKABLE QString canonicalScope(const QString& scope) const;

Q_SIGNALS:
    void rowsChanged();
    void shellBindingsChanged();
    void overviewAvailableChanged();
    void availableModesChanged();
    void modesKnownChanged();
    void sectionsChanged();
    void scopeChanged();
    void queryChanged();
    void everywhereChanged();
    void assignedOnlyChanged();
    void layoutsAvailableChanged();
    void groupsChanged();
    void countChanged();

protected:
    bool event(QEvent* event) override;

private:
    void syncSectionsAndRebuild();
    void rebuild();

    ShortcutReferenceStore m_store;
    QVariantList m_rows;
    QVariantMap m_shellBindings;
    QVariantList m_availableModes;
    QVariantList m_sections;
    QVariantList m_groups;
    QString m_scope = QStringLiteral("tiling");
    QString m_query;
    bool m_modesKnown = false;
    bool m_overviewAvailable = true;
    bool m_everywhere = false;
    bool m_assignedOnly = false;
    bool m_layoutsAvailable = true;
    int m_count = 0;
    uint64_t m_sectionsRevision = 0;
    uint64_t m_scopeRevision = 0;
};

} // namespace PhosphorShellDashboard
