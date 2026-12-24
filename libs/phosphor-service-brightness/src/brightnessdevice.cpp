// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <PhosphorServiceBrightness/BrightnessDevice.h>

#include "brightnesshost_p.h"

#include <PhosphorDBus/Client.h>

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileSystemWatcher>
#include <QLoggingCategory>
#include <QPointer>

#include <algorithm>
#include <string>
#include <utility>

Q_LOGGING_CATEGORY(lcBrightnessDevice, "phosphor.service.brightness.device")

namespace {
constexpr auto kSessionIface = "org.freedesktop.login1.Session";

QString joinPath(const QString& dir, QLatin1StringView leaf)
{
    if (dir.isEmpty() || dir.endsWith(QLatin1Char('/'))) {
        return dir + leaf;
    }
    return dir + QLatin1Char('/') + leaf;
}

std::string toUtf8StdString(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}
} // namespace

namespace PhosphorServiceBrightness {

static_assert(static_cast<int>(BrightnessKind::Display) == static_cast<int>(BrightnessDevice::Display));
static_assert(static_cast<int>(BrightnessKind::Keyboard) == static_cast<int>(BrightnessDevice::Keyboard));
static_assert(static_cast<int>(BrightnessKind::ExternalDisplay) == static_cast<int>(BrightnessDevice::ExternalDisplay));

class BrightnessDevice::Private
{
public:
    BrightnessDevice* owner = nullptr;

    // Host-backed facade state (null/invalid for standalone instances).
    QPointer<BrightnessHost> host;
    BrightnessDeviceHandle handle;
    bool hasSessionOverride = false;
    QString sessionPathOverride;

    // Standalone state (also used as fallback snapshot if detached from host).
    QDBusConnection bus;
    QString service;
    QString sessionPath;
    Kind kind = Display;
    QString id;
    QString name;
    QString sysfsDir;
    QString brightnessPath;
    std::string brightnessPathUtf8;

    int brightness = 0;
    int maxBrightness = 0;

    // Standalone sysfs watcher only (host-backed devices share one watcher on the host).
    std::unique_ptr<QFileSystemWatcher> watcher;
    // Standalone external-display setter only.
    std::function<void(int)> externalSetter;

    explicit Private(QDBusConnection connection)
        : bus(std::move(connection))
    {
    }

    [[nodiscard]] bool isHostBacked() const noexcept
    {
        return host != nullptr && handle.isValid();
    }

    [[nodiscard]] QString subsystem() const
    {
        return kind == Keyboard ? QStringLiteral("leds") : QStringLiteral("backlight");
    }

    void readStandaloneBrightness()
    {
        int32_t value = brightness;
        if (!BrightnessStore::readSysfsIntFile(brightnessPathUtf8.c_str(), value)) {
            return;
        }
        if (value != brightness) {
            brightness = value;
            Q_EMIT owner->brightnessChanged();
        }
    }

    void detachFromHost()
    {
        if (host && handle.isValid()) {
            if (const BrightnessDeviceHot* hot = host->store().hot(handle)) {
                brightness = hot->brightness;
                maxBrightness = hot->maxBrightness;
                kind = static_cast<Kind>(hot->kind);
            }
            if (const BrightnessDeviceCold* cold = host->store().cold(handle)) {
                id = cold->id;
                name = cold->name;
                sysfsDir = cold->sysfsDir;
                brightnessPath = cold->brightnessPath;
                brightnessPathUtf8 = cold->brightnessPathUtf8;
            }
        }
        host.clear();
        handle = {};
    }
};

BrightnessDevice::BrightnessDevice(BrightnessHost* host, BrightnessDeviceHandle handle, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(QDBusConnection(QString())))
{
    d->owner = this;
    d->host = host;
    d->handle = handle;
}

BrightnessDevice::BrightnessDevice(QDBusConnection connection, QString service, QString sessionPath, Kind kind,
                                   QString name, QString sysfsDir, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(std::move(connection)))
{
    d->owner = this;
    d->service = std::move(service);
    d->sessionPath = std::move(sessionPath);
    d->kind = kind;
    d->name = std::move(name);
    d->id = d->name;
    d->sysfsDir = std::move(sysfsDir);
    d->brightnessPath = joinPath(d->sysfsDir, QLatin1StringView("brightness"));
    d->brightnessPathUtf8 = toUtf8StdString(d->brightnessPath);

    const std::string maxPathUtf8 = toUtf8StdString(joinPath(d->sysfsDir, QLatin1StringView("max_brightness")));
    int32_t maxVal = 0;
    (void)BrightnessStore::readSysfsIntFile(maxPathUtf8.c_str(), maxVal);
    d->maxBrightness = maxVal;

    int32_t curVal = 0;
    (void)BrightnessStore::readSysfsIntFile(d->brightnessPathUtf8.c_str(), curVal);
    d->brightness = curVal;

    d->watcher = std::make_unique<QFileSystemWatcher>();
    if (d->watcher->addPath(d->brightnessPath)) {
        connect(d->watcher.get(), &QFileSystemWatcher::fileChanged, this, [this](const QString& path) {
            QPointer<BrightnessDevice> selfGuard(this);
            d->readStandaloneBrightness();
            if (!selfGuard || !d->watcher) {
                return;
            }
            if (!d->watcher->files().contains(path) && !d->watcher->addPath(path)) {
                qCDebug(lcBrightnessDevice) << "lost brightness watch for" << d->name << "; external changes untracked";
            }
        });
    } else {
        d->watcher.reset();
        qCDebug(lcBrightnessDevice) << "could not watch brightness for" << d->name << "; external changes untracked";
    }
}

BrightnessDevice::BrightnessDevice(QString id, QString name, int brightness, int maxBrightness,
                                   std::function<void(int)> setter, QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Private>(QDBusConnection(QString())))
{
    d->owner = this;
    d->kind = ExternalDisplay;
    d->id = std::move(id);
    d->name = std::move(name);
    d->maxBrightness = maxBrightness;
    d->brightness = maxBrightness > 0 ? std::clamp(brightness, 0, maxBrightness) : brightness;
    d->externalSetter = std::move(setter);
}

BrightnessDevice::~BrightnessDevice() = default;

BrightnessDeviceHandle BrightnessDevice::handle() const
{
    return d->handle;
}

QString BrightnessDevice::id() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceCold* cold = d->host->store().cold(d->handle)) {
            return cold->id;
        }
    }
    return d->id;
}

QString BrightnessDevice::name() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceCold* cold = d->host->store().cold(d->handle)) {
            return cold->name;
        }
    }
    return d->name;
}

BrightnessDevice::Kind BrightnessDevice::kind() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceHot* hot = d->host->store().hot(d->handle)) {
            return static_cast<Kind>(hot->kind);
        }
    }
    return d->kind;
}

int BrightnessDevice::brightness() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceHot* hot = d->host->store().hot(d->handle)) {
            return hot->brightness;
        }
    }
    return d->brightness;
}

int BrightnessDevice::maxBrightness() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceHot* hot = d->host->store().hot(d->handle)) {
            return hot->maxBrightness;
        }
    }
    return d->maxBrightness;
}

qreal BrightnessDevice::percentage() const
{
    if (d->isHostBacked()) {
        if (const BrightnessDeviceHot* hot = d->host->store().hot(d->handle)) {
            return hot->percentage();
        }
    }
    return BrightnessStore::computePercentage(d->brightness, d->maxBrightness);
}

void BrightnessDevice::setBrightness(int value)
{
    if (d->isHostBacked()) {
        BrightnessHostInternal::setDeviceBrightness(d->host.data(), d->handle, value,
                                                    d->hasSessionOverride ? &d->sessionPathOverride : nullptr);
        return;
    }
    if (d->maxBrightness <= 0) {
        return;
    }
    const int clamped = BrightnessStore::clampBrightness(value, d->maxBrightness);
    if (d->kind == ExternalDisplay) {
        if (auto setter = d->externalSetter) {
            setter(clamped);
        }
        return;
    }
    if (d->sessionPath.isEmpty() || !d->bus.isConnected()) {
        qCDebug(lcBrightnessDevice) << "no logind session; brightness write inert for" << d->name;
        Q_EMIT writeFailed();
        return;
    }
    PhosphorDBus::Client session(d->bus, d->service, d->sessionPath, &lcBrightnessDevice());
    auto* reply =
        new QDBusPendingCallWatcher(session.asyncCall(QLatin1String(kSessionIface), QStringLiteral("SetBrightness"),
                                                      {d->subsystem(), d->name, static_cast<uint>(clamped)}),
                                    this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* call) {
        call->deleteLater();
        if (call->isError()) {
            qCWarning(lcBrightnessDevice) << "SetBrightness failed:" << call->error().message();
            Q_EMIT writeFailed();
        }
    });
}

void BrightnessDevice::setPercentage(qreal percentage)
{
    int32_t raw = 0;
    if (!BrightnessStore::percentageToBrightness(percentage, maxBrightness(), raw)) {
        return;
    }
    setBrightness(raw);
}

void BrightnessDevice::refresh()
{
    if (d->isHostBacked()) {
        BrightnessHostInternal::refreshDevice(d->host.data(), d->handle);
        return;
    }
    if (d->kind != ExternalDisplay) {
        d->readStandaloneBrightness();
    }
}

void BrightnessDevice::applyExternalValue(int brightness)
{
    if (d->isHostBacked()) {
        BrightnessHostInternal::applyExternalValue(d->host.data(), d->handle, brightness);
        return;
    }
    if (d->maxBrightness <= 0) {
        return;
    }
    const int clamped = BrightnessStore::clampBrightness(brightness, d->maxBrightness);
    if (clamped == d->brightness) {
        return;
    }
    d->brightness = clamped;
    Q_EMIT brightnessChanged();
}

void BrightnessDevice::setSessionPath(const QString& sessionPath)
{
    if (d->isHostBacked()) {
        d->hasSessionOverride = true;
        d->sessionPathOverride = sessionPath;
        return;
    }
    d->sessionPath = sessionPath;
}

BrightnessDevice* BrightnessHostInternal::createHostFacade(BrightnessHost* host, BrightnessDeviceHandle handle)
{
    return new BrightnessDevice(host, handle, host);
}

void BrightnessHostInternal::detachFacade(BrightnessDevice* device)
{
    if (device && device->d) {
        device->d->detachFromHost();
    }
}

void BrightnessHostInternal::emitFacadeBrightnessChanged(BrightnessDevice* device)
{
    if (device) {
        Q_EMIT device->brightnessChanged();
    }
}

void BrightnessHostInternal::emitFacadeWriteFailed(BrightnessDevice* device)
{
    if (device) {
        Q_EMIT device->writeFailed();
    }
}

} // namespace PhosphorServiceBrightness
