/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include <QList>
#include <QString>

// Manipulação de janelas de outro processo no Wayland via KWin scripting
// (org.kde.kwin.Scripting no D-Bus de sessão). Carrega um pequeno JS que acha as
// janelas cujo w.pid pertence ao processo (ou grupo de processos) e age sobre elas.
namespace kwin {

enum class WinAction { Activate, Close, Minimize, Unminimize };

bool runAction(int pid, WinAction action, QString *err);
bool runActionForPids(const QList<int> &pids, WinAction action, QString *err);

} // namespace kwin
