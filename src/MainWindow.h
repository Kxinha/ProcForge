/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include "core/ProcInfo.h"
#include <QElapsedTimer>
#include <QMainWindow>
#include <QMap>

class QTreeView;
class QLineEdit;
class QLabel;
class QThread;
class QCloseEvent;
class QPushButton;
class QCheckBox;
class QProgressBar;
class ProcessModel;
class ProcessFilterProxy;
class ProcessCollector;
class AppsPanel;
class DetailPanel;
class TrayIcon;
class UpdateManager;
class QSplitter;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // true = botão X esconde na bandeja; false (padrão) = fecha o app.
    static bool closeToTray();

protected:
    void closeEvent(QCloseEvent *event) override;

private Q_SLOTS:
    void onSnapshot(const QList<ProcInfo> &procs);
    void onCurrentChanged(const QModelIndex &current, const QModelIndex &previous);
    void showContextMenu(const QPoint &pos);
    void setInterval(int ms);
    void onProcEvent(uint what, uint pid, uint ppid);   // cn_proc em push
    void goToProcess(int pid);                          // seleciona o pid na aba Processos

private:
    bool     currentInfo(ProcInfo &out) const;   // processo selecionado (fonte)
    QList<ProcInfo> selectedInfos() const;       // todos os processos selecionados na aba Processos
    void     signalCurrent(int sig);
    void     killTreeCurrent();
    void     reniceCurrent();
    void     affinityCurrent();
    void     injectCurrent();
    void     cgroupLimitCurrent();
    void     cgroupReleaseCurrent();
    void     netBlockCurrent(bool block);
    void     schedCurrent();
    void     prlimitCurrent();
    void     threadsCurrent();
    void     namespacesCurrent();
    void     ebpfCurrent();
    void     propertiesCurrent();
    void     copyPidCurrent();
    void     setNiceCurrent(int nice);              // menu Prioridade (classes do PH)
    void     goToParentCurrent();
    void     openLocationCurrent();
    void     copyTextCurrent(int what);             // 0 nome, 1 cmdline, 2 exe, 3 linha
    bool     confirmSignal(const ProcInfo &pi, int sig);
    void     saveProcessList();
    void     showHeaderMenu(const QPoint &pos);
    void     resubscribeSoon();
    void     expandTreeSmart();
    // ações compartilhadas com a aba humanizada "Aplicativos"
    void     closeTargets(const QString &label, const QList<ProcInfo> &targets, bool forceKill);
    void     pauseToggleTargets(const QString &label, const QList<ProcInfo> &targets, bool pause);
    void     setPriorityTargets(const QString &label, const QList<ProcInfo> &targets, int nice);
    void     netBlockTargets(const QString &label, const QList<ProcInfo> &targets, bool block);
    void     cgroupLimitTargets(const QString &label, const QList<ProcInfo> &targets);
    void     cgroupReleaseTargets(const QString &label, const QList<ProcInfo> &targets);
    void     openLocationProc(const ProcInfo &pi);
    void     propertiesProc(const ProcInfo &pi);
    void     scannerProc(const ProcInfo &pi);
    // barra de ferramentas / menus
    void     runCommand();
    void     runAsDialog();   // "Executar como…" (novo processo via helper)
    void     findHandlesOrDlls();
    void     systemInformation();
    void     aboutDialog();
    void     checkForUpdates();
    void     populateUsersMenu();
    void     openOptions();

private:
    QWidget *buildProcessTab();
    void     buildMenusAndToolbar();

    AppsPanel           *m_appsPanel = nullptr;
    ProcessModel        *m_model = nullptr;
    ProcessFilterProxy  *m_proxy = nullptr;
    QTreeView           *m_tree = nullptr;
    class QTabWidget    *m_tabs = nullptr;
    DetailPanel         *m_detail = nullptr;
    QLineEdit           *m_search = nullptr;
    QLabel              *m_countLabel = nullptr;
    QLabel              *m_cpuLabel = nullptr;
    QProgressBar        *m_cpuBar = nullptr;
    QLabel              *m_memLabel = nullptr;
    QProgressBar        *m_memBar = nullptr;
    class QMenu         *m_usersMenu = nullptr;
    QPushButton         *m_btnFlat = nullptr;
    QPushButton         *m_btnTree = nullptr;
    QPushButton         *m_btnScopeAll = nullptr;
    QPushButton         *m_btnScopeMine = nullptr;
    QPushButton         *m_btnScopeSvc = nullptr;
    QPushButton         *m_btnScopeSys = nullptr;
    QCheckBox           *m_chkHideKernel = nullptr;
    QPushButton         *m_btnToggleDetails = nullptr;
    QMap<QString, int>   m_userCounts;
    bool                 m_didInitialExpand = false;
    int                  m_procsTabIndex = 1;

    ProcessCollector    *m_collector = nullptr;
    QThread             *m_collectorThread = nullptr;
    class QTimer        *m_eventDebounce = nullptr;
    bool                 m_subscribed = false;
    int                  m_currentIntervalMs = 1000;  // 0 = parado (manual)
    QElapsedTimer        m_lastScanTimer;              // p/ eventos cn_proc respeitarem o intervalo

    TrayIcon            *m_tray = nullptr;
    UpdateManager       *m_updates = nullptr;
    QSplitter           *m_splitter = nullptr;
    double               m_cpuTotal = 0.0;
};
