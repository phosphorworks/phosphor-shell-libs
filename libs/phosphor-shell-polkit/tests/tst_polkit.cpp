// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../../../tests/HeardText.h"
#include "../../../tests/HeldKey.h"
#include "../../../tests/QuickTestSetup.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <QtQuickTest/quicktest.h>

class Setup : public QuickTestSetup
{
    Q_OBJECT

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine* engine)
    {
        engine->rootContext()->setContextProperty(QStringLiteral("heardText"), &m_heardText);
        engine->rootContext()->setContextProperty(QStringLiteral("heldKey"), &m_heldKey);
    }

private:
    HeardText m_heardText;
    HeldKey m_heldKey;
};

QUICK_TEST_MAIN_WITH_SETUP(phosphor_shell_polkit, Setup)

#include "tst_polkit.moc"
