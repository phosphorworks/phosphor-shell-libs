// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "NameOrder.h"

#include <PhosphorNameOrder/NameCollator.h>

NameOrder::NameOrder(QObject* parent)
    : QObject(parent)
    , m_collator(PhosphorNameOrder::nameCollator())
{
}

int NameOrder::compare(const QString& a, const QString& b) const
{
    return PhosphorNameOrder::compareNames(m_collator, a, b);
}
