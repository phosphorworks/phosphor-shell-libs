// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceNightLight/NightLight.h>

#include <PhosphorServiceNightLight/ColorTemperature.h>
#include <PhosphorServiceNightLight/GammaBackend.h>
#include <PhosphorServiceNightLight/NightLightStore.h>

#include "waylandgammabackend.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <utility>

namespace PhosphorServiceNightLight {

namespace {

constexpr int kFadeFrameMs = 16;

constexpr ScheduleMode toScheduleMode(NightLight::Mode mode) noexcept
{
    switch (mode) {
    case NightLight::Mode::Constant:
        return ScheduleMode::Constant;
    case NightLight::Mode::Hours:
        return ScheduleMode::Hours;
    case NightLight::Mode::Location:
        return ScheduleMode::Location;
    }
    return ScheduleMode::Hours;
}

constexpr NightLight::Mode fromScheduleMode(ScheduleMode mode) noexcept
{
    switch (mode) {
    case ScheduleMode::Constant:
        return NightLight::Mode::Constant;
    case ScheduleMode::Hours:
        return NightLight::Mode::Hours;
    case ScheduleMode::Location:
        return NightLight::Mode::Location;
    }
    return NightLight::Mode::Hours;
}

} // namespace

class NightLight::Private
{
public:
    Private(NightLight* owner, std::unique_ptr<GammaBackend> gamma, std::function<QDateTime()> now)
        : q(owner)
        , clock(std::move(now))
        , backend(std::move(gamma))
    {
    }

    void syncStateAndBackend(const QPointer<NightLight>& selfGuard);
    void emitDerivedChanges(const QPointer<NightLight>& selfGuard);
    void update(void (NightLight::*primarySignal)() = nullptr);
    void stepFade();

    NightLight* q;
    std::function<QDateTime()> clock;

    NightLightStore store;
    QTimer scheduleTimer;
    QTimer fadeTimer;
    QElapsedTimer fadeClock;

    bool lastInhibited = false;
    bool lastActive = false;
    int lastTarget = ColorTemperature::Neutral;
    int lastCurrent = ColorTemperature::Neutral;
    QDateTime lastNextTransition;
    bool emittingDerived = false;
    bool pendingDerived = false;

    // Destroyed first during teardown while store and timers remain valid.
    std::unique_ptr<GammaBackend> backend;
};

void NightLight::Private::syncStateAndBackend(const QPointer<NightLight>& selfGuard)
{
    const NightLightEvalResult result = store.evaluate(clock());

    switch (result.fadeAction) {
    case FadeTimerAction::Start:
        fadeClock.start();
        fadeTimer.start();
        break;
    case FadeTimerAction::Stop:
        fadeTimer.stop();
        break;
    case FadeTimerAction::Keep:
        break;
    }

    const qint64 clampedWait = std::clamp<qint64>(result.nextWakeMs, 1, std::numeric_limits<int>::max());
    scheduleTimer.start(static_cast<int>(clampedWait));

    if ((result.changes & NightLightChangeCurrent) != 0u) {
        backend->setWhitePoint(whitePoint(store.hot().currentTemperature));
        if (!selfGuard) {
            return;
        }
    }
    backend->setActive(store.shouldHoldBackend());
}

void NightLight::Private::emitDerivedChanges(const QPointer<NightLight>& selfGuard)
{
    if (emittingDerived) {
        pendingDerived = true;
        return;
    }
    emittingDerived = true;
    struct ResetGuard
    {
        const QPointer<NightLight>& alive;
        bool& flag;
        ~ResetGuard()
        {
            if (alive) {
                flag = false;
            }
        }
    } resetGuard{selfGuard, emittingDerived};

    for (;;) {
        pendingDerived = false;
        if (!selfGuard) {
            return;
        }
        if (store.hot().inhibited() != lastInhibited) {
            lastInhibited = store.hot().inhibited();
            Q_EMIT q->inhibitedChanged();
            if (!selfGuard) {
                return;
            }
            if (pendingDerived) {
                continue;
            }
        }
        if (store.cold().nextTransition != lastNextTransition) {
            lastNextTransition = store.cold().nextTransition;
            Q_EMIT q->nextTransitionChanged();
            if (!selfGuard) {
                return;
            }
            if (pendingDerived) {
                continue;
            }
        }
        if (store.hot().active() != lastActive) {
            lastActive = store.hot().active();
            Q_EMIT q->activeChanged();
            if (!selfGuard) {
                return;
            }
            if (pendingDerived) {
                continue;
            }
        }
        if (store.hot().targetTemperature != lastTarget) {
            lastTarget = store.hot().targetTemperature;
            Q_EMIT q->targetTemperatureChanged();
            if (!selfGuard) {
                return;
            }
            if (pendingDerived) {
                continue;
            }
        }
        if (store.hot().currentTemperature != lastCurrent) {
            lastCurrent = store.hot().currentTemperature;
            Q_EMIT q->currentTemperatureChanged();
            if (!selfGuard) {
                return;
            }
            if (pendingDerived) {
                continue;
            }
        }
        if (!pendingDerived) {
            break;
        }
    }
}

void NightLight::Private::update(void (NightLight::*primarySignal)())
{
    QPointer<NightLight> selfGuard(q);
    syncStateAndBackend(selfGuard);
    if (!selfGuard) {
        return;
    }
    if (primarySignal != nullptr) {
        Q_EMIT(q->*primarySignal)();
        if (!selfGuard) {
            return;
        }
    }
    emitDerivedChanges(selfGuard);
}

void NightLight::Private::stepFade()
{
    QPointer<NightLight> selfGuard(q);
    const NightLightFadeResult result = store.stepFade(fadeClock.elapsed());
    if (result.stopFadeTimer) {
        fadeTimer.stop();
    }
    if ((result.changes & NightLightChangeCurrent) != 0u) {
        backend->setWhitePoint(whitePoint(store.hot().currentTemperature));
        if (!selfGuard) {
            return;
        }
    }
    backend->setActive(store.shouldHoldBackend());
    if (!selfGuard) {
        return;
    }
    emitDerivedChanges(selfGuard);
}

NightLight::NightLight(QObject* parent)
    : NightLight(
          std::make_unique<WaylandGammaBackend>(),
          [] {
              return QDateTime::currentDateTime();
          },
          parent)
{
}

NightLight::NightLight(std::unique_ptr<GammaBackend> backend, std::function<QDateTime()> clock, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(this, std::move(backend), std::move(clock)))
{
    Q_ASSERT(d->backend);
    Q_ASSERT(d->clock);
    (void)d->store.setAvailable(d->backend->isAvailable());
    connect(d->backend.get(), &GammaBackend::availableChanged, this, [this] {
        if (!d->store.setAvailable(d->backend->isAvailable())) {
            return;
        }
        d->update(&NightLight::availableChanged);
    });

    d->scheduleTimer.setSingleShot(true);
    connect(&d->scheduleTimer, &QTimer::timeout, this, [this] {
        d->update();
    });
    d->fadeTimer.setInterval(kFadeFrameMs);
    connect(&d->fadeTimer, &QTimer::timeout, this, [this] {
        d->stepFade();
    });

    d->update();
}

NightLight::~NightLight()
{
    if (d && d->backend) {
        d->backend->disconnect(this);
    }
}

const NightLightStore& NightLight::store() const
{
    return d->store;
}

bool NightLight::isAvailable() const
{
    return d->store.hot().available();
}

bool NightLight::isEnabled() const
{
    return d->store.hot().enabled();
}

void NightLight::setEnabled(bool enabled)
{
    if (!d->store.setEnabled(enabled)) {
        return;
    }
    d->update(&NightLight::enabledChanged);
}

NightLight::Mode NightLight::mode() const
{
    return fromScheduleMode(d->store.hot().mode);
}

void NightLight::setMode(Mode mode)
{
    if (!d->store.setMode(toScheduleMode(mode))) {
        return;
    }
    d->update(&NightLight::modeChanged);
}

int NightLight::dayTemperature() const
{
    return d->store.hot().dayTemperature;
}

void NightLight::setDayTemperature(int kelvin)
{
    if (!d->store.setDayTemperature(kelvin)) {
        return;
    }
    d->update(&NightLight::dayTemperatureChanged);
}

int NightLight::nightTemperature() const
{
    return d->store.hot().nightTemperature;
}

void NightLight::setNightTemperature(int kelvin)
{
    if (!d->store.setNightTemperature(kelvin)) {
        return;
    }
    d->update(&NightLight::nightTemperatureChanged);
}

QTime NightLight::eveningStart() const
{
    return d->store.cold().eveningStart;
}

QTime NightLight::morningStart() const
{
    return d->store.cold().morningStart;
}

bool NightLight::setHours(QTime eveningStart, QTime morningStart)
{
    bool changed = false;
    if (!d->store.setHours(eveningStart, morningStart, &changed)) {
        return false;
    }
    if (!changed) {
        return true;
    }
    d->update(&NightLight::hoursChanged);
    return true;
}

int NightLight::transitionDuration() const
{
    return d->store.hot().transitionDuration;
}

void NightLight::setTransitionDuration(int seconds)
{
    if (!d->store.setTransitionDuration(seconds)) {
        return;
    }
    d->update(&NightLight::transitionDurationChanged);
}

bool NightLight::hasLocation() const
{
    return d->store.hot().hasLocation();
}

double NightLight::latitude() const
{
    return d->store.cold().latitude;
}

double NightLight::longitude() const
{
    return d->store.cold().longitude;
}

bool NightLight::setLocation(double latitude, double longitude)
{
    bool changed = false;
    if (!d->store.setLocation(latitude, longitude, &changed)) {
        return false;
    }
    if (!changed) {
        return true;
    }
    d->update(&NightLight::locationChanged);
    return true;
}

void NightLight::clearLocation()
{
    if (!d->store.clearLocation()) {
        return;
    }
    d->update(&NightLight::locationChanged);
}

int NightLight::fadeDuration() const
{
    return d->store.hot().fadeDuration;
}

void NightLight::setFadeDuration(int milliseconds)
{
    if (!d->store.setFadeDuration(milliseconds)) {
        return;
    }
    QPointer<NightLight> selfGuard(this);
    if (d->store.hot().fadeDuration == 0 && d->fadeTimer.isActive()) {
        const NightLightFadeResult result = d->store.stepFade(d->fadeClock.elapsed());
        if (result.stopFadeTimer) {
            d->fadeTimer.stop();
        }
        if ((result.changes & NightLightChangeCurrent) != 0u) {
            d->backend->setWhitePoint(whitePoint(d->store.hot().currentTemperature));
            if (!selfGuard) {
                return;
            }
        }
        d->backend->setActive(d->store.shouldHoldBackend());
        if (!selfGuard) {
            return;
        }
    }
    Q_EMIT fadeDurationChanged();
    if (selfGuard) {
        d->emitDerivedChanges(selfGuard);
    }
}

bool NightLight::isInhibited() const
{
    return d->store.hot().inhibited();
}

bool NightLight::isActive() const
{
    return d->store.hot().active();
}

int NightLight::targetTemperature() const
{
    return d->store.hot().targetTemperature;
}

int NightLight::currentTemperature() const
{
    return d->store.hot().currentTemperature;
}

QDateTime NightLight::nextTransition() const
{
    return d->store.cold().nextTransition;
}

uint NightLight::inhibit(bool untilNextTransition)
{
    if (untilNextTransition) {
        d->store.expireTemporaryInhibitions(d->clock());
    }
    const uint32_t cookie = d->store.addInhibition(untilNextTransition);
    if (cookie == 0u) {
        return 0u;
    }
    d->update();
    return cookie;
}

void NightLight::uninhibit(uint cookie)
{
    if (!d->store.removeInhibition(cookie)) {
        return;
    }
    d->update();
}

void NightLight::refresh()
{
    QPointer<NightLight> selfGuard(this);
    d->backend->retry();
    if (selfGuard) {
        d->update();
    }
}

} // namespace PhosphorServiceNightLight
