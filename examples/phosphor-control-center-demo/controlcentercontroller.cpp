// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ControlCenterController.h"

#include "QmlComponentTileFactory.h"

#include <QDebug>
#include <QQmlEngine>
#include <QQuickItem>
#include <QStringLiteral>
#include <QVariantMap>

#include <memory>

namespace PhosphorControlCenterDemo {

namespace {
// Every built-in tile lives in the Phosphor.ControlCenter module, under
// the Tiles/ directory. qt_add_qml_module registers each QML file as a
// type named after its basename, so the directory does not appear here.
const QString kModule = QStringLiteral("Phosphor.ControlCenter");
}

ControlCenterController::ControlCenterController(QObject* parent)
    : QObject(parent)
{
    // Nothing enforces capabilities yet, but they are declared so the built-ins exercise the same
    // IFactoryBase::capabilities() surface a plugin factory will.
    const auto reg = [this](const QString& id, const QString& name, const QString& type, const QString& capability,
                            const QVariantMap& initialProperties = {}) {
        m_registry.registerFactory(std::make_shared<QmlComponentTileFactory>(id, name, kModule, type, initialProperties,
                                                                             QStringList{capability}));
        m_tileIds.append(id);
    };

    // Order here is the order they appear in the grid. The two sliders sit
    // last because they span the full width, so the two half-width
    // toggles pack cleanly above them.
    reg(QStringLiteral("network"), QStringLiteral("Wi-Fi"), QStringLiteral("NetworkTile"),
        QStringLiteral("network.write"));
    reg(QStringLiteral("bluetooth"), QStringLiteral("Bluetooth"), QStringLiteral("BluetoothTile"),
        QStringLiteral("bluetooth.write"));
    reg(QStringLiteral("audio"), QStringLiteral("Volume"), QStringLiteral("AudioTile"), QStringLiteral("audio.write"));
    reg(QStringLiteral("brightness"), QStringLiteral("Brightness"), QStringLiteral("BrightnessTile"),
        QStringLiteral("brightness.write"));
}

ControlCenterController::~ControlCenterController() = default;

QStringList ControlCenterController::tileIds() const
{
    return m_tileIds;
}

QQuickItem* ControlCenterController::createTile(const QString& id, QQuickItem* parent)
{
    const auto factory = m_registry.factory(id);
    if (!factory) {
        qWarning() << "ControlCenterController: no tile registered for id" << id;
        return nullptr;
    }
    QQmlEngine* engine = parent ? qmlEngine(parent) : nullptr;
    if (!engine) {
        qWarning() << "ControlCenterController: no QML engine resolvable from parent for id" << id;
        return nullptr;
    }
    return factory->createTile(engine, parent);
}

} // namespace PhosphorControlCenterDemo
