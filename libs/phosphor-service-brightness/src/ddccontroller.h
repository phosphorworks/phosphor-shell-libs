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
    /// same D-Bus connection after most failures (ddcutil 3), which can hang the
    /// call. No function of libddcutil ends that thread. Thus this returns
    /// `NotYet`, and makes no call, while the process can open no I2C device of a
    /// monitor, as before the login manager gives the access. libddcutil fails
    /// then.
    [[nodiscard]] BackendStart initialize() override;
    [[nodiscard]] MonitorOutputs outputs() override;
    /// ddca_redetect_displays. It starts no thread: libddcutil restarts only a
    /// display watch that runs, and nothing starts one.
    [[nodiscard]] bool detect() override;
    [[nodiscard]] std::optional<QList<MonitorReading>> probe(const std::atomic_bool& stopping) override;
    [[nodiscard]] std::optional<int> setBrightness(const QString& id, int value) override;

private:
    // Read VCP 0x10 from an already-open handle into current/max; false on error.
    static bool readLuminance(void* handle, int& current, int& maxValue);
    // The same for a display reference, which it opens and closes.
    static bool readDisplay(void* dref, int& current, int& maxValue);

    struct DisplayRef
    {
        QString id;
        void* dref = nullptr;
    };

    // Contiguous id -> DDCA_Display_Ref table of the displays that can do DDC.
    // The drefs are library-owned and valid until the next detect(), so we keep
    // value copies here and do not retain the display-info list. An entry stays
    // when a probe cannot read its display. A display that did not answer in the
    // last search has no entry, and needs a new search.
    std::vector<DisplayRef> m_refs;
};

} // namespace PhosphorServiceBrightness
