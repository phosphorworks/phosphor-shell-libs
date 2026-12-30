// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QCollator>
#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

// The order of names that a person reads, for the sort() of a QML list. The
// localeCompare() of JavaScript puts each capital letter before each small one
// when the user has no locale. The C++ lists of the tree use the same rule.
class NameOrder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit NameOrder(QObject* parent = nullptr);

    // Below 0 when `a` comes first. It is 0 only for equal names.
    Q_INVOKABLE int compare(const QString& a, const QString& b) const;

private:
    const QCollator m_collator;
};
