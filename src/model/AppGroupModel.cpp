// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AppGroupModel.h"
#include "core/ProcessIcons.h"
#include "core/Procfs.h"

#include <KFormat>
#include <KLocalizedString>
#include <QLocale>
#include <QSet>
#include <unistd.h>

namespace {

QString formatCpuPct(double pct)
{
    const double clamped = pct >= 0.05 ? pct : 0.0;
    return QLocale().toString(clamped, 'f', 1) + QLatin1Char('%');
}

bool sameGroupDisplay(const app_catalog::AppGroup &a, const app_catalog::AppGroup &b)
{
    return a.displayName == b.displayName
        && a.subtitle == b.subtitle
        && a.category == b.category
        && a.primaryPid == b.primaryPid
        && a.members.size() == b.members.size()
        && int(a.cpuPercent * 10.0) == int(b.cpuPercent * 10.0)
        && a.rssBytes / 65536 == b.rssBytes / 65536
        && int(a.ioRate) == int(b.ioRate)
        && a.allPaused == b.allPaused
        && a.anyPaused == b.anyPaused
        && a.netBlocked == b.netBlocked
        && a.limited == b.limited;
}

bool sameChildDisplay(const ProcInfo &a, const ProcInfo &b,
                      bool priA, bool priB, bool nbA, bool nbB, bool limA, bool limB)
{
    return priA == priB && nbA == nbB && limA == limB
        && a.name == b.name
        && a.state == b.state
        && int(a.cpuPercent * 10.0) == int(b.cpuPercent * 10.0)
        && a.rssBytes / 65536 == b.rssBytes / 65536
        && int(a.ioRate) == int(b.ioRate)
        && a.cmdline == b.cmdline;
}

} // namespace

// =================== AppGroupModel ===================

AppGroupModel::AppGroupModel(QObject *parent)
    : QAbstractItemModel(parent)
    , m_myUid(static_cast<quint32>(::getuid()))
{
    m_root = new Node;
    m_totalRam = procfs::memInfo().total;
}

AppGroupModel::~AppGroupModel()
{
    for (Node *g : std::as_const(m_root->children)) {
        qDeleteAll(g->children);
        delete g;
    }
    delete m_root;
}

QModelIndex AppGroupModel::indexForNode(Node *n, int column) const
{
    if (!n || n == m_root)
        return {};
    return createIndex(n->rowInParent(), column, n);
}

QModelIndex AppGroupModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return {};
    Node *p = parent.isValid() ? static_cast<Node *>(parent.internalPointer()) : m_root;
    if (row < 0 || row >= p->children.size())
        return {};
    return createIndex(row, column, p->children.at(row));
}

QModelIndex AppGroupModel::parent(const QModelIndex &child) const
{
    if (!child.isValid())
        return {};
    Node *n = static_cast<Node *>(child.internalPointer());
    Node *p = n ? n->parent : nullptr;
    if (!p || p == m_root)
        return {};
    return createIndex(p->rowInParent(), 0, p);
}

int AppGroupModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;
    Node *p = parent.isValid() ? static_cast<Node *>(parent.internalPointer()) : m_root;
    return p->children.size();
}

int AppGroupModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

QVariant AppGroupModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const Node *n = static_cast<Node *>(index.internalPointer());
    static const KFormat fmt;

    if (n->isGroup) {
        const app_catalog::AppGroup &g = n->group;
        switch (role) {
        case IsGroupRole:      return true;
        case GroupKeyRole:     return g.key;
        case CategoryRole:     return int(g.category);
        case PidRole:          return g.primaryPid;
        case StarttimeRole:    return static_cast<qulonglong>(g.primaryStarttime);
        case ProcessCountRole: return int(g.members.size());
        case PausedRole:       return g.allPaused;
        case AnyPausedRole:    return g.anyPaused;
        case NetBlockedRole:   return g.netBlocked;
        case LimitedRole:      return g.limited;
        case SubtitleRole: {
            const QString cnt = (g.members.size() == 1)
                ? i18n("1 processo")
                : i18n("%1 processos", g.members.size());
            return g.subtitle.isEmpty() ? cnt : QStringLiteral("%1 · %2").arg(cnt, g.subtitle);
        }
        case SearchTextRole: {
            QString s = g.displayName + QLatin1Char(' ') + g.subtitle + QLatin1Char(' ') + g.key;
            for (const ProcInfo &m : g.members) {
                s += QLatin1Char(' ') + m.name + QLatin1Char(' ') + m.user;
                if (s.size() > 512) break;
            }
            return s;
        }
        case UsageFractionRole:
            if (index.column() == ColCpu)
                return qBound(0.0, g.cpuPercent / 100.0, 1.0);
            if (index.column() == ColMem && m_totalRam > 0)
                return qBound(0.0, double(g.rssBytes) / double(m_totalRam), 1.0);
            return 0.0;
        case SortRole:
            switch (index.column()) {
            case ColApp:    return g.displayName.toLower();
            case ColCpu:    return g.cpuPercent;
            case ColMem:    return static_cast<qulonglong>(g.rssBytes);
            case ColIo:     return g.ioRate;
            case ColStatus: return (g.netBlocked ? 3 : 0) + (g.anyPaused ? 2 : 0) + (g.limited ? 1 : 0);
            }
            break;
        case Qt::DecorationRole:
            if (index.column() == ColApp)
                return app_catalog::iconForGroup(g);
            break;
        case Qt::TextAlignmentRole:
            if (index.column() == ColCpu || index.column() == ColMem || index.column() == ColIo)
                return int(Qt::AlignRight | Qt::AlignVCenter);
            return int(Qt::AlignLeft | Qt::AlignVCenter);
        case Qt::DisplayRole:
            switch (index.column()) {
            case ColApp:    return g.displayName;
            case ColCpu:    return formatCpuPct(g.cpuPercent);
            case ColMem:    return g.rssBytes ? fmt.formatByteSize(g.rssBytes, 1) : QStringLiteral("—");
            case ColIo:     return g.ioRate >= 1024.0 ? fmt.formatByteSize(g.ioRate, 1) + QStringLiteral("/s") : QStringLiteral("—");
            case ColStatus: {
                QStringList tags;
                if (g.allPaused) tags << i18n("Pausado");
                else if (g.anyPaused) tags << i18n("Parcialmente pausado");
                if (g.netBlocked) tags << i18n("Sem internet");
                if (g.limited) tags << i18n("Limitado");
                if (tags.isEmpty())
                    return g.category == app_catalog::Category::Application
                        ? i18n("Em execução")
                        : (g.category == app_catalog::Category::Background ? i18n("Segundo plano") : i18n("Sistema"));
                return tags.join(QStringLiteral(" · "));
            }
            }
            break;
        case Qt::ToolTipRole:
            return i18n("%1\n%2 processo(s) · %3 thread(s)\nPID principal: %4",
                        g.displayName, g.members.size(), g.threads, QString::number(g.primaryPid));
        default:
            break;
        }
        return {};
    }

    // Filho: processo individual dentro do grupo
    const ProcInfo &p = n->proc;
    switch (role) {
    case IsGroupRole:      return false;
    case GroupKeyRole:     return n->parent ? n->parent->group.key : QString();
    case CategoryRole:     return n->parent ? int(n->parent->group.category) : int(app_catalog::Category::Background);
    case PidRole:          return p.pid;
    case StarttimeRole:    return static_cast<qulonglong>(p.starttime);
    case ProcessCountRole: return 1;
    case PausedRole:       return p.state == 'T' || p.state == 't';
    case AnyPausedRole:    return p.state == 'T' || p.state == 't';
    case NetBlockedRole:   return n->netBlocked;
    case LimitedRole:      return n->limited;
    case SubtitleRole:     return i18n("PID %1", QString::number(p.pid));
    case SearchTextRole:   return p.name + QLatin1Char(' ') + p.cmdline + QLatin1Char(' ') + p.user + QLatin1Char(' ') + QString::number(p.pid);
    case UsageFractionRole:
        if (index.column() == ColCpu)
            return qBound(0.0, p.cpuPercent / 100.0, 1.0);
        if (index.column() == ColMem && m_totalRam > 0)
            return qBound(0.0, double(p.rssBytes) / double(m_totalRam), 1.0);
        return 0.0;
    case SortRole:
        switch (index.column()) {
        case ColApp:    return app_catalog::subProcessRole(p, n->isPrimary).toLower();
        case ColCpu:    return p.cpuPercent;
        case ColMem:    return static_cast<qulonglong>(p.rssBytes);
        case ColIo:     return p.ioRate;
        case ColStatus: return QString(QChar(p.state));
        }
        break;
    case Qt::DecorationRole:
        if (index.column() == ColApp)
            return proc_icons::iconFor(p);
        break;
    case Qt::TextAlignmentRole:
        if (index.column() == ColCpu || index.column() == ColMem || index.column() == ColIo)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColApp:    return app_catalog::subProcessRole(p, n->isPrimary);
        case ColCpu:    return formatCpuPct(p.cpuPercent);
        case ColMem:    return p.rssBytes ? fmt.formatByteSize(p.rssBytes, 1) : QStringLiteral("—");
        case ColIo:     return p.ioRate >= 1024.0 ? fmt.formatByteSize(p.ioRate, 1) + QStringLiteral("/s") : QStringLiteral("—");
        case ColStatus: {
            QStringList st;
            st << i18n("PID %1", QString::number(p.pid));
            if (p.state == 'T' || p.state == 't') st << i18n("Pausado");
            if (n->netBlocked) st << i18n("Sem internet");
            if (n->limited) st << i18n("Limitado");
            return st.join(QStringLiteral(" · "));
        }
        }
        break;
    case Qt::ToolTipRole:
        return i18n("%1 (PID %2)\n%3", p.name, QString::number(p.pid), p.cmdline);
    default:
        break;
    }
    return {};
}

QVariant AppGroupModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case ColApp:    return i18n("Aplicativo");
    case ColCpu:    return i18n("CPU");
    case ColMem:    return i18n("Memória");
    case ColIo:     return i18n("Disco");
    case ColStatus: return i18n("Estado");
    }
    return {};
}

bool AppGroupModel::isGroup(const QModelIndex &index) const
{
    return index.isValid() && static_cast<Node *>(index.internalPointer())->isGroup;
}

app_catalog::AppGroup AppGroupModel::groupForIndex(const QModelIndex &index) const
{
    if (!index.isValid())
        return {};
    const Node *n = static_cast<Node *>(index.internalPointer());
    if (n->isGroup)
        return n->group;
    return n->parent ? n->parent->group : app_catalog::AppGroup{};
}

ProcInfo AppGroupModel::procForIndex(const QModelIndex &index) const
{
    if (!index.isValid())
        return {};
    const Node *n = static_cast<Node *>(index.internalPointer());
    if (!n->isGroup)
        return n->proc;
    return n->group.members.isEmpty() ? ProcInfo{} : n->group.members.first();
}

QModelIndex AppGroupModel::indexForKey(const QString &key) const
{
    Node *n = m_byKey.value(key, nullptr);
    return n ? indexForNode(n, 0) : QModelIndex();
}

void AppGroupModel::reconcileChildren(Node *groupNode,
                                      const app_catalog::AppGroup &g,
                                      const QSet<int> &netBlocked,
                                      const QSet<int> &limited)
{
    const QModelIndex parentIdx = indexForNode(groupNode, 0);

    QHash<int, const ProcInfo *> incoming;
    incoming.reserve(g.members.size());
    for (const ProcInfo &p : g.members)
        incoming.insert(p.pid, &p);

    // Remove filhos que saíram ou cujo starttime mudou
    for (int i = groupNode->children.size() - 1; i >= 0; --i) {
        Node *c = groupNode->children.at(i);
        const ProcInfo *inc = incoming.value(c->proc.pid, nullptr);
        if (!inc || inc->starttime != c->proc.starttime) {
            beginRemoveRows(parentIdx, i, i);
            groupNode->children.removeAt(i);
            delete c;
            endRemoveRows();
        }
    }

    QHash<int, Node *> existing;
    existing.reserve(groupNode->children.size());
    for (Node *c : std::as_const(groupNode->children))
        existing.insert(c->proc.pid, c);

    // Atualiza existentes e insere novos
    for (const ProcInfo &p : g.members) {
        const bool isPri = (p.pid == g.primaryPid);
        const bool nb = netBlocked.contains(p.pid);
        const bool lim = limited.contains(p.pid) && !nb;

        if (Node *c = existing.value(p.pid, nullptr)) {
            const bool changed = !sameChildDisplay(c->proc, p, c->isPrimary, isPri,
                                                   c->netBlocked, nb, c->limited, lim);
            c->proc = p;
            c->isPrimary = isPri;
            c->netBlocked = nb;
            c->limited = lim;
            if (changed) {
                const int r = c->rowInParent();
                Q_EMIT dataChanged(createIndex(r, 0, c), createIndex(r, ColumnCount - 1, c));
            }
        } else {
            const int r = groupNode->children.size();
            beginInsertRows(parentIdx, r, r);
            Node *nc = new Node;
            nc->isGroup = false;
            nc->parent = groupNode;
            nc->proc = p;
            nc->isPrimary = isPri;
            nc->netBlocked = nb;
            nc->limited = lim;
            groupNode->children.append(nc);
            endInsertRows();
        }
    }
}

void AppGroupModel::applySnapshot(const QList<ProcInfo> &procs)
{
    QSet<int> netBlocked, limited;
    app_catalog::scanProcforgeMarkers(&netBlocked, &limited);

    const QList<app_catalog::AppGroup> groups =
        app_catalog::groupSnapshot(procs, m_myUid, netBlocked, limited);

    QHash<QString, const app_catalog::AppGroup *> incoming;
    incoming.reserve(groups.size());
    int nApp = 0, nBg = 0, nSys = 0;
    for (const app_catalog::AppGroup &g : groups) {
        incoming.insert(g.key, &g);
        switch (g.category) {
        case app_catalog::Category::Application: ++nApp; break;
        case app_catalog::Category::Background:  ++nBg;  break;
        case app_catalog::Category::System:      ++nSys; break;
        }
    }

    // 1) Remove grupos que não existem mais
    for (int i = m_root->children.size() - 1; i >= 0; --i) {
        Node *g = m_root->children.at(i);
        if (!incoming.contains(g->group.key)) {
            beginRemoveRows({}, i, i);
            m_byKey.remove(g->group.key);
            m_root->children.removeAt(i);
            qDeleteAll(g->children);
            delete g;
            endRemoveRows();
        }
    }

    // 2) Atualiza existentes e insere novos grupos
    for (const app_catalog::AppGroup &g : groups) {
        if (Node *node = m_byKey.value(g.key, nullptr)) {
            const bool changed = !sameGroupDisplay(node->group, g);
            node->group = g;
            if (changed) {
                const int r = node->rowInParent();
                Q_EMIT dataChanged(createIndex(r, 0, node), createIndex(r, ColumnCount - 1, node));
            }
            reconcileChildren(node, g, netBlocked, limited);
        } else {
            const int r = m_root->children.size();
            beginInsertRows({}, r, r);
            Node *newNode = new Node;
            newNode->isGroup = true;
            newNode->parent = m_root;
            newNode->group = g;
            m_root->children.append(newNode);
            m_byKey.insert(g.key, newNode);
            endInsertRows();
            reconcileChildren(newNode, g, netBlocked, limited);
        }
    }

    if (nApp != m_appCount || nBg != m_bgCount || nSys != m_sysCount) {
        m_appCount = nApp;
        m_bgCount  = nBg;
        m_sysCount = nSys;
        Q_EMIT countsChanged(m_appCount, m_bgCount, m_sysCount);
    }
}

// =================== AppGroupProxy ===================

AppGroupProxy::AppGroupProxy(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setSortRole(AppGroupModel::SortRole);
    setRecursiveFilteringEnabled(true);
    setDynamicSortFilter(true);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void AppGroupProxy::setCategoryFilter(CategoryFilter mode)
{
    if (m_mode == mode)
        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    m_mode = mode;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    invalidateRowsFilter();
#endif
}

void AppGroupProxy::setFilterText(const QString &text)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    m_text = text.trimmed();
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

bool AppGroupProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid())
        return false;

    const auto cat = static_cast<app_catalog::Category>(idx.data(AppGroupModel::CategoryRole).toInt());
    // Ao buscar por texto/PID/usuário, mostra também Segundo plano para o usuário achar o que procura.
    if (!isFiltering()) {
        if (m_mode == AppsOnly && cat != app_catalog::Category::Application)
            return false;
        if (m_mode == AppsAndBackground && cat == app_catalog::Category::System)
            return false;
        return true;
    }

    const auto *m = static_cast<const AppGroupModel *>(sourceModel());
    if (m_pid > 0) {
        if (m->isGroup(idx)) {
            const auto g = m->groupForIndex(idx);
            for (const ProcInfo &p : g.members)
                if (p.pid == m_pid) return true;
            return false;
        }
        return idx.data(AppGroupModel::PidRole).toInt() == m_pid;
    }
    if (!m_user.isEmpty()) {
        if (m->isGroup(idx)) {
            const auto g = m->groupForIndex(idx);
            for (const ProcInfo &p : g.members)
                if (p.user == m_user) return true;
            return false;
        }
        return m->procForIndex(idx).user == m_user;
    }
    const QString hay = idx.data(AppGroupModel::SearchTextRole).toString();
    return hay.contains(m_text, Qt::CaseInsensitive);
}
