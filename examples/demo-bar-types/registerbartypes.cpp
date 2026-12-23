// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#include "registerbartypes.h"

#include <PhosphorServiceBluetooth/QmlRegistration.h>
#include <PhosphorServiceIconTheme/QmlRegistration.h>
#include <PhosphorServiceMpris/QmlRegistration.h>
#include <PhosphorServiceNetwork/QmlRegistration.h>
#include <PhosphorServicePipeWire/QmlRegistration.h>
#include <PhosphorServiceSni/QmlRegistration.h>
#include <PhosphorServiceUPower/QmlRegistration.h>
#include <PhosphorShell/QmlRegistration.h>

void registerBarTypes()
{
    PhosphorServiceBluetooth::registerQmlTypes();
    PhosphorServiceIconTheme::registerQmlTypes();
    PhosphorServiceMpris::registerQmlTypes();
    PhosphorServiceNetwork::registerQmlTypes();
    PhosphorServicePipeWire::registerQmlTypes();
    PhosphorServiceSni::registerQmlTypes();
    PhosphorServiceUPower::registerQmlTypes();
    PhosphorShell::registerQmlTypes();
}
