// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServicePolkit/PolkitAgent.h>

#include <PhosphorServicePolkit/AuthRequest.h>

#include "authenticationsession_p.h"
#include "polkitdecode.h"

#include <polkitqt1-agent-listener.h>
#include <polkitqt1-agent-session.h>
#include <polkitqt1-details.h>
#include <polkitqt1-identity.h>
#include <polkitqt1-subject.h>

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>

#include <utility>

namespace {
constexpr auto kDefaultObjectPath = "/org/phosphor_works/PhosphorServicePolkit/AuthenticationAgent";
Q_LOGGING_CATEGORY(lcPolkitAgent, "phosphor.service.polkit")
} // namespace

namespace PhosphorServicePolkit {

static_assert(static_cast<int>(PolkitAgent::Phase::Idle) == static_cast<int>(PolkitPhase::Idle));
static_assert(static_cast<int>(PolkitAgent::Phase::Starting) == static_cast<int>(PolkitPhase::Starting));
static_assert(static_cast<int>(PolkitAgent::Phase::Prompt) == static_cast<int>(PolkitPhase::Prompt));
static_assert(static_cast<int>(PolkitAgent::Phase::Checking) == static_cast<int>(PolkitPhase::Checking));
static_assert(static_cast<int>(PolkitAgent::Phase::Unavailable) == static_cast<int>(PolkitPhase::Unavailable));
static_assert(static_cast<int>(PolkitAgent::Phase::Failed) == static_cast<int>(PolkitPhase::Failed));
static_assert(static_cast<int>(PolkitAgent::Phase::Success) == static_cast<int>(PolkitPhase::Success));
static_assert(static_cast<int>(PolkitAgent::Phase::Cancelled) == static_cast<int>(PolkitPhase::Cancelled));

namespace {

constexpr PolkitPhase toStorePhase(PolkitAgent::Phase phase) noexcept
{
    return static_cast<PolkitPhase>(phase);
}

constexpr PolkitAgent::Phase toAgentPhase(PolkitPhase phase) noexcept
{
    return static_cast<PolkitAgent::Phase>(phase);
}

} // namespace

class NativeAuthenticationSession : public detail::AuthenticationSession
{
public:
    NativeAuthenticationSession(const PolkitQt1::Identity& identity, const QString& cookie, QObject* parent)
        : AuthenticationSession(parent)
        , m_session(new PolkitQt1::Agent::Session(identity, cookie, nullptr, this))
    {
        connect(m_session, &PolkitQt1::Agent::Session::request, this, &AuthenticationSession::requested);
        connect(m_session, &PolkitQt1::Agent::Session::showError, this, &AuthenticationSession::error);
        connect(m_session, &PolkitQt1::Agent::Session::showInfo, this, &AuthenticationSession::info);
        connect(m_session, &PolkitQt1::Agent::Session::completed, this, [this](bool gained) {
            // polkit-qt releases its native session immediately after this
            // signal. Never call cancel() on that completed native object.
            m_finished = true;
            Q_EMIT completed(gained);
        });
    }
    void initiate() override
    {
        m_session->initiate();
    }
    void respond(const QString& response) override
    {
        m_session->setResponse(response);
    }
    void cancel() override
    {
        if (!m_finished)
            m_session->cancel();
    }

private:
    PolkitQt1::Agent::Session* m_session;
    bool m_finished = false;
};

class ListenerImpl : public PolkitQt1::Agent::Listener
{
public:
    explicit ListenerImpl(PolkitAgent* facade)
        : m_facade(facade)
    {
    }
    void initiateAuthentication(const QString& actionId, const QString& message, const QString& iconName,
                                const PolkitQt1::Details& details, const QString& cookie,
                                const PolkitQt1::Identity::List& identities,
                                PolkitQt1::Agent::AsyncResult* result) override;
    bool initiateAuthenticationFinish() override
    {
        return true;
    }
    void cancelAuthentication() override
    {
        m_facade->cancel();
    }

private:
    PolkitAgent* m_facade;
};

class PolkitAgent::Private
{
public:
    PolkitStore store;
    // Listener construction/registration has GLib side effects. Keep it lazy
    // so a bare agent and the conversation tests never claim a real session.
    std::unique_ptr<ListenerImpl> listener;
    AuthRequest* request = nullptr;
    QPointer<detail::AuthenticationSession> session;
    std::function<detail::AuthenticationSession*(int, QObject*)> sessionFactory;
    std::function<void()> completeResult;

    Private(QString sid, QString path)
        : store(std::move(sid), std::move(path))
    {
    }
};

PolkitAgent::PolkitAgent(QObject* parent)
    : PolkitAgent(QString(), defaultObjectPath(), parent)
{
}

PolkitAgent::PolkitAgent(QString sessionId, QString objectPath, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(sessionId), std::move(objectPath)))
{
}

PolkitAgent::~PolkitAgent()
{
    stopSession(true);
    d->request = nullptr;
    d->sessionFactory = {};
    // Destroy the polkit listener before resolving AsyncResult so a synchronous
    // replacement callback cannot re-enter a destructing agent.
    d->listener.reset();
    if (auto complete = std::exchange(d->completeResult, {}))
        complete();
}

bool PolkitAgent::registered() const
{
    return d->store.registered();
}

QString PolkitAgent::defaultObjectPath()
{
    return QLatin1String(kDefaultObjectPath);
}

bool PolkitAgent::registerAgent()
{
    if (d->store.registered())
        return true;
    const QString& sessionId = d->store.cold().sessionId;
    const PolkitQt1::UnixSessionSubject subject = sessionId.isEmpty()
        ? PolkitQt1::UnixSessionSubject(static_cast<qint64>(QCoreApplication::applicationPid()))
        : PolkitQt1::UnixSessionSubject(sessionId);
    if (!d->listener)
        d->listener = std::make_unique<ListenerImpl>(this);
    const bool ok = d->listener->registerListener(subject, d->store.cold().objectPath);
    if (!ok)
        qCInfo(lcPolkitAgent) << "could not register as the authentication agent for the session; staying inert";
    const QPointer<PolkitAgent> selfGuard(this);
    if (d->store.setRegistered(ok))
        Q_EMIT registeredChanged();
    return selfGuard ? d->store.registered() : ok;
}

AuthRequest* PolkitAgent::activeRequest() const
{
    return d->request;
}

PolkitAgent::Phase PolkitAgent::phase() const
{
    return toAgentPhase(d->store.phase());
}

bool PolkitAgent::inputReady() const
{
    return d->store.inputReady();
}

bool PolkitAgent::busy() const
{
    return d->store.busy();
}

bool PolkitAgent::canRetry() const
{
    return d->store.canRetry();
}

const PolkitStore& PolkitAgent::store() const noexcept
{
    return d->store;
}

void PolkitAgent::authenticate()
{
    if (!d->request)
        return;

    const QPointer<PolkitAgent> selfGuard(this);
    const QPointer<AuthRequest> request(d->request);
    const PolkitTransition tx = d->store.beginAuthenticate(static_cast<bool>(d->sessionFactory));
    if (!tx.accepted)
        return;

    if (tx.settleFailed) {
        AuthRequest* oldRequest = std::exchange(d->request, nullptr);
        auto complete = std::exchange(d->completeResult, {});
        d->sessionFactory = {};
        detachSession(tx.cancelSession);
        finishSettle(tx, oldRequest, std::move(complete));
        return;
    }

    if (tx.stateChanged) {
        Q_EMIT stateChanged();
        if (!selfGuard || d->request != request || d->store.requestGeneration() != tx.requestGeneration
            || d->store.sessionGeneration() != tx.sessionGeneration || d->store.phase() != PolkitPhase::Starting)
            return;
    }

    auto* session = d->sessionFactory(tx.identityIndex, this);
    if (!selfGuard)
        return;
    if (d->request != request || d->store.requestGeneration() != tx.requestGeneration
        || d->store.sessionGeneration() != tx.sessionGeneration) {
        if (const QPointer<detail::AuthenticationSession> sessionGuard(session); sessionGuard) {
            sessionGuard->cancel();
            if (sessionGuard)
                sessionGuard->deleteLater();
        }
        return;
    }
    if (!session) {
        onSessionCompleted(tx.sessionGeneration, false);
        return;
    }
    if (!d->store.attachSession(tx.sessionGeneration)) {
        const QPointer<detail::AuthenticationSession> sessionGuard(session);
        sessionGuard->cancel();
        if (sessionGuard)
            sessionGuard->deleteLater();
        return;
    }

    d->session = session;
    const uint64_t requestGen = tx.requestGeneration;
    const uint64_t sessionGen = tx.sessionGeneration;
    const auto current = [this, selfGuard, request, session, requestGen, sessionGen] {
        return selfGuard && request && d->request == request && d->session == session
            && d->store.requestGeneration() == requestGen && d->store.isCurrentSession(sessionGen);
    };

    connect(session, &detail::AuthenticationSession::requested, this,
            [this, request, current, sessionGen](const QString& prompt, bool echo) {
                if (!current())
                    return;
                const QString promptCopy = prompt;
                const bool promptChanged = (request->m_prompt != promptCopy);
                const bool echoChanged = (request->m_echo != echo);
                request->m_prompt = promptCopy;
                request->m_echo = echo;
                if (promptChanged)
                    Q_EMIT request->promptChanged();
                if (!current())
                    return;
                if (echoChanged)
                    Q_EMIT request->echoChanged();
                if (!current())
                    return;
                const PolkitTransition promptTx = d->store.onPromptRequested(sessionGen, promptCopy, echo);
                if (!promptTx.accepted)
                    return;
                if (promptTx.stateChanged)
                    Q_EMIT stateChanged();
                if (current() && d->store.phase() == PolkitPhase::Prompt
                    && d->store.promptSequence() == promptTx.promptSequence && promptTx.emitPromptRequested)
                    Q_EMIT promptRequested(promptCopy, echo);
            });
    connect(session, &detail::AuthenticationSession::completed, this, [this, current, sessionGen](bool gained) {
        if (current())
            onSessionCompleted(sessionGen, gained);
    });
    connect(session, &detail::AuthenticationSession::error, this, [this, current, sessionGen](const QString& text) {
        if (!current())
            return;
        if (d->store.onSessionError(sessionGen))
            Q_EMIT authenticationError(text);
    });
    connect(session, &detail::AuthenticationSession::info, this, [this, current](const QString& text) {
        if (current())
            Q_EMIT authenticationInfo(text);
    });
    connect(session, &QObject::destroyed, this, [this, selfGuard, request, requestGen, sessionGen] {
        if (selfGuard && request && d->request == request && d->store.requestGeneration() == requestGen
            && d->store.sessionGeneration() == sessionGen) {
            d->session = nullptr;
            onSessionCompleted(sessionGen, false);
        }
    });
    session->initiate();
}

void PolkitAgent::respond(const QString& response)
{
    const QPointer<PolkitAgent> selfGuard(this);
    const QPointer<detail::AuthenticationSession> session = d->session;
    const PolkitTransition tx = d->store.onRespond();
    if (!tx.accepted)
        return;

    if (tx.stateChanged)
        Q_EMIT stateChanged();
    // A state observer may cancel or switch accounts synchronously. Never
    // send this response to a replacement conversation, or queue it for one.
    if (selfGuard && session && d->session == session && d->store.isCurrentSession(tx.sessionGeneration))
        session->respond(response);
}

void PolkitAgent::selectIdentity(int index)
{
    if (d->request)
        d->request->setSelectedIdentity(index);
}

void PolkitAgent::restartIdentity()
{
    if (!d->request)
        return;
    const QPointer<PolkitAgent> selfGuard(this);
    const QPointer<AuthRequest> request = d->request;
    const uint64_t reqGen = d->store.requestGeneration();
    const int newIndex = request->selectedIdentity();
    const PolkitTransition tx = d->store.selectIdentity(newIndex);
    if (!tx.accepted)
        return;

    detachSession(tx.cancelSession);
    if (!selfGuard || d->request != request || d->store.requestGeneration() != reqGen
        || d->store.phase() != PolkitPhase::Starting)
        return;

    if (tx.stateChanged)
        Q_EMIT stateChanged();
    if (!selfGuard || d->request != request || d->store.requestGeneration() != reqGen
        || d->store.sessionGeneration() != tx.sessionGeneration || d->store.phase() != PolkitPhase::Starting)
        return;

    authenticate();
}

void PolkitAgent::retry()
{
    const QPointer<PolkitAgent> selfGuard(this);
    const PolkitTransition tx = d->store.beginRetry();
    if (!tx.accepted)
        return;

    if (tx.stateChanged)
        Q_EMIT stateChanged();
    if (!selfGuard || d->store.requestGeneration() != tx.requestGeneration
        || d->store.sessionGeneration() != tx.sessionGeneration || d->store.phase() != PolkitPhase::Starting)
        return;

    authenticate();
}

void PolkitAgent::cancel()
{
    settleActive(Phase::Cancelled);
}

void PolkitAgent::detachSession(bool cancel)
{
    const QPointer<detail::AuthenticationSession> session = d->session;
    d->session = nullptr;
    if (!session)
        return;
    session->disconnect(this);
    if (cancel)
        session->cancel();
    if (session)
        session->deleteLater();
}

void PolkitAgent::stopSession(bool cancel)
{
    (void)d->store.stopSession();
    detachSession(cancel);
}

void PolkitAgent::onSessionCompleted(uint64_t sessionGeneration, bool gained)
{
    if (!d->request)
        return;

    const QPointer<PolkitAgent> selfGuard(this);
    const QPointer<AuthRequest> request = d->request;
    const PolkitTransition tx = d->store.onSessionCompleted(sessionGeneration, gained);
    if (!tx.accepted)
        return;

    if (tx.activeRequestChanged) {
        AuthRequest* oldRequest = std::exchange(d->request, nullptr);
        auto complete = std::exchange(d->completeResult, {});
        d->sessionFactory = {};
        const QPointer<AuthRequest> oldRequestGuard(oldRequest);
        detachSession(tx.cancelSession);
        if (!selfGuard) {
            if (oldRequestGuard)
                oldRequestGuard->deleteLater();
            if (complete)
                complete();
            return;
        }
        finishSettle(tx, oldRequestGuard.data(), std::move(complete));
        return;
    }

    detachSession(tx.cancelSession);
    if (!selfGuard)
        return;

    const uint64_t reqGen = tx.requestGeneration;
    const uint64_t nextSessionGen = tx.sessionGeneration;
    const auto current = [this, selfGuard, request, reqGen, nextSessionGen] {
        return selfGuard && request && d->request == request && d->store.requestGeneration() == reqGen
            && d->store.sessionGeneration() == nextSessionGen;
    };

    if (tx.settleFailed) {
        if (tx.emitAuthenticationError)
            Q_EMIT authenticationError(QString());
        if (current())
            settleActive(Phase::Failed);
        return;
    }

    if (tx.stateChanged) {
        Q_EMIT stateChanged();
        if (!current())
            return;
    }

    if (tx.emitAuthenticationError) {
        Q_EMIT authenticationError(QString());
        if (!current())
            return;
    }

    if (tx.queueRetry) {
        // Let polkit-qt's completed callback release its native session before
        // initiating the next PAM conversation. The request and its result stay
        // active, and account changes/cancellation invalidate this queued retry.
        QMetaObject::invokeMethod(
            this,
            [this, request, reqGen, nextSessionGen] {
                if (request && d->request == request && d->store.requestGeneration() == reqGen
                    && d->store.sessionGeneration() == nextSessionGen && d->store.phase() == PolkitPhase::Starting)
                    authenticate();
            },
            Qt::QueuedConnection);
    }
}

void PolkitAgent::finishSettle(const PolkitTransition& tx, AuthRequest* request, std::function<void()> complete)
{
    const QPointer<PolkitAgent> selfGuard(this);
    const QPointer<AuthRequest> requestGuard(request);

    if (tx.stateChanged && selfGuard && d->store.requestGeneration() == tx.requestGeneration && !d->request)
        Q_EMIT stateChanged();
    if (selfGuard && d->store.requestGeneration() == tx.requestGeneration && !d->request)
        Q_EMIT activeRequestChanged();
    if (requestGuard)
        requestGuard->deleteLater();
    if (selfGuard && d->store.requestGeneration() == tx.requestGeneration && !d->request) {
        if (tx.emitAuthenticationCancelled)
            Q_EMIT authenticationCancelled();
        else if (tx.emitAuthenticationCompleted)
            Q_EMIT authenticationCompleted(tx.gainedAuthorization);
    }
    // polkit-qt's cancellation callback does not resolve AsyncResult. Every
    // terminal path, including daemon withdrawal, must complete it once.
    if (complete)
        complete();
}

void PolkitAgent::settleActive(Phase outcome)
{
    if (!d->request)
        return;

    const QPointer<PolkitAgent> selfGuard(this);
    const PolkitTransition tx = d->store.settleActive(toStorePhase(outcome));
    if (!tx.accepted)
        return;

    AuthRequest* request = std::exchange(d->request, nullptr);
    const QPointer<AuthRequest> requestGuard(request);
    auto complete = std::exchange(d->completeResult, {});
    d->sessionFactory = {};
    detachSession(tx.cancelSession);
    if (!selfGuard) {
        if (requestGuard)
            requestGuard->deleteLater();
        if (complete)
            complete();
        return;
    }
    finishSettle(tx, requestGuard.data(), std::move(complete));
}

void PolkitAgent::beginRequest(const QString& actionId, const QString& message, const QString& iconName,
                               const QVariantMap& details, const QString& cookie, const QStringList& identities,
                               std::function<detail::AuthenticationSession*(int, QObject*)> factory,
                               std::function<void()> complete)
{
    const QPointer<PolkitAgent> selfGuard(this);
    const uint64_t generation = d->store.reserveRequestGeneration();
    settleActive(Phase::Cancelled);
    // Completing the previous result can synchronously deliver a newer
    // request. That newer request wins; never orphan either result.
    if (!selfGuard || d->store.requestGeneration() != generation) {
        if (complete)
            complete();
        return;
    }

    PolkitRequestData data{actionId, message, iconName, details, cookie, identities};
    const PolkitTransition tx = d->store.activateReservedRequest(generation, std::move(data));
    if (!tx.accepted) {
        if (complete)
            complete();
        return;
    }

    const PolkitCold& cold = d->store.cold();
    auto* request =
        new AuthRequest(cold.actionId, cold.message, cold.iconName, cold.details, cold.cookie, cold.identities, this);
    d->request = request;
    d->sessionFactory = std::move(factory);
    d->completeResult = std::move(complete);
    connect(request, &AuthRequest::selectedIdentityChanged, this, [this, request] {
        if (d->request == request)
            restartIdentity();
    });

    if (tx.stateChanged) {
        Q_EMIT stateChanged();
        if (!selfGuard || d->request != request || d->store.requestGeneration() != generation)
            return;
    }
    Q_EMIT activeRequestChanged();
    if (selfGuard && d->request == request && d->store.requestGeneration() == generation)
        Q_EMIT authenticationRequested(request);
}

void ListenerImpl::initiateAuthentication(const QString& actionId, const QString& message, const QString& iconName,
                                          const PolkitQt1::Details& details, const QString& cookie,
                                          const PolkitQt1::Identity::List& identities,
                                          PolkitQt1::Agent::AsyncResult* result)
{
    // polkit-qt allocates this wrapper for the listener and never deletes it.
    // Keep one owner until the request is resolved; individual PAM sessions
    // need only the cookie and do not own or complete the result.
    auto ownedResult = std::shared_ptr<PolkitQt1::Agent::AsyncResult>(result);
    m_facade->beginRequest(
        actionId, message, iconName, detail::detailsToMap(details), cookie, detail::identityNames(identities),
        [identities, cookie](int index, QObject* parent) -> detail::AuthenticationSession* {
            if (index < 0 || index >= identities.size() || !identities.at(index).isValid())
                return nullptr;
            return new NativeAuthenticationSession(identities.at(index), cookie, parent);
        },
        [ownedResult] {
            if (ownedResult)
                ownedResult->setCompleted();
        });
}

} // namespace PhosphorServicePolkit
