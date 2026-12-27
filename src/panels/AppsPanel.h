/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include "core/AppCatalog.h"
#include "core/ProcInfo.h"
#include <QWidget>

class AppGroupModel;
class AppGroupProxy;
class QTreeView;
class QToolButton;
class QPushButton;
class QLabel;
class QMenu;
class QWidget;

// Aba principal "Aplicativos": visão humanizada dos aplicativos abertos no Linux,
// agrupados com métricas somadas e barra de controle rápido em um clique.
class AppsPanel : public QWidget {
    Q_OBJECT
public:
    explicit AppsPanel(QWidget *parent = nullptr);

    void setFilterText(const QString &text);
    AppGroupModel *model() const { return m_model; }
    QTreeView *treeView() const { return m_tree; }

public Q_SLOTS:
    void applySnapshot(const QList<ProcInfo> &procs);

Q_SIGNALS:
    void focusWindowRequested(const QList<int> &pids);
    void minimizeWindowRequested(const QList<int> &pids);
    void closeWindowRequested(const QList<int> &pids);
    void closeTargetsRequested(const QString &label, const QList<ProcInfo> &targets, bool forceKill);
    void pauseToggleRequested(const QString &label, const QList<ProcInfo> &targets, bool pause);
    void netBlockRequested(const QString &label, const QList<ProcInfo> &targets, bool block);
    void limitResourcesRequested(const QString &label, const QList<ProcInfo> &targets);
    void releaseLimitsRequested(const QString &label, const QList<ProcInfo> &targets);
    void setPriorityRequested(const QString &label, const QList<ProcInfo> &targets, int nice);
    void propertiesRequested(const ProcInfo &proc);
    void scannerRequested(const ProcInfo &proc);
    void openLocationRequested(const ProcInfo &proc);
    void goToProcessRequested(int pid);

private:
    void updateActionBar();
    void showContextMenu(const QPoint &pos);
    void buildMoreMenu();

    struct Selection {
        bool                  valid = false;
        bool                  isGroup = false;
        int                   itemCount = 0;
        QString               label;
        QString               subtitle;
        QIcon                 icon;
        ProcInfo              primary;
        QList<ProcInfo>       targets;
        double                cpuPercent = 0.0;
        quint64               rssBytes = 0;
        bool                  paused = false;
        bool                  netBlocked = false;
        bool                  limited = false;
    };
    Selection currentSelection() const;

    AppGroupModel *m_model = nullptr;
    AppGroupProxy *m_proxy = nullptr;
    QTreeView     *m_tree = nullptr;

    // Filtros superiores
    QPushButton   *m_btnApps = nullptr;
    QPushButton   *m_btnBg = nullptr;
    QPushButton   *m_btnAll = nullptr;
    QLabel        *m_summaryLabel = nullptr;

    // Barra de controle rápido (rodapé contextual)
    QWidget       *m_actionBar = nullptr;
    QLabel        *m_selIcon = nullptr;
    QLabel        *m_selTitle = nullptr;
    QLabel        *m_selMeta = nullptr;
    QToolButton   *m_btnFocus = nullptr;
    QToolButton   *m_btnPause = nullptr;
    QToolButton   *m_btnNet = nullptr;
    QToolButton   *m_btnLimit = nullptr;
    QToolButton   *m_btnClose = nullptr;
    QToolButton   *m_btnKill = nullptr;
    QToolButton   *m_btnMore = nullptr;
    QMenu         *m_moreMenu = nullptr;
};
