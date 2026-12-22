// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
//
// The actions of the shell as launcher rows: "Lock the screen", for example.
//
// The host gives the list and runs the actions. The provider only matches the
// titles and reports the activated one through triggered().

#pragma once

#include <PhosphorRegistry/ILauncherProvider.h>
#include <PhosphorShellLauncher/phosphorshelllauncher_export.h>

#include <QList>
#include <QString>

namespace PhosphorShellLauncher {

class PHOSPHORSHELLLAUNCHER_EXPORT ActionsProvider : public PhosphorRegistry::ILauncherProvider
{
    Q_OBJECT

public:
    struct Action
    {
        QString id;
        QString title;
        QString iconName;

        bool operator==(const Action&) const = default;
    };

    explicit ActionsProvider(QList<Action> actions, QObject* parent = nullptr);
    ~ActionsProvider() override;

    [[nodiscard]] QString id() const override;
    [[nodiscard]] QString displayName() const override;
    [[nodiscard]] QString iconName() const override;

    void setQuery(const QString& query) override;
    // An empty query gives all the actions, in the order of the host.
    // listsOnEmptyQuery() stays false, so only the "actions" filter of
    // LauncherModel shows them, and the unfiltered list does not.
    [[nodiscard]] QList<PhosphorRegistry::LauncherResult> results() const override;
    [[nodiscard]] bool activate(const QString& resultId, Activation activation) override;

Q_SIGNALS:
    void triggered(const QString& actionId);

private:
    [[nodiscard]] QList<PhosphorRegistry::LauncherResult> matches() const;

    QList<Action> m_actions;
    QString m_query;
    // The query has only spaces. It matches no action.
    bool m_blankQuery = false;
    QList<PhosphorRegistry::LauncherResult> m_results;
};

} // namespace PhosphorShellLauncher
