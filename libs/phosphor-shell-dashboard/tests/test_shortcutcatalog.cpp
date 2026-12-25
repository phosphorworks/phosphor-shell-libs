// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "../src/shortcutcatalog.h"

#include <PhosphorIpc/IpcCallContext.h>
#include <PhosphorIpc/IpcPendingReply.h>
#include <PhosphorIpc/IpcRouter.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <vector>

using PhosphorShellDashboard::ShortcutCatalog;

namespace {
QJsonArray answer(const QString& id)
{
    return {
        QJsonObject{{QStringLiteral("id"), id},
                    {QStringLiteral("group"), QStringLiteral("Focus")},
                    {QStringLiteral("label"), QStringLiteral("An action")},
                    {QStringLiteral("description"), QStringLiteral("What it does")},
                    {QStringLiteral("templateDescription"), QStringLiteral("What it does in a strip")},
                    {QStringLiteral("mode"), QStringLiteral("all")},
                    {QStringLiteral("sequences"), QJsonArray{QStringLiteral("Meta+H"), QStringLiteral("Alt+Left")}}}};
}

QString firstId(const ShortcutCatalog& catalog)
{
    return catalog.rows().isEmpty() ? QString() : catalog.rows().first().toMap().value(QLatin1String("id")).toString();
}
} // namespace

/// The target `placement` of a host, with its socket.
class PlacementHost : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT
public:
    bool delayed = false;
    bool fail = false;
    QJsonArray payload = answer(QStringLiteral("first"));
    std::vector<PhosphorIpc::IpcPendingReply> pending;

    explicit PlacementHost(const QString& socketPath)
        : m_socketPath(socketPath)
    {
    }
    ~PlacementHost() override
    {
        withdraw();
    }
    bool publish()
    {
        m_router = std::make_unique<PhosphorIpc::IpcRouter>();
        return m_router->registerTarget(QStringLiteral("placement"), this) && m_router->start(m_socketPath);
    }
    void withdraw()
    {
        pending.clear();
        m_router.reset();
    }
    void tellChange()
    {
        m_router->broadcastEvent(QStringLiteral("placement"), QStringLiteral("shortcutsChanged"), {});
    }
    void reply(std::size_t index, const QJsonArray& value)
    {
        PhosphorIpc::IpcPendingReply request = std::move(pending.at(index));
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(index));
        request.finish(value);
    }

    Q_INVOKABLE QJsonArray shortcuts()
    {
        if (delayed) {
            pending.push_back(deferReply());
            return {};
        }
        if (fail) {
            sendErrorReply(QStringLiteral("UNAVAILABLE"), QStringLiteral("Test failure"));
            return {};
        }
        return payload;
    }
Q_SIGNALS:
    void shortcutsChanged();

private:
    QString m_socketPath;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_router;
};

class TestShortcutCatalog : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_directory;
    QString m_socketPath;

private Q_SLOTS:
    void init()
    {
        m_directory = std::make_unique<QTemporaryDir>();
        QVERIFY(m_directory->isValid());
        m_socketPath = m_directory->filePath(QStringLiteral("placement.sock"));
        const QString variable =
            PhosphorIpc::IpcRouter::socketEnvironmentVariable(QStringLiteral("phosphor-placement"));
        QVERIFY(qputenv(variable.toLatin1().constData(), m_socketPath.toUtf8()));
    }

    void initialAbsenceLoadingAndRetry()
    {
        ShortcutCatalog catalog;
        QVERIFY(catalog.isLoading());
        QTRY_VERIFY(!catalog.isLoading());
        QVERIFY(!catalog.isAvailable());
        QVERIFY(!catalog.error().isEmpty());
        QVERIFY(catalog.rows().isEmpty());

        PlacementHost host(m_socketPath);
        QVERIFY(host.publish());
        QTRY_COMPARE(firstId(catalog), QStringLiteral("first"));
        QVERIFY(catalog.isAvailable());
        QVERIFY(!catalog.isLoading());
        QVERIFY(catalog.error().isEmpty());
        // The names that the cheatsheet reads.
        const QVariantMap expected{
            {QStringLiteral("id"), QStringLiteral("first")},
            {QStringLiteral("label"), QStringLiteral("An action")},
            {QStringLiteral("description"), QStringLiteral("What it does")},
            {QStringLiteral("templatesDescription"), QStringLiteral("What it does in a strip")},
            {QStringLiteral("category"), QStringLiteral("Focus")},
            {QStringLiteral("mode"), QStringLiteral("all")},
            {QStringLiteral("assigned"), true},
            {QStringLiteral("triggers"), QStringList{QStringLiteral("Meta+H"), QStringLiteral("Alt+Left")}}};
        QCOMPARE(catalog.rows().first().toMap(), expected);

        host.withdraw();
        QTRY_VERIFY(!catalog.isAvailable());
        QVERIFY(catalog.rows().isEmpty());
        QVERIFY(!catalog.error().isEmpty());
        catalog.retry();
        QVERIFY(catalog.isLoading());
        QTRY_VERIFY(!catalog.isLoading());
        QVERIFY(!catalog.isAvailable());
        QVERIFY(!catalog.error().isEmpty());
    }

    void failureMalformedEmptyAndRecoveryAreDistinct()
    {
        PlacementHost host(m_socketPath);
        host.fail = true;
        QVERIFY(host.publish());
        ShortcutCatalog catalog;
        QTRY_VERIFY(catalog.isAvailable());
        QTRY_VERIFY(!catalog.isLoading());
        QVERIFY(!catalog.error().isEmpty());
        host.fail = false;
        host.payload = {};
        catalog.retry();
        QTRY_VERIFY(!catalog.isLoading());
        QVERIFY(catalog.error().isEmpty());
        QVERIFY(catalog.rows().isEmpty());
        QJsonArray twice = answer(QStringLiteral("x"));
        twice.append(twice.first());
        for (const QJsonArray& invalid :
             {QJsonArray{7}, QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}}},
              QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("x")},
                                     {QStringLiteral("sequences"), QJsonArray{12}}}},
              twice}) {
            host.payload = invalid;
            catalog.refresh();
            QTRY_VERIFY(!catalog.isLoading());
            QVERIFY(!catalog.error().isEmpty());
            QVERIFY(catalog.rows().isEmpty());
        }
        host.payload = answer(QStringLiteral("recovered"));
        host.tellChange();
        QTRY_COMPARE(firstId(catalog), QStringLiteral("recovered"));
        QVERIFY(catalog.error().isEmpty());
        QSignalSpy rows(&catalog, &ShortcutCatalog::rowsChanged);
        catalog.refresh();
        QTRY_VERIFY(!catalog.isLoading());
        QCOMPARE(rows.count(), 0); // The same shortcuts do not build the sheet again.
    }

    void anOldAnswerAndAnotherHostCannotRestoreOldBindings()
    {
        PlacementHost first(m_socketPath);
        first.delayed = true;
        QVERIFY(first.publish());
        ShortcutCatalog catalog;
        QTRY_COMPARE(first.pending.size(), 1u);
        catalog.refresh();
        QTRY_COMPARE(first.pending.size(), 2u);
        first.reply(1, answer(QStringLiteral("newer")));
        QTRY_COMPARE(firstId(catalog), QStringLiteral("newer"));
        QSignalSpy rows(&catalog, &ShortcutCatalog::rowsChanged);
        first.reply(0, answer(QStringLiteral("stale")));
        // The next answer on the same connection comes after the old one.
        catalog.refresh();
        QTRY_COMPARE(first.pending.size(), 1u);
        first.reply(0, answer(QStringLiteral("newer")));
        QTRY_VERIFY(!catalog.isLoading());
        QCOMPARE(firstId(catalog), QStringLiteral("newer"));
        QCOMPARE(rows.count(), 0);

        // The host goes during a read.
        catalog.refresh();
        QTRY_COMPARE(first.pending.size(), 1u);
        first.withdraw();
        QTRY_VERIFY(!catalog.isAvailable());
        QVERIFY(catalog.rows().isEmpty());
        QVERIFY(!catalog.isLoading());

        PlacementHost second(m_socketPath);
        second.payload = answer(QStringLiteral("replacement"));
        QVERIFY(second.publish());
        QTRY_COMPARE(firstId(catalog), QStringLiteral("replacement"));
        QVERIFY(catalog.error().isEmpty());
    }

    void refreshFromResponseNotificationKeepsLoadingState()
    {
        PlacementHost host(m_socketPath);
        host.delayed = true;
        QVERIFY(host.publish());
        ShortcutCatalog catalog;
        QTRY_COMPARE(host.pending.size(), 1u);
        bool refreshed = false;
        connect(&catalog, &ShortcutCatalog::rowsChanged, &catalog, [&catalog, &refreshed] {
            if (!refreshed && !catalog.rows().isEmpty()) {
                refreshed = true;
                catalog.refresh();
            }
        });
        host.reply(0, answer(QStringLiteral("first")));
        QTRY_COMPARE(host.pending.size(), 1u);
        QVERIFY(catalog.isLoading());
        QCOMPARE(firstId(catalog), QStringLiteral("first"));
        host.reply(0, answer(QStringLiteral("second")));
        QTRY_VERIFY(!catalog.isLoading());
        QCOMPARE(firstId(catalog), QStringLiteral("second"));
    }
};
QTEST_GUILESS_MAIN(TestShortcutCatalog)
#include "test_shortcutcatalog.moc"
