// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "AudioSpectrumStore.h"

#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <vector>

namespace PhosphorAudio {
class IAudioSpectrumProvider;
}

// One analyzer per QML engine, shared by every visible media surface.
// Thin QObject boundary adapter over AudioSpectrumStore.
class AudioSpectrum : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList samples READ samples NOTIFY samplesChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(int consumers READ consumers NOTIFY consumersChanged)

public:
    explicit AudioSpectrum(QObject* parent = nullptr);
    explicit AudioSpectrum(PhosphorAudio::IAudioSpectrumProvider* provider, QObject* parent);
    ~AudioSpectrum() override;

    QVariantList samples() const;
    bool available() const;
    int consumers() const
    {
        return static_cast<int>(m_store.activeConsumerCount());
    }

    Q_INVOKABLE void setActive(QObject* consumer, bool active);
    Q_INVOKABLE float sampleAt(float normalizedPosition) const noexcept;

    [[nodiscard]] const AudioSpectrumStore& store() const noexcept
    {
        return m_store;
    }

Q_SIGNALS:
    void samplesChanged();
    void consumersChanged();

private:
    struct ConsumerBinding
    {
        const QObject* key = nullptr;
        SpectrumConsumerHandle handle;
    };

    void applyUpdate(SpectrumConsumerUpdate update);

    QPointer<PhosphorAudio::IAudioSpectrumProvider> m_provider;
    AudioSpectrumStore m_store;
    std::vector<ConsumerBinding> m_bindings;
    mutable QVariantList m_samplesCache;
    mutable bool m_samplesDirty = false;
};
