/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include "ProcInfo.h"
#include <QIcon>
#include <QList>
#include <QSet>
#include <QString>

// Catálogo e classificador inteligente de aplicativos Linux.
// Combina entradas .desktop (XDG, Flatpak, Snap), cgroups v2 do systemd
// (app.slice, app-*.scope, dbus-*.service), AppImages, Wine/Proton e a árvore
// de processos para transformar centenas de PIDs crus em grupos legíveis de
// Aplicativos, processos em Segundo plano e Sistema.
namespace app_catalog {

enum class Category {
    Application = 0, // aplicativos interativos abertos pelo usuário
    Background,      // serviços da sessão, bandejas, shells e scripts do usuário
    System           // processos de root, outros usuários e threads do kernel
};

struct DesktopApp {
    QString id;             // stem do arquivo .desktop (ex.: "google-chrome", "org.kde.dolphin")
    QString name;           // nome amigável localizado (ex.: "Google Chrome", "Dolphin")
    QString genericName;    // descrição curta localizada (ex.: "Navegador web")
    QString iconName;       // nome ou caminho do ícone
    QString execBin;        // basename do binário principal
    QString startupWmClass; // StartupWMClass em minúsculas
    bool    noDisplay = false;
    bool    terminal  = false;
};

struct AppGroup {
    QString         key;          // chave estável do grupo (para diff sem reset)
    QString         displayName;  // nome humano ("Google Chrome", "Telegram Desktop")
    QString         subtitle;     // descrição curta opcional ("Navegador web", serviço, etc.)
    QString         iconName;     // nome de ícone (fallback resolvido via proc_icons)
    Category        category = Category::Background;
    int             primaryPid = 0;
    quint64         primaryStarttime = 0;
    QList<ProcInfo> members;      // processos pertencentes ao grupo

    // Métricas agregadas do grupo.
    double          cpuPercent = 0.0;
    quint64         rssBytes   = 0;
    double          ioRate     = 0.0;
    int             threads    = 0;
    bool            allPaused  = false;
    bool            anyPaused  = false;
    bool            netBlocked = false;
    bool            limited    = false;
};

// Decodifica escapes do systemd (\x2d -> '-').
QString unescapeSystemd(const QString &s);

// Extrai o identificador de app de um caminho cgroup v2 (se houver).
// Ex.: ".../app.slice/app-com.google.Chrome-1595.scope" -> "com.google.Chrome"
//      ".../app.slice/app-google\x2dchrome@abc.service" -> "google-chrome"
//      ".../app.slice/app-flatpak-org.gimp.GIMP-99.scope" -> "org.gimp.GIMP"
QString extractCgroupAppId(const QString &cgroup, bool *inAppSlice = nullptr);

// Rótulo humano para um subprocesso dentro de um aplicativo expandido
// (ex.: "Processo principal", "Aba / Renderização", "Processo gráfico (GPU)").
QString subProcessRole(const ProcInfo &p, bool isPrimary);

// Resolve o ícone de um grupo (usa iconName do .desktop ou fallback do processo principal).
QIcon iconForGroup(const AppGroup &g);

// Resolve nome amigável e ícone (opcional) para um processo avulso (usado na aba Rede, etc.).
QString friendlyNameForProc(const ProcInfo &p, QIcon *iconOut = nullptr);

// Encontra uma entrada .desktop correspondente a um id ou binário (se existir).
const DesktopApp *findDesktopApp(const QString &idOrBin);

// Agrupa e classifica um snapshot completo de processos.
// myUid: UID do usuário atual; netBlockedPids / limitedPids: PIDs com marcador em /run/procforge.
QList<AppGroup> groupSnapshot(const QList<ProcInfo> &procs,
                              quint32 myUid,
                              const QSet<int> &netBlockedPids = {},
                              const QSet<int> &limitedPids = {});

// Lê os marcadores ativos em /run/procforge numa única passagem barata.
void scanProcforgeMarkers(QSet<int> *netBlockedPids, QSet<int> *limitedPids);

} // namespace app_catalog
