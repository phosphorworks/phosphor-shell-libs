// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

/**
 * @file PhosphorServiceMpris.h
 * @brief Umbrella header for the PhosphorServiceMpris library.
 *
 * Exposes MPRIS2 (`org.mpris.MediaPlayer2.*`) media-player discovery,
 * metadata, and transport controls as Qt/QML-friendly types
 * (`MprisHost`, `MprisPlayer`, `MprisPlayerModel`) backed by the
 * QObject-free `MprisStore`. This library has no UI. The shell decides
 * how to render a now-playing card, transport bar, or media pop-out.
 */

#include <PhosphorServiceMpris/MprisHost.h>
#include <PhosphorServiceMpris/MprisPlayer.h>
#include <PhosphorServiceMpris/MprisPlayerModel.h>
#include <PhosphorServiceMpris/MprisStore.h>
#include <PhosphorServiceMpris/QmlRegistration.h>
