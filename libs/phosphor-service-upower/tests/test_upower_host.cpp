// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#include <PhosphorServiceUPower/UPowerHost.h>
#include <PhosphorServiceUPower/UPowerDeviceModel.h>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QScopeGuard>
#include <QTest>

namespace {
const QString Service = QStringLiteral("org.phosphor_works.Test.UPower");
const QString HostPath = QStringLiteral("/org/freedesktop/UPower");
const QString BatteryPath = QStringLiteral("/org/freedesktop/UPower/devices/battery_BAT0");
}
class FakeBattery : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower.Device")
    Q_PROPERTY(double Percentage MEMBER percentage)
    Q_PROPERTY(uint State MEMBER state)
    Q_PROPERTY(uint Type MEMBER type)
    Q_PROPERTY(bool IsPresent MEMBER present)
    Q_PROPERTY(bool PowerSupply MEMBER supply)
    Q_PROPERTY(double Energy MEMBER energy)
    Q_PROPERTY(double EnergyFull MEMBER capacity)
    Q_PROPERTY(double EnergyFullDesign MEMBER design)
    Q_PROPERTY(qlonglong TimeToEmpty MEMBER remaining)
public:
    double percentage = 82;
    uint state = 2;
    uint type = 2;
    bool present = true;
    bool supply = true;
    double energy = 41;
    double capacity = 50;
    double design = 55;
    qlonglong remaining = 21600;
};
class FakeUPower : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower")
    Q_PROPERTY(bool OnBattery MEMBER onBattery)
public:
    bool onBattery = true;
    bool hasBattery = true;
public Q_SLOTS:
    QDBusObjectPath GetDisplayDevice()
    {
        return QDBusObjectPath(hasBattery ? BatteryPath : QStringLiteral("/"));
    }
    QList<QDBusObjectPath> EnumerateDevices()
    {
        return hasBattery ? QList<QDBusObjectPath>{QDBusObjectPath(BatteryPath)} : QList<QDBusObjectPath>{};
    }
};
class TestUPowerHost : public QObject
{
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::sessionBus();
    FakeUPower daemon;
    FakeBattery battery;
private Q_SLOTS:
    void init()
    {
        qDBusRegisterMetaType<QList<QDBusObjectPath>>();
        daemon.hasBattery = true;
        battery.percentage = 82;
        QVERIFY(bus.registerService(Service));
        QVERIFY(bus.registerObject(HostPath, &daemon,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerObject(BatteryPath, &battery, QDBusConnection::ExportAllProperties));
    }
    void cleanup()
    {
        bus.unregisterObject(HostPath, QDBusConnection::UnregisterTree);
        bus.unregisterService(Service);
    }
    void realPropertiesAndRestartReplaceStaleReadings()
    {
        PhosphorServiceUPower::UPowerHost host(bus, Service);
        PhosphorServiceUPower::UPowerDeviceModel model;
        model.setHost(&host);
        QTRY_VERIFY(host.available());
        QTRY_VERIFY(host.displayDevice() && host.displayDevice()->isPresent());
        QTRY_COMPARE(host.displayDevice()->percentage(), 82.0);
        QTRY_COMPARE(model.rowCount(), 1);
        QCOMPARE(host.displayDevice()->timeToEmpty(), 21600.0);
        QVERIFY(host.displayDevice()->healthPercentage() > 90);
        QVERIFY(host.onBattery());
        QVERIFY(bus.unregisterService(Service));
        QTRY_VERIFY(!host.available());
        QVERIFY(!host.displayDevice());
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!host.onBattery());
        battery.percentage = 35;
        QVERIFY(bus.registerService(Service));
        QTRY_VERIFY(host.available());
        QTRY_VERIFY(host.displayDevice() && host.displayDevice()->percentage() == 35);
        QTRY_COMPARE(model.rowCount(), 1);
    }
    // A program that asks for the battery when the host is available must not get "no battery" for one that is there.
    void theHostIsAvailableAfterTheFirstReading()
    {
        PhosphorServiceUPower::UPowerHost host(bus, Service);
        QList<bool> present;
        connect(&host, &PhosphorServiceUPower::UPowerHost::availabilityChanged, this, [&host, &present] {
            if (host.available()) {
                present.append(host.displayDevice() && host.displayDevice()->isPresent());
            }
        });
        QTRY_VERIFY(host.available());
        QCOMPARE(present, QList<bool>{true});
        QVERIFY(bus.unregisterService(Service));
        QTRY_VERIFY(!host.available());
        QVERIFY(bus.registerService(Service));
        QTRY_VERIFY(host.available());
        QCOMPARE(present, (QList<bool>{true, true}));
    }
    // UPower can announce the display device before it answers which device that is.
    void aDisplayDeviceThatIsKnownBeforeIsReadFirstToo()
    {
        const QString name = QStringLiteral("upower-client");
        const auto disconnect = qScopeGuard([&name] {
            QDBusConnection::disconnectFromBus(name);
        });
        // The answers need the event loop of this thread, so the signal goes out before them.
        QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
        PhosphorServiceUPower::UPowerHost host(client, Service);
        QList<bool> present;
        connect(&host, &PhosphorServiceUPower::UPowerHost::availabilityChanged, this, [&host, &present] {
            if (host.available()) {
                present.append(host.displayDevice() && host.displayDevice()->isPresent());
            }
        });
        // The bus has the matches of the client after this answer.
        QVERIFY(client.interface()->isServiceRegistered(Service));
        QDBusMessage added = QDBusMessage::createSignal(HostPath, QStringLiteral("org.freedesktop.UPower"),
                                                        QStringLiteral("DeviceAdded"));
        added << QDBusObjectPath(BatteryPath);
        QVERIFY(bus.send(added));
        QTRY_VERIFY(host.available());
        QCOMPARE(present, QList<bool>{true});
    }
    // Without its values, nobody knows whether the computer has a battery.
    void aDisplayDeviceThatDoesNotAnswerIsAnError()
    {
        bus.unregisterObject(BatteryPath);
        PhosphorServiceUPower::UPowerHost host(bus, Service);
        QTRY_VERIFY(!host.pending());
        QVERIFY(!host.available());
        QVERIFY(!host.error().isEmpty());
    }
    void noBatteryIsAvailableServiceWithNoDevice()
    {
        daemon.hasBattery = false;
        PhosphorServiceUPower::UPowerHost host(bus, Service);
        QTRY_VERIFY(host.available());
        QVERIFY(!host.pending());
        QVERIFY(host.error().isEmpty());
        QVERIFY(!host.displayDevice());
        QCOMPARE(host.deviceCount(), 0);
    }
    void missingServiceCanBeRetried()
    {
        QVERIFY(bus.unregisterService(Service));
        PhosphorServiceUPower::UPowerHost host(bus, Service);
        QTRY_VERIFY(!host.pending());
        QVERIFY(!host.available());
        QVERIFY(!host.error().isEmpty());
        QVERIFY(bus.registerService(Service));
        host.refresh();
        QTRY_VERIFY(host.available());
        QVERIFY(host.error().isEmpty());
    }
};
QTEST_GUILESS_MAIN(TestUPowerHost)
#include "test_upower_host.moc"
