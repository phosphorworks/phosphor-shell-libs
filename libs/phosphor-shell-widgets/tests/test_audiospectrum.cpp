// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include "../src/AudioSpectrum.h"
#include <PhosphorAudio/IAudioSpectrumProvider.h>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest>
#include <limits>
class FakeSpectrum : public PhosphorAudio::IAudioSpectrumProvider
{
public:
    bool isAvailable() const override
    {
        return true;
    }
    void start() override
    {
        ++starts;
        running = true;
    }
    void stop() override
    {
        ++stops;
        running = false;
    }
    bool isRunning() const override
    {
        return running;
    }
    PhosphorAudio::SpectrumOptions options() const override
    {
        return config;
    }
    void setOptions(const PhosphorAudio::SpectrumOptions& value) override
    {
        config = value;
    }
    QVector<float> spectrum() const override
    {
        return {};
    }
    PhosphorAudio::SpectrumOptions config;
    int starts = 0, stops = 0;
    bool running = false;
};
class TestAudioSpectrum : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void sharesCaptureAndReleasesDestroyedConsumers()
    {
        FakeSpectrum provider;
        AudioSpectrum spectrum(&provider, nullptr);
        QObject bar;
        spectrum.setActive(&bar, true);
        spectrum.setActive(&bar, true);
        QCOMPARE(provider.starts, 1);
        {
            QObject popup;
            spectrum.setActive(&popup, true);
            QCOMPARE(provider.starts, 1);
            spectrum.setActive(&bar, false);
            QCOMPARE(provider.stops, 0);
            QCOMPARE(spectrum.consumers(), 1);
        }
        QCOMPARE(provider.stops, 1);
        QCOMPARE(spectrum.consumers(), 0);
        QVERIFY(spectrum.samples().isEmpty());
        spectrum.setActive(&bar, true);
        QCOMPARE(provider.starts, 2);
        spectrum.setActive(&bar, false);
        QCOMPARE(provider.stops, 2);
    }
    void boundsAndSanitizesSamples()
    {
        FakeSpectrum provider;
        AudioSpectrum spectrum(&provider, nullptr);
        Q_EMIT provider.spectrumUpdated({-1, 2, std::numeric_limits<float>::quiet_NaN(), 0.5});
        QCOMPARE(spectrum.samples(), QVariantList({0.0f, 1.0f, 0.0f, 0.5f}));
        Q_EMIT provider.spectrumUpdated(QVector<float>(200, 0.5f));
        QCOMPARE(spectrum.samples().size(), 64);
        QCOMPARE(provider.config.barCount, 48);
        QCOMPARE(provider.config.framerate, 30);
        QCOMPARE(spectrum.sampleAt(0.5f), 0.5f);
    }

    void ignoresNullProviderAndUnknownInactiveConsumer()
    {
        AudioSpectrum spectrum(nullptr, nullptr);
        QVERIFY(!spectrum.available());
        QObject consumer;
        spectrum.setActive(&consumer, false);
        QCOMPARE(spectrum.consumers(), 0);
        spectrum.setActive(&consumer, true);
        QCOMPARE(spectrum.consumers(), 1);
        spectrum.setActive(&consumer, false);
        QCOMPARE(spectrum.consumers(), 0);
    }

    void keepsFreshSamplesWhenStopReentrantlyRestarts()
    {
        struct ReentrantProvider final : FakeSpectrum
        {
            AudioSpectrum* target = nullptr;
            QObject* replacement = nullptr;
            void stop() override
            {
                FakeSpectrum::stop();
                if (target && replacement) {
                    AudioSpectrum* const currentTarget = target;
                    QObject* const currentReplacement = replacement;
                    target = nullptr;
                    replacement = nullptr;
                    currentTarget->setActive(currentReplacement, true);
                    Q_EMIT spectrumUpdated({0.75f});
                }
            }
        };

        ReentrantProvider provider;
        AudioSpectrum spectrum(&provider, nullptr);
        QObject first;
        QObject second;
        provider.target = &spectrum;
        provider.replacement = &second;
        const auto resetGuard = qScopeGuard([&provider] {
            provider.target = nullptr;
            provider.replacement = nullptr;
        });

        spectrum.setActive(&first, true);
        spectrum.setActive(&first, false);
        QCOMPARE(spectrum.consumers(), 1);
        QCOMPARE(spectrum.samples(), QVariantList{QVariant::fromValue(0.75f)});

        spectrum.setActive(&second, false);
        QCOMPARE(spectrum.consumers(), 0);
        QVERIFY(spectrum.samples().isEmpty());
    }

    void retainsUnmutatedSnapshotAndSuppressesEmptyStopSignal()
    {
        FakeSpectrum provider;
        AudioSpectrum spectrum(&provider, nullptr);
        QObject consumer;
        QSignalSpy samplesSpy(&spectrum, &AudioSpectrum::samplesChanged);

        // Stopping with no prior samples suppresses a no-op samplesChanged signal.
        spectrum.setActive(&consumer, true);
        spectrum.setActive(&consumer, false);
        QCOMPARE(samplesSpy.count(), 0);

        // Retained QVariantList snapshots remain intact across later updates.
        spectrum.setActive(&consumer, true);
        Q_EMIT provider.spectrumUpdated({0.2f, 0.8f});
        const QVariantList firstSnapshot = spectrum.samples();
        QCOMPARE(firstSnapshot, QVariantList({QVariant::fromValue(0.2f), QVariant::fromValue(0.8f)}));

        Q_EMIT provider.spectrumUpdated({0.9f, 0.1f});
        const QVariantList secondSnapshot = spectrum.samples();
        QCOMPARE(firstSnapshot, QVariantList({QVariant::fromValue(0.2f), QVariant::fromValue(0.8f)}));
        QCOMPARE(secondSnapshot, QVariantList({QVariant::fromValue(0.9f), QVariant::fromValue(0.1f)}));

        // Stopping after samples arrived clears them and emits samplesChanged once.
        const int beforeStop = samplesSpy.count();
        spectrum.setActive(&consumer, false);
        QCOMPARE(samplesSpy.count(), beforeStop + 1);
        QVERIFY(spectrum.samples().isEmpty());
    }

    void destructorStopsRunningProviderAndDisconnects()
    {
        FakeSpectrum provider;
        QObject consumer;
        {
            AudioSpectrum spectrum(&provider, nullptr);
            spectrum.setActive(&consumer, true);
            QCOMPARE(provider.starts, 1);
            QVERIFY(provider.isRunning());
        }
        QCOMPARE(provider.stops, 1);
        QVERIFY(!provider.isRunning());
        // Emitting after AudioSpectrum teardown must not crash or access freed state.
        Q_EMIT provider.spectrumUpdated({0.4f, 0.6f});
    }
};
QTEST_GUILESS_MAIN(TestAudioSpectrum)
#include "test_audiospectrum.moc"
