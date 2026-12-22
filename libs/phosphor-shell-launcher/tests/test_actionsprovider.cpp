// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorShellLauncher/ActionsProvider.h>
#include <PhosphorShellLauncher/LauncherModel.h>

#include <QSignalSpy>
#include <QTest>

using PhosphorRegistry::ILauncherProvider;
using PhosphorShellLauncher::ActionsProvider;
using PhosphorShellLauncher::LauncherModel;

namespace {
QList<ActionsProvider::Action> actions()
{
    return {{QStringLiteral("lock"), QStringLiteral("Lock the screen"), QStringLiteral("object-locked")},
            {QStringLiteral("power"), QStringLiteral("Show the power menu"), QStringLiteral("system-shutdown")}};
}

QStringList titles(const LauncherModel& model)
{
    QStringList out;
    for (int i = 0; i < model.rowCount(); ++i) {
        out.append(model.data(model.index(i), LauncherModel::TitleRole).toString());
    }
    return out;
}
} // namespace

class TestActionsProvider : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void theActionsFilterListsAllActionsBeforeTheUserTypes()
    {
        LauncherModel model;
        model.addProvider(new ActionsProvider(actions(), &model));
        QCOMPARE(model.rowCount(), 0);
        model.setProviderFilter(QStringLiteral("actions"));
        QCOMPARE(titles(model),
                 (QStringList{QStringLiteral("Lock the screen"), QStringLiteral("Show the power menu")}));
        model.setProviderFilter(QString());
        QCOMPARE(model.rowCount(), 0);
    }

    void aQueryNarrowsTheActions()
    {
        LauncherModel model;
        model.addProvider(new ActionsProvider(actions(), &model));
        model.setQuery(QStringLiteral("lock"));
        QCOMPARE(titles(model), QStringList{QStringLiteral("Lock the screen")});
    }

    void aQueryOfSpacesListsNoAction()
    {
        LauncherModel model;
        model.addProvider(new ActionsProvider(actions(), &model));
        model.setQuery(QStringLiteral("   "));
        QCOMPARE(titles(model), QStringList{});
    }

    void anActivationIsReported()
    {
        ActionsProvider provider(actions());
        QSignalSpy triggered(&provider, &ActionsProvider::triggered);
        QVERIFY(provider.activate(QStringLiteral("lock"), ILauncherProvider::Activation::Primary));
        QCOMPARE(triggered.count(), 1);
        QCOMPARE(triggered.first().first().toString(), QStringLiteral("lock"));
        QVERIFY(!provider.activate(QStringLiteral("lock"), ILauncherProvider::Activation::Alternate));
        QVERIFY(!provider.activate(QStringLiteral("nope"), ILauncherProvider::Activation::Primary));
        QCOMPARE(triggered.count(), 1);
    }

    void anEqualListIsNotReported()
    {
        ActionsProvider provider(actions());
        QSignalSpy changed(&provider, &ILauncherProvider::resultsChanged);
        provider.setQuery(QString());
        QCOMPARE(changed.count(), 0);
        provider.setQuery(QStringLiteral("lock"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(provider.results().size(), 1);
    }
};

QTEST_GUILESS_MAIN(TestActionsProvider)

#include "test_actionsprovider.moc"
