/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include <QObject>
#include <QString>

class QSystemTrayIcon;
class QAction;
class QMainWindow;

// Ícone na bandeja do sistema: reabrir a janela, checar atualização e
// alternar "iniciar com o sistema" (autostart XDG). Se a opção "closeToTray"
// estiver ligada, o X da janela principal esconde para cá em vez de fechar
// (MainWindow::closeEvent); o "Sair" fica no menu do tray e no menu Arquivo.
class TrayIcon : public QObject {
    Q_OBJECT
public:
    explicit TrayIcon(QMainWindow *window);

    bool isSupported() const { return m_tray != nullptr; }
    void notify(const QString &title, const QString &text);
    void setStatus(double cpuPercent, quint64 memUsed, quint64 memTotal);

Q_SIGNALS:
    void quitRequested();
    void checkUpdatesRequested();
    void notificationClicked();

private:
    QMainWindow      *m_window = nullptr;
    QSystemTrayIcon  *m_tray = nullptr;
    QAction          *m_autostartAction = nullptr;
};
