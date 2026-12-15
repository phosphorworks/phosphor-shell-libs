// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/AccessPointModel.h>
#include <PhosphorServiceNetwork/NetworkConnection.h>
#include <PhosphorServiceNetwork/NetworkConnectionModel.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkDeviceModel.h>
#include <PhosphorServiceNetwork/NetworkHost.h>
#include <PhosphorServiceNetwork/NetworkStore.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QPointer>
#include <QString>
#include <QVariantMap>

#include <cstdint>

namespace PhosphorServiceNetwork {

struct ParsedConnectionSettings
{
    QString id;
    QString uuid;
    QString connectionType;
    QString ssid;
    QString security;
    bool autoConnect = true;
};

inline ParsedConnectionSettings parseConnectionSettingsArg(const QDBusArgument& arg)
{
    ParsedConnectionSettings out;
    if (arg.currentType() != QDBusArgument::MapType) {
        return out;
    }
    arg.beginMap();
    while (!arg.atEnd()) {
        arg.beginMapEntry();
        QString group;
        QVariantMap dict;
        arg >> group >> dict;
        arg.endMapEntry();
        if (group == QLatin1String("connection")) {
            out.id = dict.value(QStringLiteral("id")).toString();
            out.uuid = dict.value(QStringLiteral("uuid")).toString();
            out.connectionType = dict.value(QStringLiteral("type")).toString();
            out.autoConnect = dict.value(QStringLiteral("autoconnect"), true).toBool();
        } else if (group == QLatin1String("802-11-wireless")) {
            out.ssid = QString::fromUtf8(dict.value(QStringLiteral("ssid")).toByteArray());
        } else if (group == QLatin1String("802-11-wireless-security")) {
            out.security = dict.value(QStringLiteral("key-mgmt")).toString();
        }
    }
    arg.endMap();
    return out;
}

inline QString parseIp4AddressFromProps(const QVariantMap& props)
{
    QString address;
    const QVariant value = props.value(QStringLiteral("AddressData"));
    if (value.canConvert<QDBusArgument>()) {
        const auto arg = value.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            arg.beginArray();
            while (!arg.atEnd()) {
                QVariantMap entry;
                arg >> entry;
                if (address.isEmpty()) {
                    address = entry.value(QStringLiteral("address")).toString();
                }
            }
            arg.endArray();
        }
    }
    return address;
}

struct RemovingDeviceEntry
{
    NetworkDeviceHandle handle;
    DeviceHot hot;
    DeviceCold cold;
    QPointer<NetworkDevice> facade;
    RemovingDeviceEntry* next = nullptr;
};

struct RemovingAccessPointEntry
{
    AccessPointHandle handle;
    AccessPointHot hot;
    AccessPointCold cold;
    QPointer<AccessPoint> facade;
    RemovingAccessPointEntry* next = nullptr;
};

struct RemovingConnectionEntry
{
    NetworkConnectionHandle handle;
    ConnectionHot hot;
    ConnectionCold cold;
    QPointer<NetworkConnection> facade;
    RemovingConnectionEntry* next = nullptr;
};

namespace Detail {

class HostAccess
{
public:
    static const NetworkStore& store(const NetworkHost* host);
    static void registerDeviceModel(NetworkHost* host, NetworkDeviceModel* model);
    static void unregisterDeviceModel(NetworkHost* host, NetworkDeviceModel* model);
    static NetworkDevice* ensureDeviceFacade(NetworkHost* host, NetworkDeviceHandle handle);
    static const RemovingDeviceEntry* findRemovingDevice(const NetworkHost* host, NetworkDeviceHandle handle);
    static NetworkDevice* ensureRemovingDeviceFacade(NetworkHost* host, RemovingDeviceEntry* entry);
    static void onDeviceFacadeDestroyed(NetworkHost* host, NetworkDeviceHandle handle, NetworkDevice* device);
};

class DeviceFacadeAccess
{
public:
    static NetworkDevice* createHostBacked(NetworkHost* host, NetworkDeviceHandle handle, QDBusConnection bus,
                                           QObject* parent);
    static NetworkDevice* createDetached(const DeviceHot& hot, const DeviceCold& cold, QDBusConnection bus,
                                         QObject* parent);
    static void notifyChanges(NetworkDevice* device, DeviceChangeMask mask);
    static void detachWithSnapshot(NetworkDevice* device, const DeviceHot& hot, const DeviceCold& cold);
    static QDBusConnection busOf(const NetworkDevice* device);
};

class AccessPointFacadeAccess
{
public:
    static AccessPoint* createStoreBacked(const NetworkStore* store, AccessPointHandle handle, AccessPointModel* model,
                                          QObject* parent);
    static AccessPoint* createDetached(const AccessPointHot& hot, const AccessPointCold& cold, QObject* parent);
    static void notifyChanges(AccessPoint* ap, AccessPointChangeMask mask);
    static void detachWithSnapshot(AccessPoint* ap, const AccessPointHot& hot, const AccessPointCold& cold);
};

class ConnectionFacadeAccess
{
public:
    static NetworkConnection* createStoreBacked(const NetworkStore* store, NetworkConnectionHandle handle,
                                                NetworkConnectionModel* model, QObject* parent);
    static NetworkConnection* createDetached(const ConnectionHot& hot, const ConnectionCold& cold, QObject* parent);
    static void notifyChanges(NetworkConnection* conn, ConnectionChangeMask mask);
    static void detachWithSnapshot(NetworkConnection* conn, const ConnectionHot& hot, const ConnectionCold& cold);
};

class DeviceModelObserverAccess
{
public:
    static void onDeviceAdded(NetworkDeviceModel* model, NetworkHost* expectedHost, NetworkDeviceHandle handle);
    static void onDeviceRemoved(NetworkDeviceModel* model, NetworkHost* expectedHost, NetworkDeviceHandle handle);
    static void onDeviceChanged(NetworkDeviceModel* model, NetworkHost* expectedHost, NetworkDeviceHandle handle,
                                DeviceChangeMask mask);
    static void onHostDestroyed(NetworkDeviceModel* model, NetworkHost* expectedHost);
};

class AccessPointModelAccess
{
public:
    static void onFacadeDestroyed(AccessPointModel* model, AccessPointHandle handle, AccessPoint* facade);
};

class ConnectionModelAccess
{
public:
    static void onFacadeDestroyed(NetworkConnectionModel* model, NetworkConnectionHandle handle,
                                  NetworkConnection* facade);
};

} // namespace Detail

} // namespace PhosphorServiceNetwork
