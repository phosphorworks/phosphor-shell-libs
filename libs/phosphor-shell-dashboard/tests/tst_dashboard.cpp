// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// QtQuickTest runner for Phosphor.Dashboard. Cases live in the tst_*.qml
// files alongside; the source dir is passed via -input from add_test,
// and the offscreen QPA platform keeps the run headless.

#include "../../../tests/HeldKey.h"
#include "../../../tests/PluralForms.h"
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
        engine->rootContext()->setContextProperty(QStringLiteral("heldKey"), &m_heldKey);
        engine->rootContext()->setContextProperty(QStringLiteral("pluralForms"), &m_pluralForms);
    }

private:
    HeldKey m_heldKey;
    PluralForms m_pluralForms;
};

QUICK_TEST_MAIN_WITH_SETUP(phosphor_shell_dashboard, Setup)

#include "tst_dashboard.moc"
