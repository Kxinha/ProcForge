// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"
#include "model/ProcessModel.h"
#include "model/ProcessFilterProxy.h"
#include "model/ProcessCollector.h"
#include "actions/ProcessActions.h"
#include "inject/LibraryInjector.h"
#include "core/ThreadController.h"
#include "core/KWinControl.h"
#include "core/ThemeManager.h"
#include "core/Procfs.h"
#include "core/TrayIcon.h"
#include "panels/AppsPanel.h"
#include "panels/DetailPanel.h"
#include "panels/ScannerWindow.h"
#include "panels/SystemTabs.h"
#include "panels/ProcessProperties.h"
#include "panels/SysInfoWindow.h"
#include "panels/FindHandlesDialog.h"
#include "panels/UpdateDialog.h"
#include "HelperClient.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QDesktopServices>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>
#include <QUrl>

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QTableWidget>
#include <QTimer>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#include <pwd.h>

#include <KLocalizedString>
#include <KMessageBox>
#include <KGuiItem>
#include <KStandardGuiItem>
#include <KFormat>

#include <csignal>
#include <QApplication>
#include <QCloseEvent>
#include <QIcon>
#include <QKeySequence>
#include <QMap>
#include <QProcess>
#include <QSettings>
#include <QSizePolicy>
#include <QSysInfo>
#include <QTabWidget>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <functional>
#include <QCheckBox>
#include <QButtonGroup>
#include <QFrame>
#include <QSet>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QSplitter>
#include <QStatusBar>
#include <QThread>
#include <QToolBar>
#include <QTreeView>
#include <QVBoxLayout>
#include <QActionGroup>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    const QString host = QSysInfo::machineHostName();
    const QString user = QString::fromLocal8Bit(qgetenv("USER"));
    setWindowTitle(QStringLiteral("ProcForge  [%1@%2]").arg(user, host));
    setWindowIcon(QIcon(QStringLiteral(":/procforge.png")));
    resize(1200, 790);
    restoreGeometry(QSettings().value(QStringLiteral("ui/geometry")).toByteArray());

    // ---- aba 0: Aplicativos (visão humanizada e agrupada) ----
    m_appsPanel = new AppsPanel(this);
    auto runWinForPids = [this](const QList<int> &pids, kwin::WinAction a) {
        QString err;
        if (!kwin::runActionForPids(pids, a, &err))
            KMessageBox::error(this, err);
    };
    connect(m_appsPanel, &AppsPanel::focusWindowRequested, this,
            [runWinForPids](const QList<int> &pids) { runWinForPids(pids, kwin::WinAction::Activate); });
    connect(m_appsPanel, &AppsPanel::minimizeWindowRequested, this,
            [runWinForPids](const QList<int> &pids) { runWinForPids(pids, kwin::WinAction::Minimize); });
    connect(m_appsPanel, &AppsPanel::closeWindowRequested, this,
            [runWinForPids](const QList<int> &pids) { runWinForPids(pids, kwin::WinAction::Close); });
    connect(m_appsPanel, &AppsPanel::closeTargetsRequested, this, &MainWindow::closeTargets);
    connect(m_appsPanel, &AppsPanel::pauseToggleRequested, this, &MainWindow::pauseToggleTargets);
    connect(m_appsPanel, &AppsPanel::netBlockRequested, this, &MainWindow::netBlockTargets);
    connect(m_appsPanel, &AppsPanel::limitResourcesRequested, this, &MainWindow::cgroupLimitTargets);
    connect(m_appsPanel, &AppsPanel::releaseLimitsRequested, this, &MainWindow::cgroupReleaseTargets);
    connect(m_appsPanel, &AppsPanel::setPriorityRequested, this, &MainWindow::setPriorityTargets);
    connect(m_appsPanel, &AppsPanel::propertiesRequested, this, &MainWindow::propertiesProc);
    connect(m_appsPanel, &AppsPanel::scannerRequested, this, &MainWindow::scannerProc);
    connect(m_appsPanel, &AppsPanel::openLocationRequested, this, &MainWindow::openLocationProc);
    connect(m_appsPanel, &AppsPanel::goToProcessRequested, this, &MainWindow::goToProcess);

    // ---- aba 1: Processos (lista simples / árvore PID + filtros rápidos + detalhes recolhíveis) ----
    QWidget *procsPage = buildProcessTab();

    // ---- abas: Aplicativos | Processos | Serviços | Rede | Disco ----
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(m_appsPanel, i18n("Aplicativos"));
    m_procsTabIndex = m_tabs->addTab(procsPage, i18n("Processos"));
    auto *services = new ServicesPanel(this);
    auto *network = new NetworkPanel(this);
    m_tabs->addTab(services, i18n("Serviços"));
    m_tabs->addTab(network, i18n("Rede"));
    m_tabs->addTab(new DiskPanel(this), i18n("Disco"));
    connect(services, &ServicesPanel::goToProcess, this, &MainWindow::goToProcess);
    connect(network, &NetworkPanel::goToProcess, this, &MainWindow::goToProcess);
    {
        const int savedTab = QSettings().value(QStringLiteral("ui/lastTabV2"), 0).toInt();
        m_tabs->setCurrentIndex(qBound(0, savedTab, m_tabs->count() - 1));
    }
    connect(m_tabs, &QTabWidget::currentChanged, this,
            [](int i) { QSettings().setValue(QStringLiteral("ui/lastTabV2"), i); });
    setCentralWidget(m_tabs);

    buildMenusAndToolbar();

    // ---- barra de status com mini-indicadores visuais ----
    auto mkHealthBar = [this]() {
        auto *bar = new QProgressBar(this);
        bar->setRange(0, 100);
        bar->setTextVisible(false);
        bar->setFixedSize(64, 10);
        return bar;
    };
    m_cpuLabel   = new QLabel(this);
    m_cpuBar     = mkHealthBar();
    m_memLabel   = new QLabel(this);
    m_memBar     = mkHealthBar();
    m_countLabel = new QLabel(this);
    statusBar()->addWidget(m_cpuLabel);
    statusBar()->addWidget(m_cpuBar);
    statusBar()->addWidget(new QLabel(QStringLiteral("   "), this));
    statusBar()->addWidget(m_memLabel);
    statusBar()->addWidget(m_memBar);
    statusBar()->addWidget(new QLabel(QStringLiteral("   "), this));
    statusBar()->addWidget(m_countLabel);

    // ---- coletor em thread de fundo ----
    m_collectorThread = new QThread(this);
    m_collector = new ProcessCollector;          // sem parent: será movido de thread
    m_collector->moveToThread(m_collectorThread);
    connect(m_collectorThread, &QThread::finished,
            m_collector, &QObject::deleteLater);
    connect(m_collector, &ProcessCollector::snapshotReady,
            m_appsPanel, &AppsPanel::applySnapshot);
    connect(m_collector, &ProcessCollector::snapshotReady,
            m_model, &ProcessModel::applySnapshot);
    connect(m_collector, &ProcessCollector::snapshotReady,
            this, &MainWindow::onSnapshot);
    connect(m_collector, &ProcessCollector::cpuUsage, this, [this](double pct) {
        m_cpuTotal = pct;
        m_cpuLabel->setText(i18n("CPU: %1%", QString::number(pct, 'f', 2)));
        if (m_cpuBar) m_cpuBar->setValue(qBound(0, int(pct + 0.5), 100));
    });
    m_collectorThread->start();
    m_currentIntervalMs = QSettings().value(QStringLiteral("intervalMs"), 1000).toInt();
    m_lastScanTimer.start();
    QMetaObject::invokeMethod(m_collector, "start", Qt::QueuedConnection, Q_ARG(int, m_currentIntervalMs));

    // ---- eventos de processo em push (cn_proc): atualização quase instantânea ----
    m_eventDebounce = new QTimer(this);
    m_eventDebounce->setSingleShot(true);
    m_eventDebounce->setInterval(60);
    connect(m_eventDebounce, &QTimer::timeout, this, [this]() {
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
    if (QSettings().value(QStringLiteral("realtimeEvents"), true).toBool() && helper::available())
        m_subscribed = helper::subscribeProcEvents(this, SLOT(onProcEvent(uint,uint,uint)));
    // Se o helper sair enquanto assinamos (binário atualizado, reinício), assina
    // de novo: a chamada reativa o helper novo pelo D-Bus.
    auto *watcher = new QDBusServiceWatcher(QStringLiteral("org.procforge.Helper1"),
                                            QDBusConnection::systemBus(),
                                            QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &MainWindow::resubscribeSoon);

    // ---- ícone na bandeja: reabrir, checar atualização, iniciar com o sistema ----
    m_tray = new TrayIcon(this);
    connect(m_tray, &TrayIcon::quitRequested, qApp, &QApplication::quit);
    m_updates = new UpdateManager(this, m_tray);
    connect(m_tray, &TrayIcon::checkUpdatesRequested, this, &MainWindow::checkForUpdates);
}

void MainWindow::resubscribeSoon()
{
    if (!m_subscribed)
        return;
    QTimer::singleShot(1500, this, [this]() {
        if (m_subscribed)
            helper::subscribeProcEvents(this, SLOT(onProcEvent(uint,uint,uint)));
    });
}

void MainWindow::checkForUpdates()
{
    m_updates->checkNow(true);
}

bool MainWindow::closeToTray()
{
    return QSettings().value(QStringLiteral("closeToTray"), false).toBool();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Opção "Ao fechar a janela, manter na bandeja" (Opções, desligada por
    // padrão como no Process Hacker): com ela e com tray disponível, o X só
    // esconde a janela. Sem ela, o X fecha o ProcForge de verdade. O Sair do
    // menu e do tray vai direto em QApplication::quit() (não passa por close()).
    if (closeToTray() && m_tray && m_tray->isSupported()) {
        event->ignore();
        hide();
        return;
    }
    event->accept();
    QApplication::quit();
}

// Ícone de tema com fallback, para a toolbar/menus.
static QIcon ic(const char *name) { return QIcon::fromTheme(QString::fromLatin1(name)); }

QWidget *MainWindow::buildProcessTab()
{
    auto *page = new QWidget(this);
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(6);

    // ---- modelo + proxy + visão ----
    m_model = new ProcessModel(this);
    m_proxy = new ProcessFilterProxy(this);
    m_proxy->setSourceModel(m_model);

    QSettings st;
    const bool savedFlat = st.value(QStringLiteral("ui/processFlatMode"), true).toBool();
    const int savedScope = st.value(QStringLiteral("ui/processScope"), int(ProcessFilterProxy::MyProcesses)).toInt();
    const bool savedHideKernel = st.value(QStringLiteral("ui/hideKernelThreads"), true).toBool();
    const bool savedDetails = st.value(QStringLiteral("ui/showDetails"), false).toBool();

    m_model->setFlatMode(savedFlat);
    m_proxy->setScopeFilter(static_cast<ProcessFilterProxy::ScopeFilter>(
        qBound(0, savedScope, int(ProcessFilterProxy::SystemOnly))));
    m_proxy->setHideKernelThreads(savedHideKernel);

    // ---- barra de filtros rápidos e modo de visualização ----
    auto *bar = new QHBoxLayout;
    bar->setSpacing(6);

    auto *modeGroup = new QButtonGroup(page);
    modeGroup->setExclusive(true);
    m_btnFlat = new QPushButton(ic("view-list-details"), i18n("Lista simples"), page);
    m_btnFlat->setObjectName(QStringLiteral("btnModeFlat"));
    m_btnFlat->setCheckable(true);
    m_btnFlat->setCursor(Qt::PointingHandCursor);
    m_btnFlat->setToolTip(i18n("Lista plana: ordenar por CPU ou Memória coloca os processos mais pesados direto no topo."));
    m_btnTree = new QPushButton(ic("view-list-tree"), i18n("Árvore (PID)"), page);
    m_btnTree->setObjectName(QStringLiteral("btnModeTree"));
    m_btnTree->setCheckable(true);
    m_btnTree->setCursor(Qt::PointingHandCursor);
    m_btnTree->setToolTip(i18n("Árvore clássica de processos por processo pai (PPID)."));
    modeGroup->addButton(m_btnFlat, 1);
    modeGroup->addButton(m_btnTree, 0);
    (savedFlat ? m_btnFlat : m_btnTree)->setChecked(true);
    bar->addWidget(m_btnFlat);
    bar->addWidget(m_btnTree);

    auto *sep1 = new QFrame(page);
    sep1->setFrameShape(QFrame::VLine);
    sep1->setFrameShadow(QFrame::Sunken);
    bar->addWidget(sep1);

    auto *scopeGroup = new QButtonGroup(page);
    scopeGroup->setExclusive(true);
    auto mkScope = [page, scopeGroup](const QString &lbl, ProcessFilterProxy::ScopeFilter sf) {
        auto *b = new QPushButton(lbl, page);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        scopeGroup->addButton(b, int(sf));
        return b;
    };
    m_btnScopeMine = mkScope(i18n("Meus processos"), ProcessFilterProxy::MyProcesses);
    m_btnScopeAll  = mkScope(i18n("Todos"), ProcessFilterProxy::AllProcesses);
    m_btnScopeSvc  = mkScope(i18n("Serviços"), ProcessFilterProxy::ServicesOnly);
    m_btnScopeSys  = mkScope(i18n("Sistema"), ProcessFilterProxy::SystemOnly);
    if (auto *b = scopeGroup->button(int(m_proxy->scopeFilter())))
        b->setChecked(true);
    bar->addWidget(m_btnScopeMine);
    bar->addWidget(m_btnScopeAll);
    bar->addWidget(m_btnScopeSvc);
    bar->addWidget(m_btnScopeSys);

    m_chkHideKernel = new QCheckBox(i18n("Ocultar threads do kernel"), page);
    m_chkHideKernel->setChecked(savedHideKernel);
    bar->addWidget(m_chkHideKernel);

    bar->addStretch();

    m_btnToggleDetails = new QPushButton(ic("view-preview"), i18n("Detalhes (FDs / Mapas)"), page);
    m_btnToggleDetails->setCheckable(true);
    m_btnToggleDetails->setChecked(savedDetails);
    m_btnToggleDetails->setCursor(Qt::PointingHandCursor);
    m_btnToggleDetails->setToolTip(i18n("Mostra ou oculta o painel inferior de descritores abertos e bibliotecas mapeadas."));
    bar->addWidget(m_btnToggleDetails);
    lay->addLayout(bar);

    m_tree = new QTreeView(page);
    m_tree->setObjectName(QStringLiteral("processTree"));
    m_tree->setModel(m_proxy);
    m_tree->setSortingEnabled(true);
    m_tree->sortByColumn(ProcessModel::ColCpu, Qt::DescendingOrder);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setExpandsOnDoubleClick(false);  // duplo-clique abre Propriedades
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setRootIsDecorated(!savedFlat);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(ProcessModel::ColName, 260);
    m_tree->setColumnWidth(ProcessModel::ColPid, 64);
    m_tree->setColumnWidth(ProcessModel::ColCpu, 64);
    m_tree->setColumnWidth(ProcessModel::ColIo, 96);
    m_tree->setColumnWidth(ProcessModel::ColMem, 104);
    m_tree->setColumnWidth(ProcessModel::ColUser, 115);
    for (int c = ProcessModel::kDefaultColumns; c < ProcessModel::ColumnCount; ++c)
        m_tree->header()->setSectionHidden(c, true);
    m_tree->header()->setSectionsMovable(true);
    m_tree->header()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree->header(), &QWidget::customContextMenuRequested,
            this, &MainWindow::showHeaderMenu);
    {
        const QByteArray hdr = st.value(QStringLiteral("ui/processHeader")).toByteArray();
        if (!hdr.isEmpty() && st.value(QStringLiteral("ui/processHeaderColumns")).toInt() == ProcessModel::ColumnCount)
            m_tree->header()->restoreState(hdr);
    }
    connect(m_tree, &QWidget::customContextMenuRequested,
            this, &MainWindow::showContextMenu);
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged,
            this, &MainWindow::onCurrentChanged);
    connect(m_tree, &QAbstractItemView::doubleClicked, this,
            [this](const QModelIndex &) { propertiesCurrent(); });

    connect(modeGroup, &QButtonGroup::idClicked, this, [this](int flatId) {
        const bool flat = (flatId != 0);
        m_model->setFlatMode(flat);
        m_tree->setRootIsDecorated(!flat);
        QSettings().setValue(QStringLiteral("ui/processFlatMode"), flat);
        if (!flat)
            expandTreeSmart();
    });
    connect(scopeGroup, &QButtonGroup::idClicked, this, [this](int sc) {
        m_proxy->setScopeFilter(static_cast<ProcessFilterProxy::ScopeFilter>(sc));
        QSettings().setValue(QStringLiteral("ui/processScope"), sc);
        if (!m_model->flatMode())
            expandTreeSmart();
    });
    connect(m_chkHideKernel, &QCheckBox::toggled, this, [this](bool hide) {
        m_proxy->setHideKernelThreads(hide);
        QSettings().setValue(QStringLiteral("ui/hideKernelThreads"), hide);
    });

    // ---- painel de detalhes (recolhível) ----
    m_detail = new DetailPanel(page);
    m_detail->setVisible(savedDetails);
    connect(m_btnToggleDetails, &QPushButton::toggled, this, [this](bool show) {
        m_detail->setVisible(show);
        QSettings().setValue(QStringLiteral("ui/showDetails"), show);
    });

    auto *splitter = new QSplitter(Qt::Vertical, page);
    m_splitter = splitter;
    splitter->addWidget(m_tree);
    splitter->addWidget(m_detail);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->restoreState(st.value(QStringLiteral("ui/splitter")).toByteArray());
    lay->addWidget(splitter, 1);

    return page;
}

void MainWindow::expandTreeSmart()
{
    if (m_model->flatMode())
        return;
    // Expande a árvore evitando abrir o kthreadd (PID 2) e suas centenas de kworkers.
    std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
        const int rows = m_proxy->rowCount(parent);
        for (int r = 0; r < rows; ++r) {
            const QModelIndex idx = m_proxy->index(r, 0, parent);
            const int pid = idx.data(ProcessModel::PidRole).toInt();
            const bool isKernel = idx.data(ProcessModel::KernelRole).toBool();
            if (pid == 2 || isKernel)
                continue;
            if (m_proxy->rowCount(idx) > 0) {
                m_tree->expand(idx);
                walk(idx);
            }
        }
    };
    walk(QModelIndex());
}

void MainWindow::buildMenusAndToolbar()
{
    // ===================== Menu bar =====================
    // -- Arquivo --
    auto *mFile = menuBar()->addMenu(i18n("&Arquivo"));
    connect(mFile->addAction(ic("system-run"), i18n("Executar...")), &QAction::triggered,
            this, &MainWindow::runCommand);
    connect(mFile->addAction(ic("system-users"), i18n("Executar como...")), &QAction::triggered,
            this, &MainWindow::runAsDialog);
    mFile->addSeparator();
    connect(mFile->addAction(ic("edit-find"), i18n("Localizar arquivos abertos / bibliotecas...")),
            &QAction::triggered, this, &MainWindow::findHandlesOrDlls);
    auto *actSysInfo = mFile->addAction(ic("utilities-system-monitor"), i18n("Informação do sistema..."));
    actSysInfo->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_I));
    connect(actSysInfo, &QAction::triggered, this, &MainWindow::systemInformation);
    mFile->addSeparator();
    auto *actSave = mFile->addAction(ic("document-save-as"), i18n("Salvar lista de processos..."));
    actSave->setShortcut(QKeySequence::Save);
    connect(actSave, &QAction::triggered, this, &MainWindow::saveProcessList);
    mFile->addSeparator();
    connect(mFile->addAction(ic("configure"), i18n("Opções...")), &QAction::triggered,
            this, &MainWindow::openOptions);
    mFile->addSeparator();
    auto *actQuit = mFile->addAction(ic("application-exit"), i18n("Sair"));
    actQuit->setShortcut(QKeySequence::Quit);
    connect(actQuit, &QAction::triggered, qApp, &QApplication::quit);

    // -- Ver (View) --
    auto *mView = menuBar()->addMenu(i18n("&Ver"));
    auto *actRefresh = mView->addAction(ic("view-refresh"), i18n("Atualizar"));
    actRefresh->setShortcut(QKeySequence::Refresh);
    connect(actRefresh, &QAction::triggered, this, [this]() {
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
    auto *intervalMenu = mView->addMenu(i18n("Intervalo de atualização"));
    auto *intervalGroup = new QActionGroup(this);
    const int savedIntervalMs = QSettings().value(QStringLiteral("intervalMs"), 1000).toInt();
    struct { QString label; int ms; } opts[] = {
        {i18n("0,5 s"), 500}, {i18n("1 s"), 1000}, {i18n("2 s"), 2000}, {i18n("5 s"), 5000},
        {i18n("Parar (manual)"), 0},
    };
    for (auto &o : opts) {
        auto *a = intervalMenu->addAction(o.label);
        a->setCheckable(true);
        a->setActionGroup(intervalGroup);
        if (o.ms == savedIntervalMs) a->setChecked(true);
        const int ms = o.ms;
        connect(a, &QAction::triggered, this, [this, ms]() { setInterval(ms); });
    }
    mView->addSeparator();
    connect(mView->addAction(i18n("Expandir tudo")), &QAction::triggered, this, [this]() {
        if (m_tabs->currentIndex() == 0) m_appsPanel->treeView()->expandAll();
        else m_tree->expandAll();
    });
    connect(mView->addAction(i18n("Recolher tudo")), &QAction::triggered, this, [this]() {
        if (m_tabs->currentIndex() == 0) m_appsPanel->treeView()->collapseAll();
        else m_tree->collapseAll();
    });
    connect(mView->addAction(i18n("Escolher colunas...")), &QAction::triggered, this, [this]() {
        showHeaderMenu(m_tree->header()->mapFromGlobal(QCursor::pos()));
    });

    // -- Tema (aplica ao vivo) --
    mView->addSeparator();
    auto *themeMenu = mView->addMenu(i18n("Tema"));
    auto *themeGroup = new QActionGroup(this);
    QSettings settings;
    const int curTheme = settings.value(QStringLiteral("theme"), int(theme::System)).toInt();
    struct { QString label; theme::Theme t; } themes[] = {
        {i18n("Sistema (Breeze)"), theme::System},
        {i18n("Claro"), theme::Light},
        {i18n("Escuro"), theme::Dark},
        {i18n("Clássico (Process Hacker)"), theme::Classic},
    };
    for (auto &th : themes) {
        auto *a = themeMenu->addAction(th.label);
        a->setCheckable(true);
        a->setActionGroup(themeGroup);
        if (int(th.t) == curTheme) a->setChecked(true);
        const theme::Theme t = th.t;
        connect(a, &QAction::triggered, this, [this, t]() {
            theme::apply(t);
            QSettings().setValue(QStringLiteral("theme"), int(t));
            m_tree->viewport()->update();
            m_appsPanel->treeView()->viewport()->update();
        });
    }

    // -- Idioma / Language (reinicia p/ aplicar) --
    auto *langMenu = mView->addMenu(i18n("Idioma / Language"));
    auto *langGroup = new QActionGroup(this);
    const QString curLang = settings.value(QStringLiteral("language"), QStringLiteral("system")).toString();
    struct { QString label; QString code; } langs[] = {
        {i18n("Automático (sistema)"), QStringLiteral("system")},
        {QStringLiteral("Português (Brasil)"), QStringLiteral("pt_BR")},
        {QStringLiteral("English (US)"), QStringLiteral("en")},
    };
    for (auto &lg : langs) {
        auto *a = langMenu->addAction(lg.label);
        a->setCheckable(true);
        a->setActionGroup(langGroup);
        if (lg.code == curLang) a->setChecked(true);
        const QString code = lg.code;
        connect(a, &QAction::triggered, this, [this, code]() {
            QSettings().setValue(QStringLiteral("language"), code);
            const auto btn = KMessageBox::questionTwoActions(
                this, i18n("O idioma muda ao reiniciar o ProcForge. Reiniciar agora?"),
                i18n("Idioma"), KGuiItem(i18n("Reiniciar")), KStandardGuiItem::cancel());
            if (btn == KMessageBox::PrimaryAction) {
                QProcess::startDetached(QApplication::applicationFilePath(), {});
                QApplication::quit();
            }
        });
    }

    // -- Ferramentas (Tools) -- agem sobre o processo selecionado
    auto *mTools = menuBar()->addMenu(i18n("&Ferramentas"));
    connect(mTools->addAction(i18n("Scanner de memória...")), &QAction::triggered, this, [this]() {
        ProcInfo pi; if (!currentInfo(pi)) return;
        auto *w = new ScannerWindow(pi.pid, pi.starttime, pi.name);
        w->setAttribute(Qt::WA_DeleteOnClose); w->show();
    });
    connect(mTools->addAction(i18n("Injetar biblioteca (.so)...")), &QAction::triggered,
            this, [this]() { injectCurrent(); });
    connect(mTools->addAction(i18n("Rastrear com eBPF...")), &QAction::triggered,
            this, [this]() { ebpfCurrent(); });
    connect(mTools->addAction(i18n("Namespaces / containers...")), &QAction::triggered,
            this, [this]() { namespacesCurrent(); });
    mTools->addSeparator();
    connect(mTools->addAction(i18n("Limitar recursos (cgroup)...")), &QAction::triggered,
            this, [this]() { cgroupLimitCurrent(); });
    connect(mTools->addAction(i18n("Escalonamento avançado...")), &QAction::triggered,
            this, [this]() { schedCurrent(); });

    // -- Usuários (Users) -- preenchido ao abrir
    m_usersMenu = menuBar()->addMenu(i18n("&Usuários"));
    connect(m_usersMenu, &QMenu::aboutToShow, this, &MainWindow::populateUsersMenu);

    // -- Ajuda (Help) --
    auto *mHelp = menuBar()->addMenu(i18n("Aj&uda"));
    connect(mHelp->addAction(ic("update-none"), i18n("Verificar atualizações...")), &QAction::triggered,
            this, &MainWindow::checkForUpdates);
    connect(mHelp->addAction(ic("internet-services"), i18n("Página do projeto")), &QAction::triggered,
            this, []() { QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Kxinha/ProcForge"))); });
    connect(mHelp->addAction(ic("tools-report-bug"), i18n("Relatar um problema")), &QAction::triggered,
            this, []() { QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Kxinha/ProcForge/issues"))); });
    mHelp->addSeparator();
    connect(mHelp->addAction(ic("help-about"), i18n("Sobre o ProcForge")), &QAction::triggered,
            this, &MainWindow::aboutDialog);

    // ===================== Toolbar =====================
    auto *tb = addToolBar(i18n("Principal"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(tb->addAction(ic("view-refresh"), i18n("Atualizar")), &QAction::triggered, this, [this]() {
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
    connect(tb->addAction(ic("utilities-system-monitor"), i18n("Informação do sistema")),
            &QAction::triggered, this, &MainWindow::systemInformation);
    connect(tb->addAction(ic("edit-find"), i18n("Arquivos abertos / libs")), &QAction::triggered,
            this, &MainWindow::findHandlesOrDlls);
    connect(tb->addAction(ic("configure"), i18n("Opções")), &QAction::triggered,
            this, &MainWindow::openOptions);

    // Atalhos que só valem com a lista de processos em foco (Del no campo de busca não mata nada).
    auto treeShortcut = [this](const QKeySequence &k, auto fn) {
        auto *a = new QAction(m_tree);
        a->setShortcut(k);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, fn);
        m_tree->addAction(a);
    };
    treeShortcut(QKeySequence::Delete, [this]() { signalCurrent(SIGTERM); });
    treeShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete), [this]() { killTreeCurrent(); });
    treeShortcut(QKeySequence(Qt::Key_Return), [this]() { propertiesCurrent(); });
    treeShortcut(QKeySequence(Qt::Key_Enter), [this]() { propertiesCurrent(); });
    treeShortcut(QKeySequence::Copy, [this]() { copyTextCurrent(3); });
    treeShortcut(QKeySequence(Qt::CTRL | Qt::Key_P), [this]() { goToParentCurrent(); });

    auto *spacer = new QWidget(tb);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);
    m_search = new QLineEdit(tb);
    m_search->setObjectName(QStringLiteral("processSearch"));
    m_search->setPlaceholderText(i18n("Buscar aplicativos ou processos (Ctrl+K)"));
    m_search->setToolTip(i18n("Busca por aplicativo, nome do processo, linha de comando, usuário ou PID.\n"
                              "Dicas: user:root filtra por usuário; pid:1234 encontra um PID exato."));
    m_search->setClearButtonEnabled(true);
    m_search->setMaximumWidth(360);
    m_search->addAction(ic("edit-find"), QLineEdit::LeadingPosition);
    connect(m_search, &QLineEdit::textChanged, m_proxy, &ProcessFilterProxy::setFilterText);
    connect(m_search, &QLineEdit::textChanged, m_appsPanel, &AppsPanel::setFilterText);
    tb->addWidget(m_search);
    auto *sc = new QAction(this);
    sc->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_K), QKeySequence::Find});
    connect(sc, &QAction::triggered, this, [this]() { m_search->setFocus(); m_search->selectAll(); });
    addAction(sc);
}

MainWindow::~MainWindow()
{
    QSettings st;
    st.setValue(QStringLiteral("ui/geometry"), saveGeometry());
    st.setValue(QStringLiteral("ui/processHeader"), m_tree->header()->saveState());
    st.setValue(QStringLiteral("ui/processHeaderColumns"), int(ProcessModel::ColumnCount));
    if (m_splitter) st.setValue(QStringLiteral("ui/splitter"), m_splitter->saveState());
    if (m_subscribed)
        helper::unsubscribeProcEvents();
    if (m_collectorThread) {
        m_collectorThread->quit();
        m_collectorThread->wait();
    }
}

void MainWindow::onProcEvent(uint what, uint pid, uint ppid)
{
    Q_UNUSED(what); Q_UNUSED(pid); Q_UNUSED(ppid);
    // "Parar" (manual): eventos de processo não disparam rescan automático.
    if (m_currentIntervalMs <= 0)
        return;
    // Já agendado: uma rajada de fork/exec/exit vira UM rescan (throttle real,
    // não um debounce que reagenda pra sempre enquanto o sistema estiver ocupado).
    if (m_eventDebounce->isActive())
        return;
    // Respeita o intervalo configurado como piso: só some mais rápido que isso
    // se já fazia tempo desde o último scan (sistema ocioso -> resposta ~instantânea).
    const qint64 elapsed = m_lastScanTimer.isValid() ? m_lastScanTimer.elapsed() : m_currentIntervalMs;
    const int wait = qBound(60, static_cast<int>(m_currentIntervalMs - elapsed), m_currentIntervalMs);
    m_eventDebounce->start(wait);
}

void MainWindow::goToProcess(int pid)
{
    m_tabs->setCurrentIndex(m_procsTabIndex);
    const QModelIndex src = m_model->indexForPid(pid);
    if (!src.isValid()) {
        statusBar()->showMessage(i18n("Processo %1 não está na lista.", pid), 3000);
        return;
    }
    QModelIndex idx = m_proxy->mapFromSource(src);
    if (!idx.isValid()) {
        // O processo estava oculto pelo filtro de escopo/kernel/busca: abre o escopo para mostrá-lo.
        if (m_proxy->scopeFilter() != ProcessFilterProxy::AllProcesses) {
            m_proxy->setScopeFilter(ProcessFilterProxy::AllProcesses);
            if (m_btnScopeAll) m_btnScopeAll->setChecked(true);
        }
        if (m_proxy->hideKernelThreads() && src.data(ProcessModel::KernelRole).toBool()) {
            m_proxy->setHideKernelThreads(false);
            if (m_chkHideKernel) m_chkHideKernel->setChecked(false);
        }
        if (m_proxy->isFiltering())
            m_search->clear();
        idx = m_proxy->mapFromSource(src);
    }
    if (!idx.isValid()) return;
    if (!m_model->flatMode()) {
        for (QModelIndex p = idx.parent(); p.isValid(); p = p.parent())
            m_tree->expand(p);
    }
    m_tree->setCurrentIndex(idx);
    m_tree->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    m_tree->setFocus();
}

void MainWindow::onSnapshot(const QList<ProcInfo> &procs)
{
    m_lastScanTimer.restart();
    m_userCounts.clear();
    int threads = 0;
    for (const ProcInfo &p : procs) {
        m_userCounts[p.user]++;
        threads += p.threads;
    }

    const procfs::MemInfo mi = procfs::memInfo();
    if (mi.total > 0) {
        static const KFormat fmt;
        const double memPct = 100.0 * double(mi.used()) / double(mi.total);
        m_memLabel->setText(i18n("Memória física: %1 (%2%)",
                                 fmt.formatByteSize(mi.used(), 2),
                                 QString::number(memPct, 'f', 2)));
        if (m_memBar) m_memBar->setValue(qBound(0, int(memPct + 0.5), 100));
        if (m_tray) m_tray->setStatus(m_cpuTotal, mi.used(), mi.total);
    }
    m_countLabel->setText(i18n("Processos: %1   Threads: %2", procs.size(), threads));

    if (!m_didInitialExpand && !procs.isEmpty()) {
        expandTreeSmart();
        m_didInitialExpand = true;
    }
}

void MainWindow::populateUsersMenu()
{
    m_usersMenu->clear();
    if (m_userCounts.isEmpty()) {
        m_usersMenu->addAction(i18n("(sem dados)"))->setEnabled(false);
        return;
    }
    for (auto it = m_userCounts.constBegin(); it != m_userCounts.constEnd(); ++it) {
        auto *a = m_usersMenu->addAction(i18n("%1  (%2 processos)", it.key(), it.value()));
        const QString u = it.key();
        connect(a, &QAction::triggered, this, [this, u]() {
            m_search->setText(QStringLiteral("user:") + u);   // filtra pelo usuário exato
        });
    }
}

void MainWindow::runCommand()
{
    bool ok = false;
    const QString cmd = QInputDialog::getText(this, i18n("Executar"),
                                              i18n("Programa e argumentos:"),
                                              QLineEdit::Normal, QString(), &ok);
    if (!ok || cmd.trimmed().isEmpty())
        return;
    const QStringList parts = QProcess::splitCommand(cmd);
    if (parts.isEmpty())
        return;
    if (!QProcess::startDetached(parts.first(), parts.mid(1)))
        KMessageBox::error(this, i18n("Não consegui iniciar: %1", cmd));
}

// "Executar como…": cria um NOVO processo como outro usuário, com cwd/nice/
// afinidade — via helper + polkit. Análogo ao "Run as…" do Process Hacker; é o
// que transforma o ProcForge de manipulador em CRIADOR de processos.
void MainWindow::runAsDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(i18n("Executar como…"));
    auto *form = new QFormLayout(&dlg);

    auto *program = new QLineEdit(&dlg);
    program->setPlaceholderText(QStringLiteral("/usr/bin/bash"));
    auto *args = new QLineEdit(&dlg);
    args->setPlaceholderText(i18n("argumentos (opcional)"));

    auto *user = new QComboBox(&dlg);
    user->setEditable(true);
    // Usuários reais do sistema (root + uid>=1000), com o atual pré-selecionado.
    QString cur;
    if (const struct passwd *me = ::getpwuid(::getuid())) cur = QString::fromLocal8Bit(me->pw_name);
    QStringList users;
    ::setpwent();
    while (const struct passwd *pw = ::getpwent()) {
        if (pw->pw_uid == 0 || (pw->pw_uid >= 1000 && pw->pw_uid < 65534))
            users << QString::fromLocal8Bit(pw->pw_name);
    }
    ::endpwent();
    users.removeDuplicates();
    users.sort();
    user->addItems(users);
    if (!cur.isEmpty()) user->setCurrentText(cur);

    auto *cwd = new QLineEdit(&dlg);
    cwd->setPlaceholderText(i18n("diretório de trabalho (vazio = home do usuário)"));
    auto *nice = new QSpinBox(&dlg);
    nice->setRange(-20, 19);
    nice->setValue(0);
    auto *affinity = new QLineEdit(&dlg);
    affinity->setPlaceholderText(i18n("CPUs, ex.: 0,1,2 (vazio = todas)"));

    form->addRow(i18n("Programa:"), program);
    form->addRow(i18n("Argumentos:"), args);
    form->addRow(i18n("Usuário:"), user);
    form->addRow(i18n("Dir. de trabalho:"), cwd);
    form->addRow(i18n("Prioridade (nice):"), nice);
    form->addRow(i18n("Afinidade de CPU:"), affinity);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    bb->button(QDialogButtonBox::Ok)->setText(i18n("Executar"));
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);

    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString prog = program->text().trimmed();
    if (prog.isEmpty()) {
        KMessageBox::error(this, i18n("Informe o programa a executar."));
        return;
    }
    const QStringList argList = args->text().trimmed().isEmpty()
        ? QStringList() : QProcess::splitCommand(args->text());
    QList<int> cpus;
    const QStringList cpuToks = affinity->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &t : cpuToks) {
        bool ok = false; const int c = t.trimmed().toInt(&ok);
        if (ok && c >= 0) cpus << c;
    }

    helper::launchProcessAsync(prog, argList, user->currentText().trimmed(),
                               cwd->text().trimmed(), nice->value(), cpus, this,
                               [this, prog](const QString &out, const QString &err) {
        if (!err.isEmpty()) {
            KMessageBox::error(this, i18n("Não consegui executar %1:\n%2", prog, err));
            return;
        }
        statusBar()->showMessage(i18n("Iniciado: %1 (%2)", prog, out), 6000);
    });
}

void MainWindow::findHandlesOrDlls()
{
    auto *dlg = new FindHandlesDialog(this);
    connect(dlg, &FindHandlesDialog::goToProcess, this, &MainWindow::goToProcess);
    dlg->show();
}

void MainWindow::systemInformation()
{
    SysInfoWindow::showWindow(this);
}

void MainWindow::aboutDialog()
{
    // Não ativa o helper (root) só para mostrar a versão: pergunta só se já roda.
    QString hv;
    if (helper::running())
        hv = helper::version();
    else if (helper::available())
        hv = i18n("instalado (inicia sob demanda)");
    const QString url = QStringLiteral("https://github.com/Kxinha/ProcForge");
    KMessageBox::information(this,
        i18n("<h3>ProcForge %1</h3>"
             "<p>Gerenciador e manipulador ativo de aplicativos e processos para Linux.</p>"
             "<p>Agrupamento inteligente de aplicativos com controle direto, além de "
             "ferramentas avançadas sobre primitivas nativas: procfs, pidfd, ptrace, "
             "process_vm_readv/writev, cgroups v2, netlink, eBPF e KWin, com helper "
             "D-Bus privilegiado e polkit por ação.</p>"
             "<p>Helper: %2</p>"
             "<p>Qt %3 · KDE Frameworks 6 · GPL-3.0-or-later<br>%4</p>",
             QCoreApplication::applicationVersion(),
             hv.isEmpty() ? i18n("não instalado") : hv,
             QString::fromLatin1(qVersion()),
             QStringLiteral("<a href=\"%1\">%2</a>").arg(url, url.mid(8))),
        i18n("Sobre o ProcForge"), QString(), KMessageBox::Notify | KMessageBox::AllowLink);
}

void MainWindow::openOptions()
{
    QSettings s;
    QDialog dlg(this);
    dlg.setWindowTitle(i18n("Opções"));
    auto *form = new QFormLayout(&dlg);

    auto *interval = new QComboBox(&dlg);
    struct { QString l; int ms; } iv[] = {
        {i18n("0,5 s"), 500}, {i18n("1 s"), 1000}, {i18n("2 s"), 2000}, {i18n("5 s"), 5000},
        {i18n("Parar (manual)"), 0}};
    for (auto &o : iv) interval->addItem(o.l, o.ms);
    if (int i = interval->findData(s.value(QStringLiteral("intervalMs"), 1000).toInt()); i >= 0)
        interval->setCurrentIndex(i);
    form->addRow(i18n("Intervalo de atualização:"), interval);

    auto *rt = new QCheckBox(i18n("Atualização em tempo real (eventos cn_proc via helper)"), &dlg);
    rt->setChecked(s.value(QStringLiteral("realtimeEvents"), true).toBool());
    form->addRow(QString(), rt);

    auto *autoUpd = new QCheckBox(i18n("Verificar atualizações automaticamente (ao abrir e a cada 12 h)"), &dlg);
    autoUpd->setChecked(UpdateManager::autoCheckEnabled());
    form->addRow(QString(), autoUpd);

    auto *toTray = new QCheckBox(i18n("Ao fechar a janela (X), manter o ProcForge na bandeja em vez de sair"), &dlg);
    toTray->setChecked(closeToTray());
    toTray->setEnabled(m_tray && m_tray->isSupported());
    form->addRow(QString(), toTray);

    auto *confirm = new QCheckBox(i18n("Confirmar antes de terminar ou matar processos"), &dlg);
    confirm->setChecked(KMessageBox::shouldBeShownContinue(QStringLiteral("confirm-signal")));
    form->addRow(QString(), confirm);

    auto *themeCb = new QComboBox(&dlg);
    themeCb->addItem(i18n("Sistema (Breeze)"), int(theme::System));
    themeCb->addItem(i18n("Claro"), int(theme::Light));
    themeCb->addItem(i18n("Escuro"), int(theme::Dark));
    themeCb->addItem(i18n("Clássico (Process Hacker)"), int(theme::Classic));
    if (int i = themeCb->findData(s.value(QStringLiteral("theme"), int(theme::System)).toInt()); i >= 0)
        themeCb->setCurrentIndex(i);
    form->addRow(i18n("Tema:"), themeCb);

    auto *langCb = new QComboBox(&dlg);
    langCb->addItem(i18n("Automático (sistema)"), QStringLiteral("system"));
    langCb->addItem(QStringLiteral("Português (Brasil)"), QStringLiteral("pt_BR"));
    langCb->addItem(QStringLiteral("English (US)"), QStringLiteral("en"));
    if (int i = langCb->findData(s.value(QStringLiteral("language"), QStringLiteral("system")).toString()); i >= 0)
        langCb->setCurrentIndex(i);
    form->addRow(i18n("Idioma / Language:"), langCb);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const int ms = interval->currentData().toInt();
    s.setValue(QStringLiteral("intervalMs"), ms);
    setInterval(ms);

    const bool rtOn = rt->isChecked();
    s.setValue(QStringLiteral("realtimeEvents"), rtOn);
    if (rtOn && !m_subscribed && helper::available())
        m_subscribed = helper::subscribeProcEvents(this, SLOT(onProcEvent(uint,uint,uint)));
    else if (!rtOn && m_subscribed) {
        helper::unsubscribeProcEvents();
        m_subscribed = false;
    }

    s.setValue(QStringLiteral("closeToTray"), toTray->isChecked());
    s.setValue(QStringLiteral("autoUpdateCheck"), autoUpd->isChecked());
    m_updates->applySettings();
    if (confirm->isChecked()) KMessageBox::enableMessage(QStringLiteral("confirm-signal"));
    else KMessageBox::saveDontShowAgainContinue(QStringLiteral("confirm-signal"));

    const int th = themeCb->currentData().toInt();
    s.setValue(QStringLiteral("theme"), th);
    theme::apply(theme::Theme(th));
    m_tree->viewport()->update();
    m_appsPanel->treeView()->viewport()->update();

    const QString newLang = langCb->currentData().toString();
    if (newLang != s.value(QStringLiteral("language"), QStringLiteral("system")).toString()) {
        s.setValue(QStringLiteral("language"), newLang);
        const auto btn = KMessageBox::questionTwoActions(
            this, i18n("O idioma muda ao reiniciar o ProcForge. Reiniciar agora?"),
            i18n("Idioma"), KGuiItem(i18n("Reiniciar")), KStandardGuiItem::cancel());
        if (btn == KMessageBox::PrimaryAction) {
            QProcess::startDetached(QApplication::applicationFilePath(), {});
            QApplication::quit();
        }
    }
}

void MainWindow::onCurrentChanged(const QModelIndex &current, const QModelIndex &)
{
    if (!current.isValid()) {
        m_detail->setProcess(0, 0, {});
        return;
    }
    const QModelIndex src = m_proxy->mapToSource(current);
    const ProcInfo pi = m_model->infoForIndex(src);
    m_detail->setProcess(pi.pid, pi.starttime, pi.name);
}

void MainWindow::setInterval(int ms)
{
    m_currentIntervalMs = ms;
    QMetaObject::invokeMethod(m_collector, "setInterval", Qt::QueuedConnection, Q_ARG(int, ms));
}

bool MainWindow::currentInfo(ProcInfo &out) const
{
    const QModelIndex cur = m_tree->currentIndex();
    if (!cur.isValid())
        return false;
    out = m_model->infoForIndex(m_proxy->mapToSource(cur));
    return out.pid > 0;
}

QList<ProcInfo> MainWindow::selectedInfos() const
{
    QList<ProcInfo> list;
    QSet<int> seen;
    if (m_tree->selectionModel()) {
        for (const QModelIndex &idx : m_tree->selectionModel()->selectedRows(0)) {
            const ProcInfo pi = m_model->infoForIndex(m_proxy->mapToSource(idx));
            if (pi.pid > 0 && !seen.contains(pi.pid)) {
                seen.insert(pi.pid);
                list.append(pi);
            }
        }
    }
    if (list.isEmpty()) {
        ProcInfo cur;
        if (currentInfo(cur))
            list.append(cur);
    }
    return list;
}

void MainWindow::showContextMenu(const QPoint &pos)
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    const ProcInfo pi = sel.first();
    const bool multi = sel.size() > 1;

    QMenu menu(this);
    if (multi) {
        menu.addSection(i18n("%1 processos selecionados", sel.size()));
    } else {
        menu.addSection(m_model->isDying(m_proxy->mapToSource(m_tree->currentIndex()))
                            ? i18n("%1 (PID %2, encerrado)", pi.name, QString::number(pi.pid))
                            : i18n("%1 (PID %2)", pi.name, QString::number(pi.pid)));
    }

    // ---- Ações principais do dia a dia ----
    auto *aProps = menu.addAction(ic("document-properties"), i18n("Propriedades..."));
    aProps->setEnabled(!multi);
    connect(aProps, &QAction::triggered, this, [this]() { propertiesCurrent(); });

    auto *winMenu = menu.addMenu(ic("go-top"), i18n("Janela"));
    auto winAct = [this, sel](kwin::WinAction a) {
        QList<int> pids;
        for (const ProcInfo &p : sel) pids.append(p.pid);
        QString err;
        if (!kwin::runActionForPids(pids, a, &err))
            KMessageBox::error(this, err);
    };
    connect(winMenu->addAction(i18n("Trazer para frente")), &QAction::triggered,
            this, [winAct]() { winAct(kwin::WinAction::Activate); });
    connect(winMenu->addAction(i18n("Minimizar")), &QAction::triggered,
            this, [winAct]() { winAct(kwin::WinAction::Minimize); });
    connect(winMenu->addAction(i18n("Restaurar")), &QAction::triggered,
            this, [winAct]() { winAct(kwin::WinAction::Unminimize); });
    connect(winMenu->addAction(i18n("Fechar janela")), &QAction::triggered,
            this, [winAct]() { winAct(kwin::WinAction::Close); });

    menu.addSeparator();
    connect(menu.addAction(ic("window-close"), i18n("Fechar (SIGTERM)")), &QAction::triggered,
            this, [this]() { signalCurrent(SIGTERM); });
    connect(menu.addAction(ic("process-stop"), i18n("Forçar encerramento (SIGKILL)")), &QAction::triggered,
            this, [this]() { signalCurrent(SIGKILL); });
    auto *aKillTree = menu.addAction(ic("edit-delete"), i18n("Matar árvore inteira"));
    aKillTree->setEnabled(!multi);
    connect(aKillTree, &QAction::triggered, this, [this]() { killTreeCurrent(); });

    bool allPaused = true;
    for (const ProcInfo &p : sel)
        if (p.state != 'T' && p.state != 't') { allPaused = false; break; }
    connect(menu.addAction(allPaused ? ic("media-playback-start") : ic("media-playback-pause"),
                           allPaused ? i18n("Retomar (CONT)") : i18n("Suspender (STOP)")),
            &QAction::triggered, this, [this, allPaused]() { signalCurrent(allPaused ? SIGCONT : SIGSTOP); });
    {
        bool anyBlocked = false;
        for (const ProcInfo &p : sel)
            if (QFile::exists(QStringLiteral("/run/procforge/%1.netblock").arg(p.pid))) { anyBlocked = true; break; }
        connect(menu.addAction(anyBlocked ? ic("network-connect") : ic("network-disconnect"),
                               anyBlocked ? i18n("Restabelecer rede") : i18n("Cortar rede (sem internet)")),
                &QAction::triggered, this, [this, anyBlocked]() { netBlockCurrent(!anyBlocked); });
    }

    menu.addSeparator();
    // ---- Desempenho e recursos ----
    auto *perfMenu = menu.addMenu(ic("configure"), i18n("Desempenho e recursos"));
    auto *prioMenu = perfMenu->addMenu(i18n("Prioridade"));
    struct { QString label; int nice; } prios[] = {
        {i18n("Alta (nice -10)"), -10}, {i18n("Acima do normal (nice -5)"), -5},
        {i18n("Normal (nice 0)"), 0}, {i18n("Abaixo do normal (nice 5)"), 5},
        {i18n("Ociosa (nice 19)"), 19},
    };
    for (auto &pr : prios) {
        auto *a = prioMenu->addAction(pr.label);
        a->setCheckable(true);
        a->setChecked(pi.nice == pr.nice);
        const int n = pr.nice;
        connect(a, &QAction::triggered, this, [this, n]() { setNiceCurrent(n); });
    }
    prioMenu->addSeparator();
    connect(prioMenu->addAction(i18n("Personalizada...")), &QAction::triggered,
            this, [this]() { reniceCurrent(); });
    connect(perfMenu->addAction(i18n("Afinidade de CPU...")), &QAction::triggered,
            this, [this]() { affinityCurrent(); });
    connect(perfMenu->addAction(i18n("Limitar recursos (cgroup)...")), &QAction::triggered,
            this, [this]() { cgroupLimitCurrent(); });
    connect(perfMenu->addAction(i18n("Remover limites (cgroup)")), &QAction::triggered,
            this, [this]() { cgroupReleaseCurrent(); });
    perfMenu->addSeparator();
    connect(perfMenu->addAction(i18n("Escalonamento avançado...")), &QAction::triggered,
            this, [this]() { schedCurrent(); });
    connect(perfMenu->addAction(i18n("Limites (prlimit)...")), &QAction::triggered,
            this, [this]() { prlimitCurrent(); });

    // ---- Ferramentas avançadas ----
    auto *advMenu = menu.addMenu(ic("applications-development"), i18n("Ferramentas avançadas"));
    connect(advMenu->addAction(i18n("Scanner de memória...")), &QAction::triggered,
            this, [this]() {
                ProcInfo cur;
                if (currentInfo(cur)) scannerProc(cur);
            });
    connect(advMenu->addAction(i18n("Threads (suspender/retomar)...")), &QAction::triggered,
            this, [this]() { threadsCurrent(); });
    auto *sigMenu = advMenu->addMenu(i18n("Enviar sinal"));
    struct { QString label; int sig; } sigs[] = {
        {QStringLiteral("SIGTERM (15)"), SIGTERM},
        {QStringLiteral("SIGKILL (9)"),  SIGKILL},
        {QStringLiteral("SIGINT (2)"),   SIGINT},
        {QStringLiteral("SIGHUP (1)"),   SIGHUP},
        {QStringLiteral("SIGSTOP (19)"), SIGSTOP},
        {QStringLiteral("SIGCONT (18)"), SIGCONT},
        {QStringLiteral("SIGUSR1 (10)"), SIGUSR1},
        {QStringLiteral("SIGUSR2 (12)"), SIGUSR2},
    };
    for (auto &s : sigs) {
        int sig = s.sig;
        connect(sigMenu->addAction(s.label), &QAction::triggered,
                this, [this, sig]() { signalCurrent(sig); });
    }
    advMenu->addSeparator();
    connect(advMenu->addAction(i18n("Injetar biblioteca (.so)...")), &QAction::triggered,
            this, [this]() { injectCurrent(); });
    connect(advMenu->addAction(i18n("Namespaces / containers...")), &QAction::triggered,
            this, [this]() { namespacesCurrent(); });
    connect(advMenu->addAction(i18n("Rastrear com eBPF...")), &QAction::triggered,
            this, [this]() { ebpfCurrent(); });

    menu.addSeparator();
    auto *aParent = menu.addAction(i18n("Ir para o processo pai"));
    aParent->setEnabled(pi.ppid > 0 && m_model->indexForPid(pi.ppid).isValid());
    connect(aParent, &QAction::triggered, this, [this]() { goToParentCurrent(); });
    connect(menu.addAction(ic("document-open-folder"), i18n("Abrir local do arquivo")), &QAction::triggered,
            this, [this]() { openLocationCurrent(); });
    connect(menu.addAction(ic("edit-find"), i18n("Procurar handles deste executável...")), &QAction::triggered,
            this, [this, name = pi.name]() {
                auto *dlg = new FindHandlesDialog(this);
                connect(dlg, &FindHandlesDialog::goToProcess, this, &MainWindow::goToProcess);
                dlg->show();
                dlg->setTerm(name);
            });
    auto *copyMenu = menu.addMenu(ic("edit-copy"), i18n("Copiar"));
    connect(copyMenu->addAction(i18n("PID")), &QAction::triggered, this, [this]() { copyPidCurrent(); });
    connect(copyMenu->addAction(i18n("Nome")), &QAction::triggered, this, [this]() { copyTextCurrent(0); });
    connect(copyMenu->addAction(i18n("Linha de comando")), &QAction::triggered, this, [this]() { copyTextCurrent(1); });
    connect(copyMenu->addAction(i18n("Caminho do executável")), &QAction::triggered, this, [this]() { copyTextCurrent(2); });
    connect(copyMenu->addAction(i18n("Linha inteira (Ctrl+C)")), &QAction::triggered, this, [this]() { copyTextCurrent(3); });

    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

bool MainWindow::confirmSignal(const ProcInfo &pi, int sig)
{
    if (sig != SIGTERM && sig != SIGKILL && sig != SIGINT && sig != SIGHUP)
        return true;
    QString extra;
    if (pi.ppid == 0 || pi.pid == 1 || pi.kernel)
        extra = QStringLiteral("\n\n") + i18n("ATENÇÃO: é um processo do sistema; encerrá-lo pode travar ou reiniciar a máquina.");
    const QString text = sig == SIGKILL
        ? i18n("Matar %1 (PID %2) com SIGKILL? O processo não terá chance de salvar nada.", pi.name, QString::number(pi.pid))
        : i18n("Terminar %1 (PID %2)?", pi.name, QString::number(pi.pid));
    // Processos do sistema sempre perguntam; os demais respeitam "não perguntar de novo".
    return KMessageBox::warningContinueCancel(
               this, text + extra, i18n("Terminar processo"),
               KGuiItem(sig == SIGKILL ? i18n("Matar") : i18n("Terminar"), QStringLiteral("process-stop")),
               KStandardGuiItem::cancel(),
               extra.isEmpty() ? QStringLiteral("confirm-signal") : QString()) == KMessageBox::Continue;
}

void MainWindow::signalCurrent(int sig)
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    if (sel.size() > 1) {
        const QString lbl = i18n("%1 processos", sel.size());
        if (sig == SIGTERM || sig == SIGKILL) {
            closeTargets(lbl, sel, sig == SIGKILL);
            return;
        }
        if (sig == SIGSTOP || sig == SIGCONT) {
            pauseToggleTargets(lbl, sel, sig == SIGSTOP);
            return;
        }
        auto rescan = [this]() { QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection); };
        for (const ProcInfo &p : sel)
            actions::sendSignal(p.pid, p.starttime, sig);
        rescan();
        return;
    }
    const ProcInfo pi = sel.first();
    if (!confirmSignal(pi, sig))
        return;
    auto rescan = [this]() { QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection); };
    actions::Result r = actions::sendSignal(pi.pid, pi.starttime, sig);
    if (r.ok) { rescan(); return; }
    if (!r.needsPrivilege()) { KMessageBox::error(this, r.error); rescan(); return; }
    // uid alheio -> helper + polkit, SEM travar a GUI (assíncrono).
    helper::sendSignalAsync(pi.pid, pi.starttime, sig, this, [this, rescan](actions::Result hr) {
        if (!hr.ok) KMessageBox::error(this, hr.error);
        rescan();
    });
}

void MainWindow::killTreeCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    const auto btn = KMessageBox::warningContinueCancel(
        this,
        i18n("Matar %1 (PID %2) e TODA a sua descendência com SIGKILL?",
             pi.name, pi.pid),
        i18n("Matar árvore"),
        KGuiItem(i18n("Matar árvore"), QStringLiteral("process-stop")),
        KStandardGuiItem::cancel());
    if (btn != KMessageBox::Continue)
        return;
    auto rescan = [this]() { QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection); };

    // Processo de outro usuário/root: a via direta falharia sem privilégio.
    // Manda a árvore inteira para o helper (um só diálogo do polkit).
    if (pi.uid != static_cast<uint>(::getuid())) {
        const QString name = pi.name;
        helper::killTreeAsync(pi.pid, pi.starttime, this,
                              [this, name, rescan](const QString &out, const QString &err) {
            if (!err.isEmpty()) KMessageBox::error(this, err);
            else statusBar()->showMessage(i18n("%1: %2 processo(s) da árvore encerrado(s).", name, out), 4000);
            rescan();
        });
        return;
    }

    const actions::Result r = actions::killTree(pi.pid);
    if (!r.ok)
        KMessageBox::error(this, r.error);
    else if (!r.detail.isEmpty())
        statusBar()->showMessage(r.detail, 4000);
    rescan();
}

void MainWindow::reniceCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    bool okNice = false;
    int cur = actions::getNice(pi.pid, &okNice);
    bool ok = false;
    int nice = QInputDialog::getInt(
        this, i18n("Prioridade de %1 (PID %2)", pi.name, pi.pid),
        i18n("nice (-20 = mais prioritário, 19 = menos):"),
        okNice ? cur : 0, -20, 19, 1, &ok);
    if (!ok)
        return;
    actions::Result r = actions::renice(pi.pid, nice);
    if (r.ok) return;
    if (!r.needsPrivilege()) { KMessageBox::error(this, r.error); return; }
    helper::reniceAsync(pi.pid, pi.starttime, nice, this, [this](actions::Result hr) {
        if (!hr.ok) KMessageBox::error(this, hr.error);
    });
}

void MainWindow::affinityCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;

    const QList<int> all = actions::onlineCpus();
    const QList<int> set = actions::getAffinity(pi.pid);

    QDialog dlg(this);
    dlg.setWindowTitle(i18n("Afinidade de CPU — %1 (PID %2)", pi.name, pi.pid));
    auto *lay = new QVBoxLayout(&dlg);
    auto *box = new QGroupBox(i18n("CPUs permitidas"), &dlg);
    auto *grid = new QGridLayout(box);
    QList<QCheckBox*> checks;
    int cols = 4;
    for (int i = 0; i < all.size(); ++i) {
        auto *cb = new QCheckBox(i18n("CPU %1", all.at(i)), box);
        cb->setChecked(set.contains(all.at(i)));
        grid->addWidget(cb, i / cols, i % cols);
        checks.append(cb);
    }
    lay->addWidget(box);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);

    if (dlg.exec() != QDialog::Accepted)
        return;
    QList<int> chosen;
    for (int i = 0; i < checks.size(); ++i)
        if (checks.at(i)->isChecked())
            chosen.append(all.at(i));
    actions::Result r = actions::setAffinity(pi.pid, chosen);
    if (r.ok) return;
    if (!r.needsPrivilege()) { KMessageBox::error(this, r.error); return; }
    helper::setAffinityAsync(pi.pid, pi.starttime, chosen, this, [this](actions::Result hr) {
        if (!hr.ok) KMessageBox::error(this, hr.error);
    });
}

void MainWindow::setNiceCurrent(int nice)
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    const QString lbl = sel.size() == 1 ? sel.first().name : i18n("%1 processos", sel.size());
    setPriorityTargets(lbl, sel, nice);
}

void MainWindow::goToParentCurrent()
{
    ProcInfo pi;
    if (currentInfo(pi) && pi.ppid > 0)
        goToProcess(pi.ppid);
}

static QString exePathOf(const ProcInfo &pi)
{
    const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pi.pid));
    if (!exe.isEmpty())
        return exe.endsWith(QLatin1String(" (deleted)")) ? exe.chopped(10) : exe;
    // Sem permissão (processo de outro usuário): usa o 1º argumento se for absoluto.
    const QString first = pi.cmdline.section(QLatin1Char(' '), 0, 0);
    return first.startsWith(QLatin1Char('/')) ? first : QString();
}

void MainWindow::openLocationProc(const ProcInfo &pi)
{
    const QString exe = !pi.exePath.isEmpty() ? pi.exePath : exePathOf(pi);
    if (exe.isEmpty()) {
        KMessageBox::information(this, i18n("Não consegui descobrir o executável de %1 (kernel thread ou sem permissão).", pi.name));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(exe).absolutePath()));
}

void MainWindow::openLocationCurrent()
{
    ProcInfo pi;
    if (currentInfo(pi))
        openLocationProc(pi);
}

void MainWindow::copyTextCurrent(int what)
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    QString text;
    switch (what) {
    case 0: text = pi.name; break;
    case 1: text = pi.cmdline; break;
    case 2: text = exePathOf(pi); break;
    default: {
        QStringList cells;
        for (int c = 0; c < ProcessModel::ColumnCount; ++c)
            if (!m_tree->header()->isSectionHidden(c))
                cells << m_model->cellText(pi, c);
        text = cells.join(QLatin1Char('\t'));
    }
    }
    QApplication::clipboard()->setText(text);
}

void MainWindow::showHeaderMenu(const QPoint &pos)
{
    QMenu menu(this);
    menu.addSection(i18n("Colunas"));
    for (int c = 0; c < ProcessModel::ColumnCount; ++c) {
        auto *a = menu.addAction(m_model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString());
        a->setCheckable(true);
        a->setChecked(!m_tree->header()->isSectionHidden(c));
        a->setEnabled(c != ProcessModel::ColName);   // a árvore precisa do Nome
        connect(a, &QAction::toggled, this, [this, c](bool on) {
            m_tree->header()->setSectionHidden(c, !on);
            if (on && m_tree->columnWidth(c) < 30) m_tree->setColumnWidth(c, 90);
        });
    }
    menu.addSeparator();
    connect(menu.addAction(i18n("Restaurar colunas padrão")), &QAction::triggered, this, [this]() {
        for (int c = 0; c < ProcessModel::ColumnCount; ++c)
            m_tree->header()->setSectionHidden(c, c >= ProcessModel::kDefaultColumns);
        for (int c = 0; c < ProcessModel::ColumnCount; ++c)
            m_tree->header()->moveSection(m_tree->header()->visualIndex(c), c);
    });
    menu.exec(m_tree->header()->mapToGlobal(pos));
}

void MainWindow::saveProcessList()
{
    const QString path = QFileDialog::getSaveFileName(
        this, i18n("Salvar lista de processos"),
        QDir::homePath() + QStringLiteral("/procforge-%1.txt")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))),
        i18n("Texto (*.txt);;CSV (*.csv)"));
    if (path.isEmpty())
        return;
    const bool csv = path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive);
    QList<int> cols;
    for (int v = 0; v < m_tree->header()->count(); ++v) {
        const int c = m_tree->header()->logicalIndex(v);
        if (!m_tree->header()->isSectionHidden(c)) cols << c;
    }
    auto csvCell = [](QString t) {
        if (t.contains(QLatin1Char(',')) || t.contains(QLatin1Char('"')) || t.contains(QLatin1Char('\n')))
            t = QLatin1Char('"') + t.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
        return t;
    };
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        KMessageBox::error(this, i18n("Não consegui gravar %1: %2", path, f.errorString()));
        return;
    }
    QTextStream out(&f);
    QStringList head;
    for (int c : cols) head << m_model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
    out << (csv ? head.join(QLatin1Char(',')) : head.join(QLatin1Char('\t'))) << '\n';
    int rows = 0;
    // Percorre o proxy (ordem e filtro da tela), indentando pela profundidade.
    std::function<void(const QModelIndex &, int)> walk = [&](const QModelIndex &parent, int depth) {
        for (int r = 0; r < m_proxy->rowCount(parent); ++r) {
            const QModelIndex idx = m_proxy->index(r, 0, parent);
            const ProcInfo pi = m_model->infoForIndex(m_proxy->mapToSource(idx));
            QStringList cells;
            for (int c : cols) {
                QString t = m_model->cellText(pi, c);
                if (c == ProcessModel::ColName && !csv) t = QString(depth * 2, QLatin1Char(' ')) + t;
                cells << (csv ? csvCell(t) : t);
            }
            out << (csv ? cells.join(QLatin1Char(',')) : cells.join(QLatin1Char('\t'))) << '\n';
            ++rows;
            walk(idx, depth + 1);
        }
    };
    walk(QModelIndex(), 0);
    out.flush();
    if (!f.commit()) {
        KMessageBox::error(this, i18n("Não consegui gravar %1: %2", path, f.errorString()));
        return;
    }
    statusBar()->showMessage(i18n("%1 processos salvos em %2.", rows, path), 5000);
}

void MainWindow::copyPidCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    QApplication::clipboard()->setText(QString::number(pi.pid));
}

void MainWindow::propertiesProc(const ProcInfo &pi)
{
    if (pi.pid <= 0)
        return;
    (new ProcessProperties(pi.pid, pi.starttime, pi.name))->show();  // WA_DeleteOnClose
}

void MainWindow::scannerProc(const ProcInfo &pi)
{
    if (pi.pid <= 0)
        return;
    auto *w = new ScannerWindow(pi.pid, pi.starttime, pi.name);
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->show();
}

void MainWindow::propertiesCurrent()
{
    ProcInfo pi;
    if (currentInfo(pi))
        propertiesProc(pi);
}

void MainWindow::closeTargets(const QString &label, const QList<ProcInfo> &targets, bool forceKill)
{
    if (targets.isEmpty())
        return;
    bool hasSystem = false;
    for (const ProcInfo &p : targets)
        if (p.ppid == 0 || p.pid == 1 || p.kernel) hasSystem = true;

    QString text;
    if (targets.size() == 1) {
        const ProcInfo &pi = targets.first();
        text = forceKill
            ? i18n("Encerrar à força %1 (PID %2) com SIGKILL? O processo não terá chance de salvar nada.", label, pi.pid)
            : i18n("Fechar %1 (PID %2)?", label, pi.pid);
    } else {
        text = forceKill
            ? i18n("Encerrar à força todos os %1 processos de %2 (SIGKILL)? Dados não salvos serão perdidos.", targets.size(), label)
            : i18n("Fechar %1 (%2 processos)?", label, targets.size());
    }
    if (hasSystem)
        text += QStringLiteral("\n\n") + i18n("ATENÇÃO: inclui processo do sistema; encerrá-lo pode travar ou reiniciar a máquina.");

    const auto btn = KMessageBox::warningContinueCancel(
        this, text,
        forceKill ? i18n("Forçar encerramento") : i18n("Fechar aplicativo"),
        KGuiItem(forceKill ? i18n("Forçar encerramento") : i18n("Fechar"), QStringLiteral("process-stop")),
        KStandardGuiItem::cancel(),
        hasSystem ? QString() : QStringLiteral("confirm-signal"));
    if (btn != KMessageBox::Continue)
        return;

    auto rescan = [this]() { QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection); };

    // No fechamento gentil (SIGTERM) de um app multiprocesso, manda só para as raízes do grupo
    // para que o app principal encerre seus filhos ordenadamente. No SIGKILL, encerra todos.
    QList<ProcInfo> list = targets;
    if (!forceKill && targets.size() > 1) {
        QSet<int> pids;
        for (const ProcInfo &p : targets) pids.insert(p.pid);
        QList<ProcInfo> roots;
        for (const ProcInfo &p : targets)
            if (!pids.contains(p.ppid)) roots.append(p);
        if (!roots.isEmpty())
            list = roots;
    }

    const int sig = forceKill ? SIGKILL : SIGTERM;
    int sent = 0;
    QString lastErr;
    QList<ProcInfo> needPriv;
    for (const ProcInfo &p : list) {
        actions::Result r = actions::sendSignal(p.pid, p.starttime, sig);
        if (r.ok) ++sent;
        else if (r.needsPrivilege()) needPriv.append(p);
        else lastErr = r.error;
    }

    if (!needPriv.isEmpty()) {
        const ProcInfo &p = needPriv.first();
        if (forceKill && targets.size() > 1) {
            helper::killTreeAsync(p.pid, p.starttime, this, [this, label, rescan](const QString &out, const QString &err) {
                if (!err.isEmpty()) KMessageBox::error(this, err);
                else statusBar()->showMessage(i18n("%1: %2 processo(s) encerrado(s).", label, out), 4000);
                rescan();
            });
        } else {
            helper::sendSignalAsync(p.pid, p.starttime, sig, this, [this, rescan](actions::Result hr) {
                if (!hr.ok) KMessageBox::error(this, hr.error);
                rescan();
            });
        }
        return;
    }

    if (sent == 0 && !lastErr.isEmpty())
        KMessageBox::error(this, lastErr);
    else if (sent > 0)
        statusBar()->showMessage(forceKill
            ? i18n("%1 encerrado à força (%2 processo(s)).", label, sent)
            : i18n("Sinal de fechamento enviado para %1.", label), 4000);
    rescan();
}

void MainWindow::pauseToggleTargets(const QString &label, const QList<ProcInfo> &targets, bool pause)
{
    if (targets.isEmpty())
        return;
    const int sig = pause ? SIGSTOP : SIGCONT;
    int okCount = 0;
    QString lastErr;
    QList<ProcInfo> needPriv;
    for (const ProcInfo &p : targets) {
        actions::Result r = actions::sendSignal(p.pid, p.starttime, sig);
        if (r.ok) ++okCount;
        else if (r.needsPrivilege()) needPriv.append(p);
        else lastErr = r.error;
    }
    auto rescan = [this]() { QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection); };
    if (!needPriv.isEmpty()) {
        const ProcInfo &p = needPriv.first();
        helper::sendSignalAsync(p.pid, p.starttime, sig, this, [this, label, pause, rescan](actions::Result hr) {
            if (!hr.ok) KMessageBox::error(this, hr.error);
            else statusBar()->showMessage(pause ? i18n("%1 pausado.", label) : i18n("%1 retomado.", label), 4000);
            rescan();
        });
        return;
    }
    if (okCount == 0 && !lastErr.isEmpty())
        KMessageBox::error(this, lastErr);
    else
        statusBar()->showMessage(pause
            ? i18n("%1 pausado (%2 processo(s)).", label, okCount)
            : i18n("%1 retomado (%2 processo(s)).", label, okCount), 4000);
    rescan();
}

void MainWindow::setPriorityTargets(const QString &label, const QList<ProcInfo> &targets, int nice)
{
    if (targets.isEmpty())
        return;
    int okCount = 0;
    QString lastErr;
    QList<ProcInfo> needPriv;
    for (const ProcInfo &p : targets) {
        actions::Result r = actions::renice(p.pid, nice);
        if (r.ok) ++okCount;
        else if (r.needsPrivilege()) needPriv.append(p);
        else lastErr = r.error;
    }
    if (!needPriv.isEmpty()) {
        const ProcInfo &p = needPriv.first();
        helper::reniceAsync(p.pid, p.starttime, nice, this, [this, label, nice](actions::Result hr) {
            if (!hr.ok) KMessageBox::error(this, hr.error);
            else statusBar()->showMessage(i18n("Prioridade de %1: nice %2.", label, nice), 3000);
        });
        return;
    }
    if (okCount == 0 && !lastErr.isEmpty())
        KMessageBox::error(this, lastErr);
    else
        statusBar()->showMessage(i18n("Prioridade de %1: nice %2.", label, nice), 3000);
}

void MainWindow::injectCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    const QString so = QFileDialog::getOpenFileName(
        this, i18n("Escolher biblioteca para injetar"), QString(),
        i18n("Bibliotecas compartilhadas (*.so *.so.*)"));
    if (so.isEmpty())
        return;
    const auto btn = KMessageBox::warningContinueCancel(
        this,
        i18n("Injetar '%1' em %2 (PID %3) forçando dlopen via ptrace?\n\n"
             "Isto EXECUTA CÓDIGO dentro do processo alvo e pode travá-lo se a "
             "biblioteca for incompatível. Use só em processos que você controla.",
             so, pi.name, pi.pid),
        i18n("Injetar biblioteca"),
        KGuiItem(i18n("Injetar"), QStringLiteral("dialog-warning")),
        KStandardGuiItem::cancel());
    if (btn != KMessageBox::Continue)
        return;

    // Mesmo uid -> direto (ptrace_scope=0); uid alheio -> helper (polkit).
    if (static_cast<uint>(::getuid()) == pi.uid) {
        const inject::Result r = inject::injectLibrary(pi.pid, so);
        if (r.ok)
            KMessageBox::information(this, i18n("Biblioteca injetada (handle 0x%1).",
                                                QString::number(r.retval, 16)));
        else
            KMessageBox::error(this, r.error);
    } else {
        helper::injectLibraryAsync(pi.pid, pi.starttime, so, this, [this](actions::Result r) {
            if (r.ok) KMessageBox::information(this, i18n("Biblioteca injetada via helper."));
            else KMessageBox::error(this, r.error);
        });
    }
}

namespace {

// Lê limites de cgroup já ativos (se o processo estiver num leaf procforge) para pré-preencher o diálogo.
struct ActiveCgroupLimits {
    bool hasLeaf = false;
    bool hasAnyLimit = false;
    int  cpuPercent = 0;
    int  memMb = 0;
    int  pidsMax = 0;
    int  ioMbSec = 0;
};

ActiveCgroupLimits readActiveCgroupLimits(const QList<ProcInfo> &targets)
{
    ActiveCgroupLimits cur;
    QString leaf;
    for (const ProcInfo &p : targets) {
        QFile f(QStringLiteral("/run/procforge/%1").arg(p.pid));
        if (f.open(QIODevice::ReadOnly)) {
            const QString cand = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n')).value(0).trimmed();
            if (!cand.isEmpty() && QFile::exists(cand + QStringLiteral("/cgroup.procs"))) {
                leaf = cand;
                break;
            }
        }
    }
    if (leaf.isEmpty())
        return cur;
    cur.hasLeaf = true;

    auto readStr = [](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
    };
    const QString cpuRaw = readStr(leaf + QStringLiteral("/cpu.max"));
    if (!cpuRaw.isEmpty()) {
        const QStringList parts = cpuRaw.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts.at(0) != QLatin1String("max")) {
            const qint64 quota = parts.at(0).toLongLong();
            const qint64 period = parts.at(1).toLongLong();
            if (quota > 0 && period > 0) {
                cur.cpuPercent = int((quota * 100 + period / 2) / period);
                cur.hasAnyLimit = true;
            }
        }
    }
    const QString memRaw = readStr(leaf + QStringLiteral("/memory.max"));
    if (!memRaw.isEmpty() && memRaw != QLatin1String("max")) {
        const quint64 bytes = memRaw.toULongLong();
        if (bytes > 0) {
            cur.memMb = int(qMin<quint64>(1024ull * 1024ull, bytes / (1024ull * 1024ull)));
            cur.hasAnyLimit = true;
        }
    }
    const QString pidsRaw = readStr(leaf + QStringLiteral("/pids.max"));
    if (!pidsRaw.isEmpty() && pidsRaw != QLatin1String("max")) {
        const int v = pidsRaw.toInt();
        if (v > 0) {
            cur.pidsMax = v;
            cur.hasAnyLimit = true;
        }
    }
    const QString ioRaw = readStr(leaf + QStringLiteral("/io.max"));
    for (const QString &line : ioRaw.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        for (const QString &tok : line.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
            if (tok.startsWith(QLatin1String("rbps=")) || tok.startsWith(QLatin1String("wbps="))) {
                const QString val = tok.mid(5);
                if (val != QLatin1String("max")) {
                    const quint64 bps = val.toULongLong();
                    if (bps > 0) {
                        cur.ioMbSec = int(qMax<quint64>(1, bps / 1000000ull));
                        cur.hasAnyLimit = true;
                    }
                }
            }
        }
    }
    return cur;
}

} // namespace

void MainWindow::cgroupLimitCurrent()
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    const QString lbl = sel.size() == 1 ? sel.first().name : i18n("%1 processos", sel.size());
    cgroupLimitTargets(lbl, sel);
}

void MainWindow::cgroupLimitTargets(const QString &label, const QList<ProcInfo> &targets)
{
    if (targets.isEmpty())
        return;

    const ActiveCgroupLimits active = readActiveCgroupLimits(targets);

    QDialog dlg(this);
    dlg.setWindowTitle(targets.size() == 1
        ? i18n("Limitar recursos — %1 (PID %2)", label, QString::number(targets.first().pid))
        : i18n("Limitar recursos — %1 (%2 processos)", label, targets.size()));
    auto *outer = new QVBoxLayout(&dlg);

    if (active.hasAnyLimit) {
        auto *info = new QLabel(i18n("<b>Limites ativos detectados</b> — os campos abaixo mostram a configuração atual."), &dlg);
        info->setWordWrap(true);
        outer->addWidget(info);
    }

    // Presets opcionais de 1 clique (apenas preenchem os campos abaixo; nenhum campo técnico é removido).
    auto *presetsRow = new QHBoxLayout;
    presetsRow->addWidget(new QLabel(i18n("Atalhos:"), &dlg));
    auto *bCpu25 = new QPushButton(i18n("25% CPU"), &dlg);
    auto *bCpu50 = new QPushButton(i18n("50% CPU"), &dlg);
    auto *bRam2  = new QPushButton(i18n("RAM 2 GiB"), &dlg);
    auto *bRam4  = new QPushButton(i18n("RAM 4 GiB"), &dlg);
    auto *bClear = new QPushButton(i18n("Zerar"), &dlg);
    for (QPushButton *b : {bCpu25, bCpu50, bRam2, bRam4, bClear}) {
        b->setAutoDefault(false);
        presetsRow->addWidget(b);
    }
    presetsRow->addStretch();
    outer->addLayout(presetsRow);

    auto *form = new QFormLayout;
    const int ncpu = int(actions::onlineCpus().size());
    auto *cpu = new QSpinBox(&dlg);
    cpu->setRange(0, ncpu * 100);
    cpu->setValue(active.hasAnyLimit ? active.cpuPercent : 50);
    cpu->setSuffix(i18n(" % de um núcleo (0 = sem limite)"));
    form->addRow(i18n("CPU:"), cpu);

    auto *mem = new QSpinBox(&dlg);
    mem->setRange(0, 1024 * 1024);
    mem->setValue(active.hasAnyLimit ? active.memMb : 0);
    mem->setSuffix(i18n(" MB (0 = sem limite)"));
    form->addRow(i18n("Memória máx.:"), mem);

    auto *pids = new QSpinBox(&dlg);
    pids->setRange(0, 100000);
    pids->setValue(active.hasAnyLimit ? active.pidsMax : 0);
    pids->setSpecialValueText(i18n("sem limite"));
    form->addRow(i18n("Máx. de PIDs:"), pids);

    auto *io = new QSpinBox(&dlg);
    io->setRange(0, 100000);
    io->setValue(active.hasAnyLimit ? active.ioMbSec : 0);
    io->setSuffix(i18n(" MB/s (0 = sem limite)"));
    form->addRow(i18n("Máx. I/O de disco:"), io);
    outer->addLayout(form);

    connect(bCpu25, &QPushButton::clicked, &dlg, [cpu]() { cpu->setValue(25); });
    connect(bCpu50, &QPushButton::clicked, &dlg, [cpu]() { cpu->setValue(50); });
    connect(bRam2,  &QPushButton::clicked, &dlg, [mem]() { mem->setValue(2048); });
    connect(bRam4,  &QPushButton::clicked, &dlg, [mem]() { mem->setValue(4096); });
    connect(bClear, &QPushButton::clicked, &dlg, [cpu, mem, pids, io]() {
        cpu->setValue(0); mem->setValue(0); pids->setValue(0); io->setValue(0);
    });

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    bool releaseRequested = false;
    if (active.hasLeaf) {
        auto *bRel = bb->addButton(i18n("Remover limites"), QDialogButtonBox::DestructiveRole);
        connect(bRel, &QPushButton::clicked, &dlg, [&]() { releaseRequested = true; dlg.reject(); });
    }
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    outer->addWidget(bb);

    const int res = dlg.exec();
    if (releaseRequested) {
        cgroupReleaseTargets(label, targets);
        return;
    }
    if (res != QDialog::Accepted)
        return;

    const quint64 memBytes = quint64(mem->value()) * 1024ull * 1024ull;
    const quint64 ioBps    = quint64(io->value()) * 1000000ull;
    QList<int> pidList;
    QList<quint64> stList;
    for (const ProcInfo &p : targets) {
        pidList.append(p.pid);
        stList.append(p.starttime);
    }
    helper::cgroupThrottlePidsAsync(pidList, stList, cpu->value(), memBytes,
                                    quint64(pids->value()), ioBps, this,
                                    [this, label, n = pidList.size()](actions::Result r) {
        if (!r.ok) KMessageBox::error(this, r.error);
        else statusBar()->showMessage(
            n == 1 ? i18n("Limites aplicados a %1 via cgroup.", label)
                   : i18n("Limites aplicados a %1 (%2 processos) via cgroup.", label, n), 4000);
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
}

void MainWindow::cgroupReleaseCurrent()
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    const QString lbl = sel.size() == 1 ? sel.first().name : i18n("%1 processos", sel.size());
    cgroupReleaseTargets(lbl, sel);
}

void MainWindow::cgroupReleaseTargets(const QString &label, const QList<ProcInfo> &targets)
{
    if (targets.isEmpty())
        return;
    QList<int> pidList;
    QList<quint64> stList;
    for (const ProcInfo &p : targets) {
        pidList.append(p.pid);
        stList.append(p.starttime);
    }
    helper::cgroupReleasePidsAsync(pidList, stList, this, [this, label](actions::Result r) {
        if (!r.ok) KMessageBox::error(this, r.error);
        else statusBar()->showMessage(i18n("Limites removidos de %1.", label), 4000);
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
}

void MainWindow::netBlockCurrent(bool block)
{
    const QList<ProcInfo> sel = selectedInfos();
    if (sel.isEmpty())
        return;
    const QString lbl = sel.size() == 1 ? sel.first().name : i18n("%1 processos", sel.size());
    netBlockTargets(lbl, sel, block);
}

void MainWindow::netBlockTargets(const QString &label, const QList<ProcInfo> &targets, bool block)
{
    if (targets.isEmpty())
        return;
    QList<int> pidList;
    QList<quint64> stList;
    for (const ProcInfo &p : targets) {
        pidList.append(p.pid);
        stList.append(p.starttime);
    }
    helper::netBlockPidsAsync(pidList, stList, block, this, [this, label, block, n = pidList.size()](actions::Result r) {
        if (!r.ok) { KMessageBox::error(this, r.error); return; }
        statusBar()->showMessage(block
            ? (n == 1 ? i18n("Rede cortada para %1.", label)
                      : i18n("Rede cortada para %1 (%2 processos).", label, n))
            : i18n("Rede restabelecida para %1.", label), 4000);
        QMetaObject::invokeMethod(m_collector, "scanOnce", Qt::QueuedConnection);
    });
}

void MainWindow::schedCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;

    QDialog dlg(this);
    dlg.setWindowTitle(i18n("Escalonamento — %1 (PID %2)", pi.name, pi.pid));
    auto *form = new QFormLayout(&dlg);

    auto *pol = new QComboBox(&dlg);
    pol->addItem(i18n("Normal (OTHER)"), SCHED_OTHER);
    pol->addItem(i18n("Batch"),          SCHED_BATCH);
    pol->addItem(i18n("Ocioso (IDLE)"),  SCHED_IDLE);
    pol->addItem(i18n("Tempo real FIFO"), SCHED_FIFO);
    pol->addItem(i18n("Tempo real RR"),   SCHED_RR);
    int curRt = 0;
    const int curPol = actions::getScheduler(pi.pid, &curRt);
    if (int i = pol->findData(curPol); i >= 0) pol->setCurrentIndex(i);
    form->addRow(i18n("Política:"), pol);

    auto *rt = new QSpinBox(&dlg);
    rt->setRange(1, 99);
    rt->setValue(curRt > 0 ? curRt : 1);
    form->addRow(i18n("Prioridade RT (FIFO/RR):"), rt);

    auto *io = new QComboBox(&dlg);
    io->addItem(i18n("I/O: Nenhuma"),     0);
    io->addItem(i18n("I/O: Tempo real"),  1);
    io->addItem(i18n("I/O: Melhor esforço"), 2);
    io->addItem(i18n("I/O: Ocioso"),      3);
    int curIoClass = 0;
    actions::getIoPrio(pi.pid, &curIoClass);
    if (int i = io->findData(curIoClass); i >= 0) io->setCurrentIndex(i);
    form->addRow(i18n("Classe de I/O:"), io);

    auto *ioPrio = new QSpinBox(&dlg);
    ioPrio->setRange(0, 7);
    form->addRow(i18n("Prioridade de I/O (0-7):"), ioPrio);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const int policy = pol->currentData().toInt();
    const int rtVal = rt->value();
    const int ioClass = io->currentData().toInt();
    const int ioVal = ioPrio->value();
    const int pid = pi.pid;
    const quint64 st = pi.starttime;
    const QString name = pi.name;

    auto applyIo = [this, pid, st, ioClass, ioVal, name]() {
        actions::Result ri = actions::setIoPrio(pid, ioClass, ioVal);
        if (ri.ok) { statusBar()->showMessage(i18n("Escalonamento aplicado a %1.", name), 3000); return; }
        if (!ri.needsPrivilege()) { KMessageBox::error(this, ri.error); return; }
        helper::setIoPrioAsync(pid, st, ioClass, ioVal, this, [this, name](actions::Result r) {
            if (!r.ok) KMessageBox::error(this, r.error);
            else statusBar()->showMessage(i18n("Escalonamento aplicado a %1.", name), 3000);
        });
    };

    actions::Result rs = actions::setScheduler(pid, policy, rtVal);
    if (rs.ok) { applyIo(); return; }
    if (!rs.needsPrivilege()) { KMessageBox::error(this, rs.error); return; }
    helper::setSchedulerAsync(pid, st, policy, rtVal, this, [this, applyIo](actions::Result r) {
        if (!r.ok) { KMessageBox::error(this, r.error); return; }
        applyIo();
    });
}

void MainWindow::prlimitCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;

    struct { const char *name; int res; } kinds[] = {
        {"NOFILE (arquivos abertos)", RLIMIT_NOFILE},
        {"AS (espaço de endereço)",   RLIMIT_AS},
        {"NPROC (processos)",         RLIMIT_NPROC},
        {"CPU (segundos)",            RLIMIT_CPU},
        {"FSIZE (tamanho de arquivo)",RLIMIT_FSIZE},
        {"STACK (pilha)",             RLIMIT_STACK},
        {"CORE (core dump)",          RLIMIT_CORE},
    };

    QDialog dlg(this);
    dlg.setWindowTitle(i18n("Limites (prlimit) — %1 (PID %2)", pi.name, pi.pid));
    auto *form = new QFormLayout(&dlg);
    auto *res = new QComboBox(&dlg);
    for (auto &k : kinds)
        res->addItem(QString::fromUtf8(k.name), k.res);
    form->addRow(i18n("Recurso:"), res);

    auto *soft = new QLineEdit(&dlg);
    auto *hard = new QLineEdit(&dlg);
    form->addRow(i18n("Soft ('ilimitado' ou número):"), soft);
    form->addRow(i18n("Hard ('ilimitado' ou número):"), hard);

    auto fill = [&]() {
        quint64 s = 0, h = 0;
        if (actions::getRlimit(pi.pid, res->currentData().toInt(), &s, &h)) {
            soft->setText(s == ~0ull ? QStringLiteral("ilimitado") : QString::number(s));
            hard->setText(h == ~0ull ? QStringLiteral("ilimitado") : QString::number(h));
        }
    };
    fill();
    connect(res, &QComboBox::currentIndexChanged, &dlg, [&]() { fill(); });

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    if (dlg.exec() != QDialog::Accepted)
        return;

    auto parse = [](const QString &t) -> quint64 {
        const QString s = t.trimmed().toLower();
        if (s.isEmpty() || s == QLatin1String("ilimitado") || s == QLatin1String("unlimited")
            || s == QLatin1String("max") || s == QLatin1String("-1"))
            return ~0ull;
        return s.toULongLong();
    };
    const int resource = res->currentData().toInt();
    const quint64 softV = parse(soft->text());
    const quint64 hardV = parse(hard->text());
    const QString name = pi.name;
    actions::Result r = actions::setRlimit(pi.pid, resource, softV, hardV);
    if (r.ok) { statusBar()->showMessage(i18n("Limite aplicado a %1.", name), 3000); return; }
    if (!r.needsPrivilege()) { KMessageBox::error(this, r.error); return; }
    helper::setRlimitAsync(pi.pid, pi.starttime, resource, softV, hardV, this, [this, name](actions::Result hr) {
        if (!hr.ok) KMessageBox::error(this, hr.error);
        else statusBar()->showMessage(i18n("Limite aplicado a %1.", name), 3000);
    });
}

void MainWindow::threadsCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;
    if (pi.uid != static_cast<uint>(::getuid())) {
        KMessageBox::information(this,
            i18n("Suspender uma thread isolada é suportado apenas para processos do "
                 "seu usuário (o tracer ptrace vive dentro da GUI)."));
        return;
    }

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(i18n("Threads — %1 (PID %2)", pi.name, pi.pid));
    dlg->resize(480, 420);
    auto *v = new QVBoxLayout(dlg);
    auto *table = new QTableWidget(0, 4, dlg);
    table->setHorizontalHeaderLabels({i18n("TID"), i18n("Nome"), i18n("Estado"), i18n("Suspensa")});
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);
    v->addWidget(table);
    auto *hb = new QHBoxLayout;
    auto *bSus = new QPushButton(i18n("Suspender thread"), dlg);
    auto *bRes = new QPushButton(i18n("Retomar thread"), dlg);
    hb->addWidget(bSus); hb->addWidget(bRes); hb->addStretch();
    v->addLayout(hb);

    const int pid = pi.pid;
    auto populate = [table, pid]() {
        int keep = table->currentRow() >= 0 && table->item(table->currentRow(), 0)
                       ? table->item(table->currentRow(), 0)->data(Qt::UserRole).toInt() : 0;
        const QStringList tids = QDir(QStringLiteral("/proc/%1/task").arg(pid))
                                     .entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        table->setRowCount(tids.size());
        int r = 0, keepRow = -1;
        for (const QString &t : tids) {
            const int tid = t.toInt();
            QString comm;
            { QFile f(QStringLiteral("/proc/%1/task/%2/comm").arg(pid).arg(tid));
              if (f.open(QIODevice::ReadOnly)) comm = QString::fromUtf8(f.readAll()).trimmed(); }
            char st = '?';
            { QFile f(QStringLiteral("/proc/%1/task/%2/stat").arg(pid).arg(tid));
              if (f.open(QIODevice::ReadOnly)) { const QByteArray b = f.readAll();
                  const int rp = b.lastIndexOf(')'); if (rp > 0 && rp + 2 < b.size()) st = b[rp + 2]; } }
            const bool sus = ThreadController::instance().isSuspended(tid);
            auto *it0 = new QTableWidgetItem(QString::number(tid));
            it0->setData(Qt::UserRole, tid);
            table->setItem(r, 0, it0);
            table->setItem(r, 1, new QTableWidgetItem(comm));
            table->setItem(r, 2, new QTableWidgetItem(ProcInfo::stateText(st)));
            table->setItem(r, 3, new QTableWidgetItem(sus ? i18n("sim") : QString()));
            if (tid == keep) keepRow = r;
            ++r;
        }
        if (keepRow >= 0) table->selectRow(keepRow);
    };
    populate();

    auto selTid = [table]() -> int {
        const int row = table->currentRow();
        return (row >= 0 && table->item(row, 0)) ? table->item(row, 0)->data(Qt::UserRole).toInt() : 0;
    };
    connect(bSus, &QPushButton::clicked, dlg, [=]() {
        const int tid = selTid(); if (!tid) return;
        QString err;
        if (!ThreadController::instance().suspend(tid, &err)) KMessageBox::error(dlg, err);
        populate();
    });
    connect(bRes, &QPushButton::clicked, dlg, [=]() {
        const int tid = selTid(); if (!tid) return;
        QString err;
        if (!ThreadController::instance().resume(tid, &err)) KMessageBox::error(dlg, err);
        populate();
    });
    auto *timer = new QTimer(dlg);
    timer->setInterval(1000);
    connect(timer, &QTimer::timeout, dlg, [=]() { populate(); });
    timer->start();

    dlg->show();
}

void MainWindow::namespacesCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;

    auto readns = [](int pid, const char *t) -> QString {
        char buf[256];
        const QString p = QStringLiteral("/proc/%1/ns/%2").arg(pid).arg(QLatin1String(t));
        const ssize_t n = ::readlink(p.toLocal8Bit().constData(), buf, sizeof buf - 1);
        return n > 0 ? QString::fromUtf8(buf, n) : QString();
    };
    static const char *types[] = {"mnt", "net", "pid", "uts", "ipc", "user", "cgroup", "time"};

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(i18n("Namespaces — %1 (PID %2)", pi.name, pi.pid));
    dlg->resize(640, 560);
    auto *v = new QVBoxLayout(dlg);

    auto *tbl = new QTableWidget(0, 3, dlg);
    tbl->setHorizontalHeaderLabels({i18n("Namespace"), i18n("Inode"), i18n("Compartilhado com você?")});
    tbl->verticalHeader()->setVisible(false);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->horizontalHeader()->setStretchLastSection(true);
    int diff = 0, r = 0;
    for (const char *t : types) {
        const QString mine = readns(::getpid(), t);
        const QString theirs = readns(pi.pid, t);
        if (theirs.isEmpty())
            continue;
        const bool shared = (mine == theirs);
        if (!shared) ++diff;
        tbl->insertRow(r);
        tbl->setItem(r, 0, new QTableWidgetItem(QString::fromLatin1(t)));
        tbl->setItem(r, 1, new QTableWidgetItem(theirs));
        tbl->setItem(r, 2, new QTableWidgetItem(shared ? i18n("sim") : i18n("NÃO (isolado)")));
        ++r;
    }
    auto *lbl = new QLabel(diff > 0
        ? i18n("Isolado em %1 namespace(s) — provável container/sandbox.", diff)
        : i18n("Compartilha todos os namespaces com você (mesmo ambiente)."), dlg);
    v->addWidget(lbl);
    v->addWidget(tbl);

    auto *h = new QHBoxLayout;
    h->addWidget(new QLabel(i18n("Rodar dentro (mnt/net/ipc/uts/cgroup):"), dlg));
    auto *cmd = new QComboBox(dlg);
    cmd->setEditable(true);
    cmd->addItems({QStringLiteral("ip -brief addr"), QStringLiteral("ip route"),
                   QStringLiteral("ss -tunlp"), QStringLiteral("ls -la /"),
                   QStringLiteral("cat /etc/os-release"), QStringLiteral("mount"),
                   QStringLiteral("ps -ef")});
    h->addWidget(cmd, 1);
    auto *run = new QPushButton(i18n("Executar"), dlg);
    h->addWidget(run);
    v->addLayout(h);

    auto *out = new QPlainTextEdit(dlg);
    out->setReadOnly(true);
    out->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    v->addWidget(out, 1);

    const int pid = pi.pid;
    const quint64 st = pi.starttime;
    connect(run, &QPushButton::clicked, dlg, [=]() {
        const QStringList parts = cmd->currentText().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.isEmpty()) return;
        out->setPlainText(i18n("executando (via helper, com polkit)..."));
        helper::nsRunAsync(pid, st, parts.first(), parts.mid(1), dlg,
                           [out](const QString &res, const QString &err) {
            out->setPlainText(err.isEmpty() ? res : i18n("Erro: %1", err));
        });
    });
    dlg->show();
}

void MainWindow::ebpfCurrent()
{
    ProcInfo pi;
    if (!currentInfo(pi))
        return;

    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(i18n("Rastreamento eBPF — %1 (PID %2)", pi.name, pi.pid));
    dlg->resize(640, 520);
    auto *v = new QVBoxLayout(dlg);

    auto *h = new QHBoxLayout;
    auto *mode = new QComboBox(dlg);
    mode->addItem(i18n("Syscalls (contagem)"), QStringLiteral("syscalls"));
    mode->addItem(i18n("Arquivos abertos"),    QStringLiteral("files"));
    mode->addItem(i18n("Conexões TCP"),        QStringLiteral("tcp"));
    h->addWidget(new QLabel(i18n("Modo:"), dlg));
    h->addWidget(mode);
    auto *secs = new QSpinBox(dlg);
    secs->setRange(1, 30);
    secs->setValue(5);
    secs->setSuffix(i18n(" s"));
    h->addWidget(new QLabel(i18n("Duração:"), dlg));
    h->addWidget(secs);
    auto *run = new QPushButton(i18n("Rastrear"), dlg);
    h->addWidget(run);
    h->addStretch();
    v->addLayout(h);

    auto *out = new QPlainTextEdit(dlg);
    out->setReadOnly(true);
    out->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    v->addWidget(out, 1);

    const int pid = pi.pid;
    const quint64 st = pi.starttime;
    connect(run, &QPushButton::clicked, dlg, [=]() {
        run->setEnabled(false);
        out->setPlainText(i18n("rastreando %1 s com eBPF (roda no helper como root)...", secs->value()));
        helper::bpfTraceAsync(pid, st, mode->currentData().toString(), secs->value(), dlg,
                              [out, run](const QString &res, const QString &err) {
            out->setPlainText(err.isEmpty() ? res : i18n("Erro: %1", err));
            run->setEnabled(true);
        });
    });
    dlg->show();
}
