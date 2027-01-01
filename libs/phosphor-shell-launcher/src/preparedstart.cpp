// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "preparedstart_p.h"

#include <PhosphorDesktopLaunch/BusStart.h>

#include <QCoreApplication>

#include <utility>

namespace PhosphorShellLauncher {

PreparedStart::PreparedStart(std::shared_ptr<const Data> data)
    : m_data(std::move(data))
{
}

PreparedStart::PreparedStart(const PreparedStart& other) = default;
PreparedStart& PreparedStart::operator=(const PreparedStart& other) = default;
PreparedStart::~PreparedStart() = default;

std::expected<void, QString> PreparedStart::start(const QString& activationToken) const
{
    if (!m_data->busName.isEmpty()) {
        return PhosphorDesktopLaunch::activateOverBus(m_data->busName, activationToken, QCoreApplication::instance());
    }
    if (auto started = PhosphorDesktopLaunch::startPlan(m_data->plan, activationToken, m_data->context); !started) {
        return std::unexpected(std::move(started.error().reason));
    }
    return {};
}

} // namespace PhosphorShellLauncher
