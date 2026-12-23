// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "monitoroutputs.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <algorithm>
#include <iterator>

#include <unistd.h>

namespace PhosphorServiceBrightness {

namespace {

QStringList i2cDevices(const QString& devDir)
{
    // System: a device node is neither a file nor a directory for QDir.
    return QDir(devDir).entryList({QStringLiteral("i2c-*")}, QDir::Files | QDir::System, QDir::Name);
}

bool canOpen(const QString& devDir, const QString& device)
{
    return access(QFile::encodeName(devDir + QLatin1Char('/') + device).constData(), R_OK | W_OK) == 0;
}

QByteArray readAll(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The class of the PCI device that has the bus.
bool belongsToGraphicsCard(const QString& i2cDir, const QString& device)
{
    QString path = QFileInfo(i2cDir + QLatin1Char('/') + device).canonicalFilePath();
    while (path.size() > 1) {
        const QByteArray pciClass = readAll(path + QStringLiteral("/class")).trimmed();
        if (!pciClass.isEmpty()) {
            // A display controller or a docking station, as in libddcutil.
            return pciClass.startsWith("0x03") || pciClass.startsWith("0x0a");
        }
        path.truncate(path.lastIndexOf(QLatin1Char('/')));
    }
    return false;
}

} // namespace

MonitorOutputs readMonitorOutputs(const QString& drmDir, const QString& devDir)
{
    MonitorOutputs outputs;
    QByteArray& state = outputs.state;
    const QStringList connectors =
        QDir(drmDir).entryList({QStringLiteral("card*-*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString& connector : connectors) {
        const QString path = drmDir + QLatin1Char('/') + connector;
        if (readAll(path + QStringLiteral("/status")).trimmed() != "connected") {
            continue;
        }
        ++outputs.connected;
        state += connector.toUtf8() + ' ';
        state += QCryptographicHash::hash(readAll(path + QStringLiteral("/edid")), QCryptographicHash::Sha1).toHex();
        state += '\n';
    }
    const QStringList devices = i2cDevices(devDir);
    for (const QString& device : devices) {
        if (canOpen(devDir, device)) {
            state += device.toUtf8() + '\n';
        }
    }
    return outputs;
}

bool monitorBusesDenied(const QString& i2cDir, const QString& devDir)
{
    QStringList devices = i2cDevices(devDir);
    QStringList monitorBuses;
    std::copy_if(devices.cbegin(), devices.cend(), std::back_inserter(monitorBuses), [&i2cDir](const QString& device) {
        return belongsToGraphicsCard(i2cDir, device);
    });
    if (!monitorBuses.isEmpty()) {
        devices = monitorBuses;
    }
    return !devices.isEmpty() && std::none_of(devices.cbegin(), devices.cend(), [&devDir](const QString& device) {
        return canOpen(devDir, device);
    });
}

} // namespace PhosphorServiceBrightness
