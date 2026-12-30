// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

/// Lets a `RectangularShadow` own its default material.
///
/// The shadow of Qt 6.11 and 6.12 makes that item before it knows itself, so the
/// material gets no parent and is never deleted. This does nothing when the
/// material has a parent.
class ShadowMaterialOwner : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuickItem* shadow READ shadow WRITE setShadow NOTIFY shadowChanged FINAL REQUIRED)

public:
    explicit ShadowMaterialOwner(QObject* parent = nullptr);

    QQuickItem* shadow() const;
    void setShadow(QQuickItem* shadow);

Q_SIGNALS:
    void shadowChanged();

private:
    QPointer<QQuickItem> m_shadow;
};
