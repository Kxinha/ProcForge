#!/usr/bin/env bash
# Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Compila e roda o ProcForge em Wayland puro.
set -e
cd "$(dirname "$0")"
cmake -B build -G Ninja >/dev/null
cmake --build build
exec env QT_QPA_PLATFORM=wayland ./build/procforge "$@"
