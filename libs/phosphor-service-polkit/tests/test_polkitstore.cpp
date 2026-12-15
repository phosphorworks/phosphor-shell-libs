// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePolkit/PolkitStore.h>

#include <QtTest/QtTest>

using namespace PhosphorServicePolkit;

class PolkitStoreTest : public QObject
{
    Q_OBJECT

private:
    static PolkitRequestData sampleRequest(const QString& cookie = QStringLiteral("cookie-1"),
                                           const QStringList& identities = {QStringLiteral("unix-user:alice"),
                                                                            QStringLiteral("unix-user:root")})
    {
        return PolkitRequestData{
            .actionId = QStringLiteral("org.example.action"),
            .message = QStringLiteral("Authenticate for action"),
            .iconName = QStringLiteral("dialog-password"),
            .details = {{QStringLiteral("program"), QStringLiteral("/usr/bin/demo")}},
            .cookie = cookie,
            .identities = identities,
        };
    }

private Q_SLOTS:
    void initialStateAndHotLayout()
    {
        PolkitStore store(QStringLiteral("session-1"), QStringLiteral("/agent/1"));
        QCOMPARE(sizeof(PolkitHot), std::size_t(32));
        QCOMPARE(store.cold().sessionId, QStringLiteral("session-1"));
        QCOMPARE(store.cold().objectPath, QStringLiteral("/agent/1"));
        QVERIFY(!store.registered());
        QVERIFY(!store.hasActiveRequest());
        QVERIFY(!store.hasActiveSession());
        QCOMPARE(store.phase(), PolkitPhase::Idle);
        QVERIFY(!store.inputReady());
        QVERIFY(!store.busy());
        QVERIFY(!store.canRetry());
        QCOMPARE(store.failedAttempts(), uint16_t(0));
        QCOMPARE(store.selectedIdentity(), 0);
        QCOMPARE(store.identityCount(), 0);
        QCOMPARE(store.requestGeneration(), uint64_t(0));
        QCOMPARE(store.sessionGeneration(), uint64_t(0));

        QVERIFY(store.setRegistered(true));
        QVERIFY(!store.setRegistered(true));
        QVERIFY(store.registered());
        QVERIFY(store.setRegistered(false));
        QVERIFY(!store.registered());
    }

    void fullSuccessConversationFlow()
    {
        PolkitStore store;
        const auto reqTx = store.beginRequest(sampleRequest());
        QVERIFY(reqTx.accepted);
        QVERIFY(reqTx.activeRequestChanged);
        QVERIFY(!reqTx.stateChanged);
        QVERIFY(!reqTx.completePreviousResult);
        QVERIFY(reqTx.requestGeneration != 0);
        QVERIFY(store.hasActiveRequest());
        QCOMPARE(store.identityCount(), 2);
        QCOMPARE(store.phase(), PolkitPhase::Idle);

        // Cannot respond before a prompt arrives.
        QVERIFY(!store.onRespond().accepted);

        const auto authTx = store.beginAuthenticate(true);
        QVERIFY(authTx.accepted);
        QVERIFY(authTx.stateChanged);
        QVERIFY(authTx.startSession);
        QCOMPARE(authTx.identityIndex, 0);
        QVERIFY(authTx.sessionGeneration != 0);
        QVERIFY(store.busy());
        QVERIFY(!store.inputReady());

        // Reject wrong generation on attach.
        QVERIFY(!store.attachSession(0));
        QVERIFY(!store.attachSession(authTx.sessionGeneration + 1));
        QVERIFY(store.attachSession(authTx.sessionGeneration));
        QVERIFY(!store.attachSession(authTx.sessionGeneration));
        QVERIFY(store.hasActiveSession());

        // Prompt arrives.
        const auto promptTx = store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Password:"), false);
        QVERIFY(promptTx.accepted);
        QVERIFY(promptTx.promptChanged);
        QVERIFY(!promptTx.echoChanged);
        QVERIFY(promptTx.stateChanged);
        QVERIFY(promptTx.emitPromptRequested);
        QCOMPARE(store.phase(), PolkitPhase::Prompt);
        QVERIFY(store.inputReady());
        QVERIFY(!store.busy());

        // Same-text retry prompt still emits promptRequested without promptChanged.
        const auto respTx = store.onRespond();
        QVERIFY(respTx.accepted);
        QVERIFY(respTx.stateChanged);
        QCOMPARE(store.phase(), PolkitPhase::Checking);
        QVERIFY(store.answered());
        QVERIFY(!store.inputReady());
        QVERIFY(!store.onRespond().accepted);

        const auto secondPromptTx =
            store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Password:"), true);
        QVERIFY(secondPromptTx.accepted);
        QVERIFY(!secondPromptTx.promptChanged);
        QVERIFY(secondPromptTx.echoChanged);
        QVERIFY(secondPromptTx.emitPromptRequested);
        QVERIFY(store.echo());

        const auto completeTx = store.onSessionCompleted(authTx.sessionGeneration, true);
        QVERIFY(completeTx.accepted);
        QVERIFY(completeTx.stateChanged);
        QVERIFY(completeTx.activeRequestChanged);
        QVERIFY(completeTx.emitAuthenticationCompleted);
        QVERIFY(completeTx.gainedAuthorization);
        QVERIFY(!completeTx.cancelSession);
        QCOMPARE(store.phase(), PolkitPhase::Success);
        QVERIFY(!store.hasActiveRequest());
        QVERIFY(!store.hasActiveSession());
        QVERIFY(store.cold().cookie.isEmpty());
        QVERIFY(store.cold().prompt.isEmpty());

        // Stale session completion and unattached success are rejected.
        QVERIFY(!store.onSessionCompleted(authTx.sessionGeneration, true).accepted);
        QVERIFY(!store.onSessionCompleted(0, true).accepted);
    }

    void unattachedSessionCannotSucceed()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest());
        const auto authTx = store.beginAuthenticate(true);
        QVERIFY(authTx.accepted);
        QVERIFY(!store.hasActiveSession());
        QVERIFY(!store.onSessionCompleted(authTx.sessionGeneration, true).accepted);
        QCOMPARE(store.phase(), PolkitPhase::Starting);
        QVERIFY(store.hasActiveRequest());
    }

    void boundedCredentialRetriesAndErrorFlag()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest());

        for (int attempt = 0; attempt < PolkitStore::kMaximumAttempts; ++attempt) {
            const auto authTx = store.beginAuthenticate(true);
            QVERIFY(authTx.accepted);
            QVERIFY(store.attachSession(authTx.sessionGeneration));
            const auto promptTx = store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Password:"), false);
            QVERIFY(promptTx.accepted);
            QVERIFY(store.onRespond().accepted);
            if (attempt == 1) {
                QVERIFY(store.onSessionError(authTx.sessionGeneration));
            }
            const auto compTx = store.onSessionCompleted(authTx.sessionGeneration, false);
            QVERIFY(compTx.accepted);
            QCOMPARE(compTx.emitAuthenticationError, attempt != 1);

            if (attempt + 1 < PolkitStore::kMaximumAttempts) {
                QVERIFY(compTx.queueRetry);
                QVERIFY(!compTx.activeRequestChanged);
                QVERIFY(!compTx.settleFailed);
                QCOMPARE(store.phase(), PolkitPhase::Starting);
                QCOMPARE(store.failedAttempts(), static_cast<uint16_t>(attempt + 1));
                QVERIFY(store.hasActiveRequest());
            } else {
                QVERIFY(!compTx.queueRetry);
                QVERIFY(!compTx.activeRequestChanged);
                QVERIFY(compTx.settleFailed);
                QVERIFY(store.hasActiveRequest());
                QVERIFY(!store.hasActiveSession());
                QVERIFY(!store.canRetry());
                const auto settleTx = store.settleActive(PolkitPhase::Failed);
                QVERIFY(settleTx.accepted);
                QVERIFY(settleTx.activeRequestChanged);
                QVERIFY(settleTx.emitAuthenticationCompleted);
                QVERIFY(!settleTx.gainedAuthorization);
                QCOMPARE(store.phase(), PolkitPhase::Failed);
                QVERIFY(!store.hasActiveRequest());
            }
        }
    }

    void unavailableRequiresExplicitBoundedRetry()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest());

        for (int attempt = 0; attempt < PolkitStore::kMaximumAttempts; ++attempt) {
            const auto authTx = store.beginAuthenticate(true);
            QVERIFY(authTx.accepted);
            // Simulate null session factory (session never attached, completes immediately with false).
            const auto compTx = store.onSessionCompleted(authTx.sessionGeneration, false);
            QVERIFY(compTx.accepted);
            QVERIFY(!compTx.stopSession);

            if (attempt + 1 < PolkitStore::kMaximumAttempts) {
                QCOMPARE(store.phase(), PolkitPhase::Unavailable);
                QVERIFY(store.canRetry());
                QVERIFY(!store.beginAuthenticate(true).accepted);
                const auto retryTx = store.beginRetry();
                QVERIFY(retryTx.accepted);
                QVERIFY(retryTx.stateChanged);
                QCOMPARE(store.phase(), PolkitPhase::Starting);
            } else {
                QVERIFY(compTx.settleFailed);
                QVERIFY(!store.canRetry());
                QVERIFY(!store.beginRetry().accepted);
                const auto settleTx = store.settleActive(PolkitPhase::Failed);
                QVERIFY(settleTx.accepted);
                QCOMPARE(store.phase(), PolkitPhase::Failed);
            }
        }
    }

    void selectIdentityAndStaleSessionGuards()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest());
        const auto authTx = store.beginAuthenticate(true);
        QVERIFY(store.attachSession(authTx.sessionGeneration));
        QVERIFY(store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Password:"), false).accepted);

        // Out-of-range and same-index selections are rejected.
        QVERIFY(!store.selectIdentity(-1).accepted);
        QVERIFY(!store.selectIdentity(2).accepted);
        QVERIFY(!store.selectIdentity(0).accepted);

        const auto switchTx = store.selectIdentity(1);
        QVERIFY(switchTx.accepted);
        QVERIFY(switchTx.stopSession);
        QVERIFY(switchTx.cancelSession);
        QVERIFY(switchTx.stateChanged);
        QCOMPARE(switchTx.identityIndex, 1);
        QCOMPARE(store.selectedIdentity(), 1);
        QCOMPARE(store.phase(), PolkitPhase::Starting);
        QVERIFY(!store.hasActiveSession());

        // Old session callbacks are rejected.
        QVERIFY(!store.isCurrentSession(authTx.sessionGeneration));
        QVERIFY(!store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Stale"), false).accepted);
        QVERIFY(!store.onSessionError(authTx.sessionGeneration));
        QVERIFY(!store.onSessionCompleted(authTx.sessionGeneration, true).accepted);
    }

    void directAttachAfterSelectIdentityAndRetryClearsFlags()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest());
        const auto authTx = store.beginAuthenticate(true);
        QVERIFY(store.attachSession(authTx.sessionGeneration));
        QVERIFY(store.onPromptRequested(authTx.sessionGeneration, QStringLiteral("Password:"), false).accepted);
        QVERIFY(store.onRespond().accepted);
        QVERIFY(store.onSessionError(authTx.sessionGeneration));
        QVERIFY(store.answered());
        QVERIFY(store.sawError());

        // Switching identity clears answered and sawError flags so a direct attach
        // starts clean.
        const auto switchTx = store.selectIdentity(1);
        QVERIFY(switchTx.accepted);
        QVERIFY(!store.answered());
        QVERIFY(!store.sawError());
        QVERIFY(store.attachSession(switchTx.sessionGeneration));

        // Unanswered failure on the new identity must enter Unavailable and emit
        // an error because stale answered/sawError flags were cleared.
        const auto unavailTx = store.onSessionCompleted(switchTx.sessionGeneration, false);
        QVERIFY(unavailTx.accepted);
        QVERIFY(unavailTx.emitAuthenticationError);
        QCOMPARE(store.phase(), PolkitPhase::Unavailable);

        // Retrying advances sessionGeneration and accepts direct attachSession().
        const auto retryTx = store.beginRetry();
        QVERIFY(retryTx.accepted);
        QVERIFY(retryTx.sessionGeneration != unavailTx.sessionGeneration);
        QVERIFY(!store.answered());
        QVERIFY(!store.sawError());
        QVERIFY(store.attachSession(retryTx.sessionGeneration));
        QVERIFY(store.onSessionCompleted(retryTx.sessionGeneration, true).gainedAuthorization);
    }

    void emptyIdentitiesOrMissingFactoryFailsImmediately()
    {
        PolkitStore store;
        (void)store.beginRequest(sampleRequest(QStringLiteral("empty-id"), {}));
        const auto failTx = store.beginAuthenticate(true);
        QVERIFY(failTx.accepted);
        QVERIFY(failTx.settleFailed);
        QVERIFY(failTx.activeRequestChanged);
        QVERIFY(failTx.emitAuthenticationCompleted);
        QVERIFY(!failTx.gainedAuthorization);
        QCOMPARE(store.phase(), PolkitPhase::Failed);
        QVERIFY(!store.hasActiveRequest());

        (void)store.beginRequest(sampleRequest());
        const auto noFactoryTx = store.beginAuthenticate(false);
        QVERIFY(noFactoryTx.accepted);
        QVERIFY(noFactoryTx.settleFailed);
        QCOMPARE(store.phase(), PolkitPhase::Failed);
    }

    void reservedRequestAndReplacementSemantics()
    {
        PolkitStore store;
        const uint64_t g1 = store.reserveRequestGeneration();
        const uint64_t g2 = store.reserveRequestGeneration();
        QVERIFY(g1 != 0 && g2 != 0 && g1 != g2);

        // Stale reserved generation is rejected.
        QVERIFY(!store.activateReservedRequest(g1, sampleRequest(QStringLiteral("stale"))).accepted);
        QVERIFY(!store.activateReservedRequest(0, sampleRequest(QStringLiteral("zero"))).accepted);

        const auto okTx = store.activateReservedRequest(g2, sampleRequest(QStringLiteral("current")));
        QVERIFY(okTx.accepted);
        QCOMPARE(store.cold().cookie, QStringLiteral("current"));

        // Non-terminal settleActive outcomes are rejected.
        QVERIFY(!store.settleActive(PolkitPhase::Idle).accepted);
        QVERIFY(!store.settleActive(PolkitPhase::Prompt).accepted);

        // Replacing via beginRequest cancels the old request cleanly.
        const auto replaceTx = store.beginRequest(sampleRequest(QStringLiteral("replacement")));
        QVERIFY(replaceTx.accepted);
        QVERIFY(replaceTx.completePreviousResult);
        QVERIFY(replaceTx.emitAuthenticationCancelled);
        QCOMPARE(store.cold().cookie, QStringLiteral("replacement"));
    }
};

QTEST_GUILESS_MAIN(PolkitStoreTest)
#include "test_polkitstore.moc"
