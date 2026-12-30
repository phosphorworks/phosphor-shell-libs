// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "ShadowMaterialOwner.h"

#include <QVariant>

ShadowMaterialOwner::ShadowMaterialOwner(QObject* parent)
    : QObject(parent)
{
}

QQuickItem* ShadowMaterialOwner::shadow() const
{
    return m_shadow;
}

void ShadowMaterialOwner::setShadow(QQuickItem* shadow)
{
    if (m_shadow == shadow) {
        return;
    }
    m_shadow = shadow;
    if (shadow) {
        auto* const material = shadow->property("material").value<QQuickItem*>();
        if (material && !material->parent()) {
            material->setParent(shadow);
        }
    }
    Q_EMIT shadowChanged();
}
