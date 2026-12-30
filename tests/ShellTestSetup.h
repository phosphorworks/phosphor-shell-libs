// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "HeldKey.h"
#include "QuickTestSetup.h"

#include <PhosphorShell/ShellEngine.h>

#include <QQmlContext>
#include <QQmlEngine>

#include <memory>

/// The setup of a test program whose window gets the keys as a window of the shell gets them.
class ShellTestSetup : public QuickTestSetup
{
    Q_OBJECT

public:
    using QuickTestSetup::QuickTestSetup;

public Q_SLOTS:
    void applicationAvailable()
    {
        // It loads no shell. Its rules for the keys apply to each window of the program.
        m_shell = std::make_unique<PhosphorShell::ShellEngine>(PhosphorShell::ShellEngine::Deps{});
    }

    void qmlEngineAvailable(QQmlEngine* engine)
    {
        engine->rootContext()->setContextProperty(QStringLiteral("heldKey"), &m_heldKey);
    }

    void cleanupTestCase()
    {
        QuickTestSetup::cleanupTestCase();
        m_shell.reset();
    }

private:
    HeldKey m_heldKey;
    std::unique_ptr<PhosphorShell::ShellEngine> m_shell;
};
