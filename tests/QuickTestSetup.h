// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QCoreApplication>
#include <QEvent>
#include <QObject>

/// The setup of each Qt Quick Test program of this repository.
class QuickTestSetup : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

public Q_SLOTS:
    /// Qt Quick Test ends its event loop with the last case, and does not wait
    /// for the events that this case left. An item that a repeater removed or a
    /// picture that a thread loaded is deleted with such an event.
    void cleanupTestCase()
    {
        // A deletion can leave more events.
        for (int i = 0; i < 3; ++i) {
            QCoreApplication::sendPostedEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    }
};
