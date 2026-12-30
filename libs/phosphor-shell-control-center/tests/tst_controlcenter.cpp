// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// QtQuickTest runner for the Phosphor.ControlCenter surface. Cases live
// in the tst_*.qml files alongside; the source dir is passed via -input
// from add_test, and the offscreen QPA platform keeps the run headless.

#include "../../../tests/HeldKey.h"
#include "../../../tests/QuickTestSetup.h"

#include <PhosphorControl/LocalizedContext.h>
#include <PhosphorServiceBluetooth/QmlRegistration.h>
#include <PhosphorServiceNetwork/QmlRegistration.h>
#include <QAccessible>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtQuickTest/quicktest.h>

// The actions that a screen reader calls on an item, through the same interface.
class ScreenReader : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    Q_INVOKABLE bool increase(QObject* item) const
    {
        return act(item, QAccessibleActionInterface::increaseAction());
    }

    Q_INVOKABLE bool decrease(QObject* item) const
    {
        return act(item, QAccessibleActionInterface::decreaseAction());
    }

    Q_INVOKABLE bool setValue(QObject* item, double value) const
    {
        QAccessibleInterface* face = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        QAccessibleValueInterface* values = face ? face->valueInterface() : nullptr;
        if (!values)
            return false;
        values->setCurrentValue(value);
        return true;
    }

private:
    static bool act(QObject* item, const QString& action)
    {
        QAccessibleInterface* face = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        QAccessibleActionInterface* actions = face ? face->actionInterface() : nullptr;
        if (!actions || !actions->actionNames().contains(action))
            return false;
        actions->doAction(action);
        return true;
    }
};

class Setup : public QuickTestSetup
{
    Q_OBJECT
public Q_SLOTS:
    void applicationAvailable()
    {
        PhosphorServiceBluetooth::registerQmlTypes();
        PhosphorServiceNetwork::registerQmlTypes();
    }
    void qmlEngineAvailable(QQmlEngine* engine)
    {
        auto* context = new PhosphorControl::LocalizedContext(engine);
        context->setTranslationContext(QStringLiteral("phosphorshell"));
        engine->rootContext()->setContextObject(context);
        engine->rootContext()->setContextProperty(QStringLiteral("screenReader"), &m_screenReader);
        engine->rootContext()->setContextProperty(QStringLiteral("heldKey"), &m_heldKey);
    }

private:
    ScreenReader m_screenReader;
    HeldKey m_heldKey;
};
QUICK_TEST_MAIN_WITH_SETUP(phosphor_shell_control_center, Setup)
#include "tst_controlcenter.moc"
