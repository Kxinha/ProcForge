/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include "core/AppCatalog.h"
#include <QAbstractItemModel>
#include <QHash>
#include <QSortFilterProxyModel>

// Modelo em 2 níveis para a aba "Aplicativos":
//   Nível 1: grupos humanos (Google Chrome, Steam, Vesktop, Dolphin...) com
//            métricas somadas (CPU, RAM, I/O) e estado agregado.
//   Nível 2: subprocessos individuais do grupo (expandível sob demanda).
// Atualizado por diff para preservar seleção, rolagem e itens expandidos.
class AppGroupModel : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Column {
        ColApp = 0,
        ColCpu,
        ColMem,
        ColIo,
        ColStatus,
        ColumnCount
    };

    enum Roles {
        SortRole = Qt::UserRole + 1,
        IsGroupRole,
        GroupKeyRole,
        CategoryRole,       // int(app_catalog::Category)
        PidRole,            // primaryPid (grupo) ou pid (filho)
        StarttimeRole,
        SubtitleRole,
        ProcessCountRole,
        UsageFractionRole,  // double 0..1 para barra visual sutil em CPU/Memória
        PausedRole,         // allPaused (grupo) ou stopped (filho)
        AnyPausedRole,
        NetBlockedRole,
        LimitedRole,
        SearchTextRole
    };

    struct Node {
        bool                  isGroup = false;
        Node                 *parent = nullptr;
        QList<Node *>         children;
        app_catalog::AppGroup group;       // se isGroup
        ProcInfo              proc;        // se !isGroup
        bool                  isPrimary = false;
        bool                  netBlocked = false;
        bool                  limited = false;

        int rowInParent() const {
            return parent ? parent->children.indexOf(const_cast<Node *>(this)) : 0;
        }
    };

    explicit AppGroupModel(QObject *parent = nullptr);
    ~AppGroupModel() override;

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    bool isGroup(const QModelIndex &index) const;
    app_catalog::AppGroup groupForIndex(const QModelIndex &index) const;
    ProcInfo procForIndex(const QModelIndex &index) const;
    QModelIndex indexForKey(const QString &key) const;

    int appCount() const { return m_appCount; }
    int backgroundCount() const { return m_bgCount; }
    int systemCount() const { return m_sysCount; }

public Q_SLOTS:
    void applySnapshot(const QList<ProcInfo> &procs);

Q_SIGNALS:
    void countsChanged(int apps, int background, int system);

private:
    QModelIndex indexForNode(Node *n, int column = 0) const;
    void reconcileChildren(Node *groupNode,
                           const app_catalog::AppGroup &g,
                           const QSet<int> &netBlocked,
                           const QSet<int> &limited);

    Node                 *m_root = nullptr;
    QHash<QString, Node *> m_byKey;
    quint64               m_totalRam = 0;
    quint32               m_myUid = 0;
    int                   m_appCount = 0;
    int                   m_bgCount = 0;
    int                   m_sysCount = 0;
};

// Proxy de filtro e ordenação para a aba Aplicativos.
class AppGroupProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    enum CategoryFilter {
        AppsOnly = 0,
        AppsAndBackground,
        AllCategories
    };

    explicit AppGroupProxy(QObject *parent = nullptr);

    void setCategoryFilter(CategoryFilter mode);
    CategoryFilter categoryFilter() const { return m_mode; }

    void setFilterText(const QString &text);
    bool isFiltering() const { return !m_text.isEmpty() || !m_user.isEmpty() || m_pid > 0; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    CategoryFilter m_mode = AppsOnly;
    QString        m_text;
    QString        m_user;
    int            m_pid = 0;
};
