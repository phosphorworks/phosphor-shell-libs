// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorServiceNetwork/AccessPoint.h>
#include <PhosphorServiceNetwork/AccessPointModel.h>
#include <PhosphorServiceNetwork/NetworkConnection.h>
#include <PhosphorServiceNetwork/NetworkConnectionModel.h>
#include <PhosphorServiceNetwork/NetworkDevice.h>
#include <PhosphorServiceNetwork/NetworkDeviceModel.h>
#include <PhosphorServiceNetwork/NetworkHost.h>
#include <QAbstractItemModelTester>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QTimer>
#include <QtTest>
#include <memory>

using namespace PhosphorServiceNetwork;
using Settings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(Settings)
namespace NetworkFixture {
const QString manager = QStringLiteral("/org/freedesktop/NetworkManager");
const QString devicePath = manager + QStringLiteral("/Devices/1");
const QString apPath = manager + QStringLiteral("/AccessPoints/1");
const QString profilePath = manager + QStringLiteral("/Settings/1");
class ManagerFixture : public QDBusVirtualObject
{
public:
    Settings settings;
    QStringList calls;
    QString lastDevicePath;
    QString lastSpecificObject;
    QString connectionProfileId = QStringLiteral("Custom profile name");
    QString profileKeyMgmt = QStringLiteral("wpa-psk");
    bool denyScan = false;
    bool delayActivation = false;
    QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& bus) override
    {
        calls.append(message.member());
        QVariantList result;
        if (message.member() == QLatin1String("GetAll")) {
            const auto iface = message.arguments().value(0).toString();
            QVariantMap props;
            if (iface == QLatin1String("org.freedesktop.NetworkManager"))
                props = {{QStringLiteral("NetworkingEnabled"), true},
                         {QStringLiteral("WirelessEnabled"), true},
                         {QStringLiteral("WirelessHardwareEnabled"), true},
                         {QStringLiteral("Connectivity"), 4u},
                         {QStringLiteral("ConnectivityCheckUri"), QStringLiteral("https://example.test/check")}};
            else if (iface.endsWith(QLatin1String("Device.Wireless")))
                props = {{QStringLiteral("ActiveAccessPoint"), QVariant::fromValue(QDBusObjectPath(apPath))},
                         {QStringLiteral("Bitrate"), 240000u},
                         {QStringLiteral("LastScan"), qint64(1234)}};
            else if (iface.endsWith(QLatin1String("Device")))
                props = {{QStringLiteral("Interface"), QStringLiteral("wlan-test")},
                         {QStringLiteral("DeviceType"), 2u},
                         {QStringLiteral("State"), 100u},
                         {QStringLiteral("Managed"), true}};
            else if (iface.endsWith(QLatin1String("AccessPoint")))
                props = {{QStringLiteral("Ssid"), QByteArray("Fixture Wi-Fi")},
                         {QStringLiteral("Strength"), uchar(86)},
                         {QStringLiteral("Frequency"), 5180u},
                         {QStringLiteral("RsnFlags"), 256u}};
            result << props;
        } else if (message.member() == QLatin1String("GetDevices")) {
            result << QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(devicePath)});
        } else if (message.member() == QLatin1String("GetAllAccessPoints")) {
            result << QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(apPath)});
        } else if (message.member() == QLatin1String("ListConnections")) {
            result << QVariant::fromValue(QList<QDBusObjectPath>{QDBusObjectPath(profilePath)});
        } else if (message.member() == QLatin1String("GetSettings")) {
            result << QVariant::fromValue(
                Settings{{QStringLiteral("connection"),
                          {{QStringLiteral("id"), connectionProfileId},
                           {QStringLiteral("type"), QStringLiteral("802-11-wireless")},
                           {QStringLiteral("autoconnect"), false}}},
                         {QStringLiteral("802-11-wireless"), {{QStringLiteral("ssid"), QByteArray("Fixture Wi-Fi")}}},
                         {QStringLiteral("802-11-wireless-security"), {{QStringLiteral("key-mgmt"), profileKeyMgmt}}}});
        } else if (message.member() == QLatin1String("AddAndActivateConnection")) {
            settings = qdbus_cast<Settings>(message.arguments().at(0));
            lastDevicePath = qvariant_cast<QDBusObjectPath>(message.arguments().at(1)).path();
            lastSpecificObject = qvariant_cast<QDBusObjectPath>(message.arguments().at(2)).path();
            result << QVariant::fromValue(QDBusObjectPath(profilePath))
                   << QVariant::fromValue(QDBusObjectPath(manager + QStringLiteral("/ActiveConnection/1")));
        } else if (message.member() == QLatin1String("Update")) {
            settings = qdbus_cast<Settings>(message.arguments().at(0));
        } else if (message.member() == QLatin1String("ActivateConnection")) {
            result << QVariant::fromValue(QDBusObjectPath(manager + QStringLiteral("/ActiveConnection/1")));
        } else if (message.member() == QLatin1String("RequestScan") && denyScan) {
            bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.NetworkManager.PermissionDenied"),
                                              QStringLiteral("fixture refusal")));
            return true;
        }
        if (delayActivation && message.member() == QLatin1String("AddAndActivateConnection")) {
            message.setDelayedReply(true);
            QTimer::singleShot(50, this, [message, bus, result] {
                bus.send(message.createReply(result));
            });
        } else
            bus.send(message.createReply(result));
        return true;
    }
};
}
using namespace NetworkFixture;
class NetworkOperations : public QObject
{
    Q_OBJECT
    NetworkFixture::ManagerFixture fixture;
private Q_SLOTS:
    void initTestCase()
    {
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        qDBusRegisterMetaType<Settings>();
        auto bus = QDBusConnection::connectToBus(QString::fromUtf8(qgetenv("DBUS_SESSION_BUS_ADDRESS")),
                                                 QStringLiteral("network-fixture"));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.NetworkManager")));
        QVERIFY(bus.registerVirtualObject(manager, &fixture, QDBusConnection::SubPath));
    }
    void liveDetailsAndProfileIdentity()
    {
        NetworkHost host;
        QTRY_VERIFY(host.available());
        QTRY_COMPARE(host.deviceCount(), 1);
        auto* device = host.deviceAt(0);
        QTRY_COMPARE(device->interfaceName(), QStringLiteral("wlan-test"));
        QTRY_COMPARE(device->bitrate(), 240000u);
        QCOMPARE(device->lastScan(), qint64(1234));
        QVERIFY(host.wirelessHardwareEnabled());
        NetworkConnection profile(profilePath);
        QTRY_COMPARE(profile.ssid(), QStringLiteral("Fixture Wi-Fi"));
        QCOMPARE(profile.id(), QStringLiteral("Custom profile name"));
        QCOMPARE(profile.security(), QStringLiteral("wpa-psk"));
        QVERIFY(!profile.autoConnect());
    }
    void connectionSettingsAndFailures()
    {
        NetworkHost host;
        QTRY_COMPARE(host.deviceCount(), 1);
        AccessPoint ap(apPath);
        QTRY_COMPARE(ap.security(), QStringLiteral("WPA2"));
        QSignalSpy finished(&host, &NetworkHost::operationFinished);
        host.connectToAccessPoint(host.deviceAt(0), &ap, QStringLiteral("fixture-passphrase"), false);
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(2).toString(), QString{});
        QCOMPARE(fixture.settings[QStringLiteral("connection")][QStringLiteral("autoconnect")].toBool(), false);
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("ssid")].toByteArray(),
                 QByteArray("Fixture Wi-Fi"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless-security")][QStringLiteral("key-mgmt")].toString(),
                 QStringLiteral("wpa-psk"));
        host.connectToAccessPoint(host.deviceAt(0), &ap, QStringLiteral("short"));
        QCOMPARE(finished.count(), 2);
        QCOMPARE(finished.at(1).at(2).toString(), QStringLiteral("InvalidPassphrase"));
        fixture.denyScan = true;
        host.scanWifi();
        QTRY_COMPARE(finished.count(), 3);
        QVERIFY(finished.at(2).at(2).toString().endsWith(QStringLiteral("PermissionDenied")));
        host.disconnectDevice(host.deviceAt(0));
        QTRY_COMPARE(finished.count(), 4);
        QVERIFY(fixture.calls.contains(QStringLiteral("Disconnect")));
    }
    void hiddenNetworkValidationAndSettings()
    {
        NetworkHost host;
        QTRY_COMPARE(host.deviceCount(), 1);
        QSignalSpy finished(&host, &NetworkHost::operationFinished);
        fixture.calls.clear();

        // Null device is a no-op.
        host.connectToHiddenNetwork(nullptr, QStringLiteral("HiddenLab"), QStringLiteral("fixture-passphrase"));
        QCOMPARE(finished.count(), 0);
        QVERIFY(!fixture.calls.contains(QStringLiteral("AddAndActivateConnection")));

        // Invalid device path rejected before touching D-Bus.
        NetworkDevice invalidDevice(QStringLiteral("/invalid/device/path"));
        host.connectToHiddenNetwork(&invalidDevice, QStringLiteral("HiddenLab"), QStringLiteral("fixture-passphrase"));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(2).toString(), QStringLiteral("UnsupportedNetwork"));
        QVERIFY(!fixture.calls.contains(QStringLiteral("AddAndActivateConnection")));

        // Empty, NUL-containing, and overlong UTF-8 (>32 bytes) SSIDs are rejected.
        host.connectToHiddenNetwork(host.deviceAt(0), QString(), QStringLiteral("fixture-passphrase"));
        QCOMPARE(finished.count(), 2);
        QCOMPARE(finished.at(1).at(0).toString(), QStringLiteral("connectToHiddenNetwork"));
        QCOMPARE(finished.at(1).at(2).toString(), QStringLiteral("InvalidSsid"));

        const QString nulSsid = QStringLiteral("Lab") + QChar(u'\0') + QStringLiteral("1");
        host.connectToHiddenNetwork(host.deviceAt(0), nulSsid, QStringLiteral("fixture-passphrase"));
        QCOMPARE(finished.count(), 3);
        QCOMPARE(finished.at(2).at(2).toString(), QStringLiteral("InvalidSsid"));

        const QString utf8Overlong(17, QChar(0x00E9)); // 34 UTF-8 bytes
        host.connectToHiddenNetwork(host.deviceAt(0), utf8Overlong, QStringLiteral("fixture-passphrase"));
        QCOMPARE(finished.count(), 4);
        QCOMPARE(finished.at(3).at(2).toString(), QStringLiteral("InvalidSsid"));

        // Invalid passphrase rejected.
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("HiddenLab"), QStringLiteral("short"));
        QCOMPARE(finished.count(), 5);
        QCOMPARE(finished.at(4).at(2).toString(), QStringLiteral("InvalidPassphrase"));
        QVERIFY(!fixture.calls.contains(QStringLiteral("AddAndActivateConnection")));

        // Secured hidden network sets hidden=true, mode=infrastructure, and WPA-PSK credentials.
        fixture.settings.clear();
        fixture.lastDevicePath.clear();
        fixture.lastSpecificObject.clear();
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("HiddenLab"), QStringLiteral("fixture-passphrase"),
                                    false);
        QTRY_COMPARE(finished.count(), 6);
        QCOMPARE(finished.at(5).at(2).toString(), QString{});
        QCOMPARE(fixture.lastDevicePath, devicePath);
        QCOMPARE(fixture.lastSpecificObject, QStringLiteral("/"));
        QCOMPARE(fixture.settings[QStringLiteral("connection")][QStringLiteral("id")].toString(),
                 QStringLiteral("HiddenLab"));
        QCOMPARE(fixture.settings[QStringLiteral("connection")][QStringLiteral("type")].toString(),
                 QStringLiteral("802-11-wireless"));
        QCOMPARE(fixture.settings[QStringLiteral("connection")][QStringLiteral("autoconnect")].toBool(), false);
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("ssid")].toByteArray(),
                 QByteArray("HiddenLab"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("mode")].toString(),
                 QStringLiteral("infrastructure"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("hidden")].toBool(), true);
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless-security")][QStringLiteral("key-mgmt")].toString(),
                 QStringLiteral("wpa-psk"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless-security")][QStringLiteral("psk")].toString(),
                 QStringLiteral("fixture-passphrase"));

        // Open hidden network omits 802-11-wireless-security.
        fixture.settings.clear();
        fixture.lastSpecificObject.clear();
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("OpenHidden"), QString(), true);
        QTRY_COMPARE(finished.count(), 7);
        QCOMPARE(finished.at(6).at(2).toString(), QString{});
        QCOMPARE(fixture.lastSpecificObject, QStringLiteral("/"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("hidden")].toBool(), true);
        QVERIFY(!fixture.settings.contains(QStringLiteral("802-11-wireless-security")));

        // Updating an existing saved profile avoids duplicates and preserves hidden=true.
        NetworkConnection profile(profilePath);
        QTRY_COMPARE(profile.ssid(), QStringLiteral("Fixture Wi-Fi"));
        fixture.calls.clear();
        fixture.settings.clear();
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("Fixture Wi-Fi"),
                                    QStringLiteral("replacement-passphrase"), true, &profile);
        QTRY_COMPARE(finished.count(), 8);
        QVERIFY(finished.at(7).at(2).toString().isEmpty());
        QVERIFY(fixture.calls.contains(QStringLiteral("Update")));
        QVERIFY(fixture.calls.contains(QStringLiteral("ActivateConnection")));
        QVERIFY(!fixture.calls.contains(QStringLiteral("AddAndActivateConnection")));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless")][QStringLiteral("hidden")].toBool(), true);
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless-security")][QStringLiteral("psk")].toString(),
                 QStringLiteral("replacement-passphrase"));

        // Updating an existing saved profile with an empty passphrase removes wireless security.
        fixture.calls.clear();
        fixture.settings.clear();
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("Fixture Wi-Fi"), QString(), true, &profile);
        QTRY_COMPARE(finished.count(), 9);
        QVERIFY(finished.at(8).at(2).toString().isEmpty());
        QVERIFY(fixture.calls.contains(QStringLiteral("Update")));
        QVERIFY(!fixture.settings.contains(QStringLiteral("802-11-wireless-security")));

        // Updating an existing 802.1X (wpa-eap) profile is refused with UnsupportedNetwork without calling Update.
        fixture.profileKeyMgmt = QStringLiteral("wpa-eap");
        fixture.calls.clear();
        host.connectToHiddenNetwork(host.deviceAt(0), QStringLiteral("Fixture Wi-Fi"),
                                    QStringLiteral("replacement-passphrase"), true, &profile);
        QTRY_COMPARE(finished.count(), 10);
        QCOMPARE(finished.at(9).at(2).toString(), QStringLiteral("UnsupportedNetwork"));
        QVERIFY(!fixture.calls.contains(QStringLiteral("Update")));
        fixture.profileKeyMgmt = QStringLiteral("wpa-psk");
    }
    void retryUpdatesExistingProfile()
    {
        NetworkHost host;
        QTRY_COMPARE(host.deviceCount(), 1);
        NetworkConnection profile(profilePath);
        AccessPoint ap(apPath);
        QTRY_COMPARE(profile.ssid(), QStringLiteral("Fixture Wi-Fi"));
        QTRY_VERIFY(ap.secured());
        fixture.calls.clear();
        QSignalSpy finished(&host, &NetworkHost::operationFinished);
        host.connectToAccessPoint(host.deviceAt(0), &ap, QStringLiteral("replacement-passphrase"), true, &profile);
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(finished.at(0).at(2).toString().isEmpty());
        QVERIFY(fixture.calls.contains(QStringLiteral("Update")));
        QVERIFY(fixture.calls.contains(QStringLiteral("ActivateConnection")));
        QVERIFY(!fixture.calls.contains(QStringLiteral("AddAndActivateConnection")));
        QCOMPARE(fixture.settings[QStringLiteral("connection")][QStringLiteral("id")].toString(),
                 QStringLiteral("Custom profile name"));
        QCOMPARE(fixture.settings[QStringLiteral("802-11-wireless-security")][QStringLiteral("psk")].toString(),
                 QStringLiteral("replacement-passphrase"));
    }
    void cancellationDeactivatesLateReply()
    {
        NetworkHost host;
        QTRY_COMPARE(host.deviceCount(), 1);
        AccessPoint ap(apPath);
        QTRY_VERIFY(ap.secured());
        fixture.calls.clear();
        fixture.delayActivation = true;
        host.connectToAccessPoint(host.deviceAt(0), &ap, QStringLiteral("fixture-passphrase"));
        host.disconnectDevice(host.deviceAt(0));
        QTRY_VERIFY(fixture.calls.contains(QStringLiteral("DeactivateConnection")));
        fixture.delayActivation = false;
    }

    void modelsReadStoreAndPreserveRemovalSnapshots()
    {
        auto bus = QDBusConnection(QStringLiteral("network-fixture"));
        QVERIFY(bus.isConnected());

        NetworkHost host;
        NetworkDeviceModel deviceModel;
        QAbstractItemModelTester deviceTester(&deviceModel, QAbstractItemModelTester::FailureReportingMode::QtTest);
        deviceModel.setHost(&host);
        QTRY_COMPARE(deviceModel.rowCount(), 1);
        QTRY_COMPARE(deviceModel.data(deviceModel.index(0), NetworkDeviceModel::InterfaceNameRole).toString(),
                     QStringLiteral("wlan-test"));

        AccessPointModel apModel;
        QAbstractItemModelTester apTester(&apModel, QAbstractItemModelTester::FailureReportingMode::QtTest);
        apModel.setDevice(host.deviceAt(0));
        QTRY_COMPARE(apModel.rowCount(), 1);
        QTRY_COMPARE(apModel.data(apModel.index(0), AccessPointModel::SsidRole).toString(),
                     QStringLiteral("Fixture Wi-Fi"));
        QCOMPARE(apModel.data(apModel.index(0), AccessPointModel::SecurityRole).toString(), QStringLiteral("WPA2"));

        // Live strength update via service-scoped PropertiesChanged.
        QDBusMessage apPropSig = QDBusMessage::createSignal(apPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                            QStringLiteral("PropertiesChanged"));
        apPropSig << QStringLiteral("org.freedesktop.NetworkManager.AccessPoint")
                  << QVariantMap{{QStringLiteral("Strength"), QVariant::fromValue<uchar>(42)}} << QStringList{};
        bus.send(apPropSig);
        QTRY_COMPARE(apModel.data(apModel.index(0), AccessPointModel::StrengthRole).toInt(), 42);

        // Verify rowsAboutToBeRemoved sees the removed access point's snapshot via data() and accessPointAt().
        QString removedApSsid;
        int removedApStrength = -1;
        QString removedApAtSsid;
        QObject::connect(
            &apModel, &QAbstractItemModel::rowsAboutToBeRemoved, &apModel, [&](const QModelIndex&, int first, int) {
                removedApSsid = apModel.data(apModel.index(first), AccessPointModel::SsidRole).toString();
                removedApStrength = apModel.data(apModel.index(first), AccessPointModel::StrengthRole).toInt();
                if (AccessPoint* apAt = apModel.accessPointAt(first)) {
                    removedApAtSsid = apAt->ssid();
                }
            });
        QDBusMessage apRemovedSig =
            QDBusMessage::createSignal(devicePath, QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless"),
                                       QStringLiteral("AccessPointRemoved"));
        apRemovedSig << QVariant::fromValue(QDBusObjectPath(apPath));
        bus.send(apRemovedSig);
        QTRY_COMPARE(apModel.rowCount(), 0);
        QCOMPARE(removedApSsid, QStringLiteral("Fixture Wi-Fi"));
        QCOMPARE(removedApStrength, 42);
        QCOMPARE(removedApAtSsid, QStringLiteral("Fixture Wi-Fi"));

        // Verify NetworkConnectionModel loads profiles, reacts to service-scoped Updated, and preserves removal
        // snapshots.
        NetworkConnectionModel connModel;
        QAbstractItemModelTester connTester(&connModel, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QTRY_COMPARE(connModel.rowCount(), 1);
        QTRY_COMPARE(connModel.data(connModel.index(0), NetworkConnectionModel::IdRole).toString(),
                     QStringLiteral("Custom profile name"));
        QCOMPARE(connModel.data(connModel.index(0), NetworkConnectionModel::ConnectionTypeRole).toString(),
                 QStringLiteral("802-11-wireless"));
        auto* lazyConn =
            connModel.data(connModel.index(0), NetworkConnectionModel::ConnectionRole).value<NetworkConnection*>();
        QVERIFY(lazyConn != nullptr);
        QCOMPARE(lazyConn->ssid(), QStringLiteral("Fixture Wi-Fi"));

        fixture.connectionProfileId = QStringLiteral("Renamed profile");
        QDBusMessage connUpdatedSig = QDBusMessage::createSignal(
            profilePath, QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection"),
            QStringLiteral("Updated"));
        bus.send(connUpdatedSig);
        QTRY_COMPARE(connModel.data(connModel.index(0), NetworkConnectionModel::IdRole).toString(),
                     QStringLiteral("Renamed profile"));
        QCOMPARE(lazyConn->id(), QStringLiteral("Renamed profile"));
        fixture.connectionProfileId = QStringLiteral("Custom profile name");

        QString removedConnId;
        QString removedConnAtId;
        QObject::connect(
            &connModel, &QAbstractItemModel::rowsAboutToBeRemoved, &connModel, [&](const QModelIndex&, int first, int) {
                removedConnId = connModel.data(connModel.index(first), NetworkConnectionModel::IdRole).toString();
                if (NetworkConnection* connAt = connModel.connectionAt(first)) {
                    removedConnAtId = connAt->id();
                }
            });
        QDBusMessage connRemovedSig = QDBusMessage::createSignal(
            manager + QStringLiteral("/Settings"), QStringLiteral("org.freedesktop.NetworkManager.Settings"),
            QStringLiteral("ConnectionRemoved"));
        connRemovedSig << QVariant::fromValue(QDBusObjectPath(profilePath));
        bus.send(connRemovedSig);
        QTRY_COMPARE(connModel.rowCount(), 0);
        QCOMPARE(removedConnId, QStringLiteral("Renamed profile"));
        QCOMPARE(removedConnAtId, QStringLiteral("Renamed profile"));

        // Verify live Wireless PropertiesChanged updates through NetworkHost.
        QDBusMessage wirelessPropSig = QDBusMessage::createSignal(
            devicePath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        wirelessPropSig << QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless")
                        << QVariantMap{{QStringLiteral("Bitrate"), 540000u}} << QStringList{};
        bus.send(wirelessPropSig);
        QTRY_COMPARE(host.deviceAt(0)->bitrate(), 540000u);

        // Verify NetworkDeviceModel preserves device snapshot during rowsAboutToBeRemoved.
        QString removedDeviceIface;
        QObject::connect(
            &deviceModel, &QAbstractItemModel::rowsAboutToBeRemoved, &deviceModel,
            [&](const QModelIndex&, int first, int) {
                removedDeviceIface =
                    deviceModel.data(deviceModel.index(first), NetworkDeviceModel::InterfaceNameRole).toString();
            });
        QDBusMessage devRemovedSig = QDBusMessage::createSignal(
            manager, QStringLiteral("org.freedesktop.NetworkManager"), QStringLiteral("DeviceRemoved"));
        devRemovedSig << QVariant::fromValue(QDBusObjectPath(devicePath));
        bus.send(devRemovedSig);
        QTRY_COMPARE(deviceModel.rowCount(), 0);
        QCOMPARE(removedDeviceIface, QStringLiteral("wlan-test"));
    }

    void reentrantDestructionDuringRemovalAndDeviceTeardown()
    {
        auto bus = QDBusConnection(QStringLiteral("network-fixture"));
        QVERIFY(bus.isConnected());

        // 1. Destroy AccessPointModel from rowsRemoved after materializing a facade.
        {
            NetworkDevice wifiDev(devicePath);
            QTRY_COMPARE(wifiDev.deviceType(), NetworkDevice::Wifi);
            auto apModel = std::make_unique<AccessPointModel>();
            apModel->setDevice(&wifiDev);
            QTRY_COMPARE(apModel->rowCount(), 1);
            QVERIFY(apModel->accessPointAt(0) != nullptr);
            bool destroyed = false;
            QObject::connect(apModel.get(), &QAbstractItemModel::rowsRemoved, apModel.get(), [&]() {
                apModel.reset();
                destroyed = true;
            });
            QDBusMessage sig =
                QDBusMessage::createSignal(devicePath, QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless"),
                                           QStringLiteral("AccessPointRemoved"));
            sig << QVariant::fromValue(QDBusObjectPath(apPath));
            bus.send(sig);
            QTRY_VERIFY(destroyed);
        }

        // 2. Destroy bound NetworkDevice while AccessPointModel has rows. device() must be null in modelAboutToBeReset.
        {
            auto wifiDev = std::make_unique<NetworkDevice>(devicePath);
            QTRY_COMPARE(wifiDev->deviceType(), NetworkDevice::Wifi);
            AccessPointModel apModel;
            apModel.setDevice(wifiDev.get());
            QTRY_COMPARE(apModel.rowCount(), 1);
            bool sawReset = false;
            NetworkDevice* observedDevice = wifiDev.get();
            QObject::connect(&apModel, &QAbstractItemModel::modelAboutToBeReset, &apModel, [&]() {
                sawReset = true;
                observedDevice = apModel.device();
            });
            wifiDev.reset();
            QVERIFY(sawReset);
            QCOMPARE(observedDevice, nullptr);
            QCOMPARE(apModel.rowCount(), 0);
        }

        // 3. Destroy NetworkConnectionModel from rowsRemoved after materializing a facade.
        {
            auto connModel = std::make_unique<NetworkConnectionModel>();
            QTRY_COMPARE(connModel->rowCount(), 1);
            QVERIFY(connModel->connectionAt(0) != nullptr);
            bool destroyed = false;
            QObject::connect(connModel.get(), &QAbstractItemModel::rowsRemoved, connModel.get(), [&]() {
                connModel.reset();
                destroyed = true;
            });
            QDBusMessage sig = QDBusMessage::createSignal(manager + QStringLiteral("/Settings"),
                                                          QStringLiteral("org.freedesktop.NetworkManager.Settings"),
                                                          QStringLiteral("ConnectionRemoved"));
            sig << QVariant::fromValue(QDBusObjectPath(profilePath));
            bus.send(sig);
            QTRY_VERIFY(destroyed);
        }

        // 4. Destroy NetworkHost from deviceCountChanged during DeviceRemoved after materializing a facade.
        {
            auto host = std::make_unique<NetworkHost>();
            QTRY_COMPARE(host->deviceCount(), 1);
            QVERIFY(host->deviceAt(0) != nullptr);
            bool destroyed = false;
            QObject::connect(host.get(), &NetworkHost::deviceCountChanged, host.get(), [&]() {
                if (host->deviceCount() == 0) {
                    host.reset();
                    destroyed = true;
                }
            });
            QDBusMessage sig = QDBusMessage::createSignal(manager, QStringLiteral("org.freedesktop.NetworkManager"),
                                                          QStringLiteral("DeviceRemoved"));
            sig << QVariant::fromValue(QDBusObjectPath(devicePath));
            bus.send(sig);
            QTRY_VERIFY(destroyed);
        }
    }
};
QTEST_GUILESS_MAIN(NetworkOperations)
#include "test_network_operations.moc"
