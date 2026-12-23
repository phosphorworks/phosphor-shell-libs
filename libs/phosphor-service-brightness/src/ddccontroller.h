// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "monitorbackend.h"

#include <vector>

namespace PhosphorServiceBrightness {

/**
 * @brief The libddcutil backend for external-monitor brightness (DDC/CI VCP
 * feature 0x10).
 *
 * Only built when PHOSPHORSERVICEBRIGHTNESS_HAVE_DDCUTIL. Every call blocks on
 * I2C (the first one probes all buses, and get/set are ~50ms+ with retries), so
 * only `MonitorWorker` may call it.
 *
 * The libddcutil opaque handles are held as `void*` so this header stays free
 * of the ddcutil includes; the `.cpp` casts them.
 */
class DdcController : public MonitorBackend
{
public:
    /// ddca_init2. It is not possible to repeat it: a second call is an error
    /// after a success, and starts one more watch thread of libddcutil on the
    /// same D-Bus connection after a failure, which can hang the call.
    [[nodiscard]] bool initialize() override;
    [[nodiscard]] QList<MonitorReading> probe(const std::atomic_bool& stopping) override;
    [[nodiscard]] std::optional<int> setBrightness(const QString& id, int value) override;

private:
    // Read VCP 0x10 from an already-open handle into current/max; false on error.
    static bool readLuminance(void* handle, int& current, int& maxValue);
    void rememberDisplay(const QString& id, void* dref);

    struct DisplayRef
    {
        QString id;
        void* dref = nullptr;
    };

    // Contiguous id -> DDCA_Display_Ref table. The drefs are library-owned
    // (valid until ddca_redetect_displays, which nothing calls), so we keep
    // value copies here and do not retain the display-info list. An entry stays
    // when a later probe cannot read its display: the display can answer again.
    std::vector<DisplayRef> m_refs;
};

} // namespace PhosphorServiceBrightness
