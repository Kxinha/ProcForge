// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KWinControl.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QStringList>
#include <QTemporaryFile>

namespace {

QString actionJs(kwin::WinAction a)
{
    switch (a) {
    case kwin::WinAction::Activate:   return QStringLiteral("w.minimized=false; workspace.activeWindow=w;");
    case kwin::WinAction::Close:      return QStringLiteral("w.closeWindow();");
    case kwin::WinAction::Minimize:   return QStringLiteral("w.minimized=true;");
    case kwin::WinAction::Unminimize: return QStringLiteral("w.minimized=false;");
    }
    return {};
}

} // namespace

namespace kwin {

bool runAction(int pid, WinAction action, QString *err)
{
    return runActionForPids({pid}, action, err);
}

bool runActionForPids(const QList<int> &pids, WinAction action, QString *err)
{
    if (pids.isEmpty()) {
        if (err) *err = QStringLiteral("nenhum PID informado");
        return false;
    }
    QStringList numList;
    numList.reserve(pids.size());
    for (int p : pids)
        if (p > 0) numList.append(QString::number(p));
    if (numList.isEmpty()) {
        if (err) *err = QStringLiteral("nenhum PID válido informado");
        return false;
    }

    const QString js = QStringLiteral(
        "const pids=new Set([%1]);\n"
        "const wins=(typeof workspace.windowList==='function')"
        "?workspace.windowList():workspace.clientList();\n"
        "for(const w of wins){ if(pids.has(w.pid)){ %2 } }\n")
        .arg(numList.join(QLatin1Char(',')), actionJs(action));

    QTemporaryFile f(QDir::tempPath() + QStringLiteral("/procforge_kwin_XXXXXX.js"));
    if (!f.open()) { if (err) *err = QStringLiteral("não criei o arquivo temporário do script"); return false; }
    f.write(js.toUtf8());
    f.flush();

    const QString plugin =
        QStringLiteral("procforge_%1_%2").arg(pids.first()).arg(QDateTime::currentMSecsSinceEpoch());
    auto bus = QDBusConnection::sessionBus();

    QDBusInterface scripting(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                             QStringLiteral("org.kde.kwin.Scripting"), bus);
    const QDBusReply<int> id = scripting.call(QStringLiteral("loadScript"), f.fileName(), plugin);
    if (!id.isValid()) {
        if (err) *err = scripting.lastError().message().isEmpty()
                            ? QStringLiteral("KWin não aceitou o script")
                            : scripting.lastError().message();
        return false;
    }
    QDBusInterface script(QStringLiteral("org.kde.KWin"),
                          QStringLiteral("/Scripting/Script%1").arg(id.value()),
                          QStringLiteral("org.kde.kwin.Script"), bus);
    script.call(QStringLiteral("run"));
    scripting.call(QStringLiteral("unloadScript"), plugin);
    return true;
}

} // namespace kwin
