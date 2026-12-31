// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "waylandclipboardsource.h"

namespace PhosphorServiceClipboard {

WaylandClipboardSource::WaylandClipboardSource(QObject* parent)
    : IClipboardSource(parent)
{
    // The device's signals carry the same payloads as the seam's, so forward them
    // directly rather than through relay lambdas.
    connect(&m_device, &PhosphorWayland::ClipboardDevice::selectionChanged, this, &IClipboardSource::selectionChanged);
    connect(&m_device, &PhosphorWayland::ClipboardDevice::readFinished, this, &IClipboardSource::readFinished);
}

quint64 WaylandClipboardSource::read(const QString& mimeType, qint64 maxBytes)
{
    return m_device.read(mimeType, maxBytes).value_or(0);
}

void WaylandClipboardSource::cancelRead(quint64 id)
{
    m_device.cancelRead(id);
}

bool WaylandClipboardSource::ownsSelection() const
{
    return m_device.ownsSelection();
}

void WaylandClipboardSource::setSelection(const QMap<QString, QByteArray>& data)
{
    m_device.setSelection(data);
}

void WaylandClipboardSource::clearSelection()
{
    m_device.clearSelection();
}

} // namespace PhosphorServiceClipboard
