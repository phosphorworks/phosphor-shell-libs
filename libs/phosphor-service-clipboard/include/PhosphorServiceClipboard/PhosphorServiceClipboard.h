// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceClipboard.h
 * @brief Umbrella header for the PhosphorServiceClipboard library.
 *
 * PhosphorServiceClipboard is a clipboard-history service for Phosphor-based
 * desktop shells. It watches the session clipboard through `phosphor-wayland`'s
 * `ClipboardDevice` (a data-control client), keeps a de-duplicated, capped,
 * on-disk history, and can re-apply any entry. It is the policy / history /
 * persistence layer over the raw device, composing it rather than binding the
 * protocol itself, so its public surface is a clean Qt/QML type with no Wayland
 * types leaking out.
 *
 * Shells consume:
 *   - `ClipboardService`: the clipboard-history host (the live history model and
 *     a copy / remove / clear path).
 *   - `ClipboardHistoryStore`: read-only data-oriented access to the in-memory
 *     history table exposed through `ClipboardService::historyStore()`.
 *   - `ClipboardFormats`: reads and writes contents in chosen formats, such as a
 *     list of files.
 */

#include <PhosphorServiceClipboard/ClipboardFormats.h>
#include <PhosphorServiceClipboard/ClipboardHistoryStore.h>
#include <PhosphorServiceClipboard/ClipboardService.h>
#include <PhosphorServiceClipboard/QmlRegistration.h>
