/* Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE. */
/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once
#include "ProcessModel.h"
#include <QSortFilterProxyModel>
#include <unistd.h>

// Ordena por valor cru (SortRole) e filtra por escopo (meus processos, serviços,
// sistema, todos), threads do kernel e busca por nome/PID/cmdline/usuário.
// Recursivo: um processo que casa mantém os pais visíveis no modo árvore.
//
// Sintaxe da busca:
//   texto      nome, linha de comando ou usuário contém o texto; ou PID exato
//   user:nome  só processos daquele usuário (usado pelo menu Usuários)
//   pid:N      PID exato (ignora filtro de escopo/kernel para sempre localizar)
class ProcessFilterProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    enum ScopeFilter {
        AllProcesses = 0,
        MyProcesses,
        ServicesOnly,
        SystemOnly
    };

    explicit ProcessFilterProxy(QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
        , m_myUid(static_cast<quint32>(::getuid()))
    {
        setSortRole(ProcessModel::SortRole);
        setRecursiveFilteringEnabled(true);
        setDynamicSortFilter(true);
        setSortCaseSensitivity(Qt::CaseInsensitive);
    }

    void setScopeFilter(ScopeFilter scope)
    {
        if (m_scope == scope)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        m_scope = scope;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }
    ScopeFilter scopeFilter() const { return m_scope; }

    void setHideKernelThreads(bool hide)
    {
        if (m_hideKernel == hide)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        m_hideKernel = hide;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }
    bool hideKernelThreads() const { return m_hideKernel; }

    void setFilterText(const QString &t)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        m_text = t.trimmed();
        m_user.clear();
        m_pid = 0;
        if (m_text.startsWith(QLatin1String("user:"), Qt::CaseInsensitive)) {
            m_user = m_text.mid(5).trimmed();
            m_text.clear();
        } else if (m_text.startsWith(QLatin1String("pid:"), Qt::CaseInsensitive)) {
            m_pid = m_text.mid(4).trimmed().toInt();
            m_text.clear();
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }

    bool isFiltering() const { return !m_text.isEmpty() || !m_user.isEmpty() || m_pid > 0; }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const QModelIndex idx = sourceModel()->index(row, 0, parent);
        if (!idx.isValid())
            return false;
        const auto *m = static_cast<const ProcessModel*>(sourceModel());
        const int pid = m->data(idx, ProcessModel::PidRole).toInt();

        // pid:N ou user:X explícitos sobrepõem os chips de escopo para nunca esconder o alvo.
        if (m_pid > 0)
            return pid == m_pid;
        if (!m_user.isEmpty())
            return m->data(idx, ProcessModel::UserRole).toString() == m_user;

        const bool isKernel = m->data(idx, ProcessModel::KernelRole).toBool();
        if (m_hideKernel && isKernel)
            return false;

        if (m_scope != AllProcesses) {
            const quint32 uid = m->data(idx, ProcessModel::UidRole).toUInt();
            const bool isSvc = m->data(idx, ProcessModel::ServiceRole).toBool();
            if (m_scope == MyProcesses && uid != m_myUid)
                return false;
            if (m_scope == ServicesOnly && !isSvc)
                return false;
            if (m_scope == SystemOnly && uid == m_myUid && !isKernel)
                return false;
        }

        if (m_text.isEmpty())
            return true;

        const QString name = m->data(idx, Qt::DisplayRole).toString();
        const QModelIndex cmdIdx =
            sourceModel()->index(row, ProcessModel::ColDesc, parent);
        const QString cmd = m->data(cmdIdx, Qt::DisplayRole).toString();
        const QString user = m->data(idx, ProcessModel::UserRole).toString();
        return name.contains(m_text, Qt::CaseInsensitive)
            || cmd.contains(m_text, Qt::CaseInsensitive)
            || user.compare(m_text, Qt::CaseInsensitive) == 0
            || QString::number(pid) == m_text;
    }

private:
    quint32     m_myUid = 0;
    ScopeFilter m_scope = AllProcesses;
    bool        m_hideKernel = false;
    QString     m_text;
    QString     m_user;
    int         m_pid = 0;
};
