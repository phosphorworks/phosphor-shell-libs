// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

// Internal (not installed) IClipboardSource backed by the foundation
// data-control client. It forwards the calls and the signals of
// PhosphorWayland::ClipboardDevice.

#include "iclipboardsource.h"

#include <PhosphorWayland/ClipboardDevice.h>

#include <QByteArray>
#include <QMap>

namespace PhosphorServiceClipboard {

class WaylandClipboardSource : public IClipboardSource
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WaylandClipboardSource)

public:
    explicit WaylandClipboardSource(QObject* parent = nullptr);

    [[nodiscard]] quint64 read(const QString& mimeType, qint64 maxBytes) override;
    void cancelRead(quint64 id) override;
    [[nodiscard]] bool ownsSelection() const override;
    void setSelection(const QMap<QString, QByteArray>& data) override;
    void clearSelection() override;

private:
    PhosphorWayland::ClipboardDevice m_device;
};

} // namespace PhosphorServiceClipboard
