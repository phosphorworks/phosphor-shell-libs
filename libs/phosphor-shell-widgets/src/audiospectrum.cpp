// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "AudioSpectrum.h"

#include <PhosphorAudio/PipeWireSpectrumProvider.h>

#include <QPointer>

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

AudioSpectrum::AudioSpectrum(QObject* parent)
    : AudioSpectrum(new PhosphorAudio::PipeWireSpectrumProvider, parent)
{
    m_provider->setParent(this);
}

AudioSpectrum::~AudioSpectrum()
{
    if (m_provider) {
        disconnect(m_provider, nullptr, this, nullptr);
        if (m_provider->isRunning()) {
            m_provider->stop();
        }
    }
}

AudioSpectrum::AudioSpectrum(PhosphorAudio::IAudioSpectrumProvider* provider, QObject* parent)
    : QObject(parent)
    , m_provider(provider)
{
    if (!m_provider) {
        return;
    }

    auto options = m_provider->options();
    options.barCount = 48;
    options.framerate = 30;
    options.channelMode = PhosphorAudio::ChannelMode::MonoAverage;
    options.extraSmoothing = 0.65;
    m_provider->setOptions(options);

    connect(m_provider, &PhosphorAudio::IAudioSpectrumProvider::spectrumUpdated, this,
            [this](const QVector<float>& values) {
                m_store.updateSamples(
                    std::span<const float>(values.constData(), static_cast<std::size_t>(values.size())));
                m_samplesDirty = true;
                Q_EMIT samplesChanged();
            });
}

QVariantList AudioSpectrum::samples() const
{
    if (m_samplesDirty) {
        const auto current = m_store.samples();
        const auto count = static_cast<qsizetype>(current.size());
        if (count == 0) {
            m_samplesCache.clear();
        } else if (!m_samplesCache.isDetached()) {
            QVariantList fresh;
            fresh.reserve(count);
            for (const float value : current) {
                fresh.emplaceBack(value);
            }
            m_samplesCache = std::move(fresh);
        } else {
            if (m_samplesCache.size() != count) {
                m_samplesCache.resize(count);
            }
            for (qsizetype i = 0; i < count; ++i) {
                m_samplesCache[i].setValue(current[static_cast<std::size_t>(i)]);
            }
        }
        m_samplesDirty = false;
    }
    return m_samplesCache;
}

bool AudioSpectrum::available() const
{
    return m_provider ? m_provider->isAvailable() : false;
}

float AudioSpectrum::sampleAt(float normalizedPosition) const noexcept
{
    return m_store.sampleAt(normalizedPosition);
}

void AudioSpectrum::setActive(QObject* consumer, bool active)
{
    if (!consumer) {
        return;
    }

    SpectrumConsumerHandle handle;
    for (const auto& binding : m_bindings) {
        if (binding.key == consumer) {
            handle = binding.handle;
            break;
        }
    }

    if (handle.isNull()) {
        if (!active) {
            return;
        }
        if (m_bindings.size() == m_bindings.capacity()) {
            constexpr std::size_t kMinBindings = 8;
            m_bindings.reserve(std::max(kMinBindings, m_bindings.capacity() * 2));
        }
        handle = m_store.registerConsumer();
        if (handle.isNull()) {
            return;
        }
        m_bindings.push_back({consumer, handle});
        connect(consumer, &QObject::destroyed, this, [this, handle] {
            for (std::size_t i = 0; i < m_bindings.size(); ++i) {
                if (m_bindings[i].handle == handle) {
                    m_bindings[i] = m_bindings.back();
                    m_bindings.pop_back();
                    break;
                }
            }
            applyUpdate(m_store.unregisterConsumer(handle));
        });
    }

    applyUpdate(m_store.setConsumerActive(handle, active));
}

void AudioSpectrum::applyUpdate(SpectrumConsumerUpdate update)
{
    if (update.capture == SpectrumCaptureTransition::None) {
        if (update.countChanged) {
            Q_EMIT consumersChanged();
        }
        return;
    }

    const QPointer<AudioSpectrum> self(this);

    if (update.capture == SpectrumCaptureTransition::Start) {
        if (m_provider) {
            m_provider->start();
        }
    } else if (update.capture == SpectrumCaptureTransition::Stop) {
        if (m_provider) {
            m_provider->stop();
        }
        if (!self) {
            return;
        }
        if (m_store.activeConsumerCount() == 0) {
            const bool hadSamples = m_store.sampleCount() > 0;
            m_store.clearSamples();
            m_samplesCache.clear();
            m_samplesDirty = false;
            if (hadSamples) {
                Q_EMIT samplesChanged();
            }
        }
    }

    if (self && update.countChanged) {
        Q_EMIT consumersChanged();
    }
}
