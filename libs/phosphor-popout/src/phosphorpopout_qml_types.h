// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

// The QML names of the C++ types of PhosphorPopout. The library has the types and their generated code, and the
// module Phosphor.Popout only registers them.
//
// This file is written by hand. qt_generate_foreign_qml_types() writes such a file, but it leaves out
// QML_STRUCTURED_VALUE without an error. PopoutRequest then loses the conversion from an object literal.

#include <PhosphorPopout/PopoutController.h>
#include <PhosphorPopout/PopoutRequest.h>

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

struct PopoutControllerForeign
{
    Q_GADGET
    QML_FOREIGN(PhosphorPopout::PopoutController)
    QML_NAMED_ELEMENT(PopoutController)
    // PopoutController requires a transport injected at construction.
    // QML cannot default-construct it. The type is registered for
    // type-annotation visibility only. Production wiring uses
    // qmlRegisterSingletonInstance from C++ to publish a pre-built
    // instance to QML. The demo uses a context property.
    QML_UNCREATABLE(
        "Construct PopoutController in C++ with an IPopoutTransport, then expose via qmlRegisterSingletonInstance")
};

struct PopoutRequestForeign
{
    Q_GADGET
    QML_FOREIGN(PhosphorPopout::PopoutRequest)
    QML_VALUE_TYPE(popoutRequest)
    // STRUCTURED_VALUE is what lets QML build one from an object literal,
    // which is how every caller actually passes a request:
    // `Popouts.toggle({ "popoutId": "power", ... })`. Without it QML has no
    // conversion from a JS object to this gadget and the call fails with
    // "Passing incompatible arguments to C++ functions from JavaScript is
    // not allowed", a TypeError at the call site, not a compile error.
    QML_STRUCTURED_VALUE
};

// The enums Anchor and ExclusiveMode. The name of the NAMESPACE is the QML
// type name, so after `import Phosphor.Popout` consumers reach the values
// through it: `PhosphorPopout.Anchor.BarCenter` and
// `PhosphorPopout.ExclusiveMode.Cooperative`. The enums are not in scope
// unqualified. A bare `Anchor.BarCenter` is a ReferenceError.
namespace PhosphorPopoutForeign {
Q_NAMESPACE
QML_FOREIGN_NAMESPACE(PhosphorPopout)
QML_NAMED_ELEMENT(PhosphorPopout)
} // namespace PhosphorPopoutForeign
