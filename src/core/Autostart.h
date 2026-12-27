/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include <QString>

// Entrada de autostart XDG (~/.config/autostart) — "Iniciar com o sistema" no tray.
// Fonte da verdade é o próprio arquivo .desktop; não duplicamos o estado em QSettings.
namespace autostart {

bool isEnabled();
bool setEnabled(bool on);

} // namespace autostart
