// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AppsPanel.h"
#include "model/AppGroupModel.h"

#include <KFormat>
#include <KLocalizedString>

#include <QApplication>
#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

namespace {

QIcon ic(const char *name) { return QIcon::fromTheme(QString::fromLatin1(name)); }

// Delegate humanizado: desenha ícone 24px + nome em negrito + subtítulo discreto
// nas linhas de Aplicativo, barras proporcionais sutis em CPU/Memória e pílulas
// de estado (Pausado, Sem internet, Limitado) respeitando o tema atual.
class AppItemDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        QSize sz = QStyledItemDelegate::sizeHint(opt, index);
        const bool isGrp = index.data(AppGroupModel::IsGroupRole).toBool();
        sz.setHeight(isGrp ? 44 : 28);
        return sz;
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        const bool isGrp = index.data(AppGroupModel::IsGroupRole).toBool();
        const bool selected = (opt.state & QStyle::State_Selected);
        const bool dark = opt.palette.color(QPalette::Base).lightness() < 128;

        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        // Fundo padrão do estilo (hover/seleção/alternado)
        QStyle *st = opt.widget ? opt.widget->style() : QApplication::style();
        opt.text.clear();
        opt.icon = QIcon();
        st->drawControl(QStyle::CE_ItemViewItem, &opt, p, opt.widget);

        const QRect r = opt.rect;
        const QColor fg = selected ? opt.palette.color(QPalette::HighlightedText)
                                   : opt.palette.color(QPalette::Text);
        QColor muted = fg;
        muted.setAlphaF(selected ? 0.80 : 0.62);

        if (index.column() == AppGroupModel::ColApp) {
            const int iconSz = isGrp ? 26 : 16;
            const int padL = isGrp ? 6 : 4;
            const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
            const QRect iconRect(r.left() + padL, r.top() + (r.height() - iconSz) / 2, iconSz, iconSz);
            if (!icon.isNull())
                icon.paint(p, iconRect);

            const int textLeft = iconRect.right() + 10;
            const int textW = qMax(10, r.right() - textLeft - 8);
            const QString title = index.data(Qt::DisplayRole).toString();

            if (isGrp) {
                QFont fTitle = opt.font;
                fTitle.setBold(true);
                p->setFont(fTitle);
                p->setPen(fg);
                const QRect topR(textLeft, r.top() + 4, textW, r.height() / 2 - 2);
                p->drawText(topR, Qt::AlignLeft | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(title, Qt::ElideRight, textW));

                QFont fSub = opt.font;
                fSub.setPointSizeF(qMax(7.5, opt.font.pointSizeF() - 1.2));
                p->setFont(fSub);
                p->setPen(muted);
                const QString sub = index.data(AppGroupModel::SubtitleRole).toString();
                const QRect botR(textLeft, r.top() + r.height() / 2, textW, r.height() / 2 - 4);
                p->drawText(botR, Qt::AlignLeft | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(sub, Qt::ElideRight, textW));
            } else {
                p->setFont(opt.font);
                p->setPen(fg);
                const QRect textR(textLeft, r.top(), textW, r.height());
                p->drawText(textR, Qt::AlignLeft | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(title, Qt::ElideRight, textW));
            }
        } else if (index.column() == AppGroupModel::ColCpu || index.column() == AppGroupModel::ColMem) {
            const double frac = index.data(AppGroupModel::UsageFractionRole).toDouble();
            QFont f = opt.font;
            if (isGrp) f.setBold(true);
            p->setFont(f);
            p->setPen(fg);
            const int textBotPad = isGrp ? 8 : 4;
            p->drawText(r.adjusted(8, 0, -10, -textBotPad), Qt::AlignRight | Qt::AlignVCenter,
                        index.data(Qt::DisplayRole).toString());

            // Barra horizontal discreta de uso na base da célula (limpa e legível em qualquer escala)
            if (isGrp || frac >= 0.01) {
                const int barH = isGrp ? 4 : 3;
                const QRect track(r.left() + 10, r.bottom() - barH - (isGrp ? 5 : 3),
                                  qMax(8, r.width() - 20), barH);
                QColor trackCol = fg;
                trackCol.setAlpha(selected ? 45 : (dark ? 28 : 22));
                p->setPen(Qt::NoPen);
                p->setBrush(trackCol);
                p->drawRoundedRect(track, 2, 2);

                if (frac >= 0.002) {
                    QColor barColor = selected
                        ? opt.palette.color(QPalette::HighlightedText)
                        : opt.palette.color(QPalette::Highlight);
                    if (!selected) {
                        if (frac > 0.70)
                            barColor = dark ? QColor(0xe0, 0x5c, 0x5c) : QColor(0xc9, 0x3b, 0x3b);
                        else if (frac > 0.35)
                            barColor = dark ? QColor(0xe6, 0xa2, 0x3c) : QColor(0xd4, 0x82, 0x1e);
                    }
                    barColor.setAlpha(selected ? 210 : 200);
                    const int fillW = qMax(3, int(track.width() * qMin(1.0, frac)));
                    QRect fillRect(track.left(), track.top(), fillW, track.height());
                    p->setBrush(barColor);
                    p->drawRoundedRect(fillRect, 2, 2);
                }
            }
        } else if (index.column() == AppGroupModel::ColStatus) {
            const bool paused = index.data(AppGroupModel::AnyPausedRole).toBool();
            const bool netBlk = index.data(AppGroupModel::NetBlockedRole).toBool();
            const bool lim    = index.data(AppGroupModel::LimitedRole).toBool();

            if (isGrp && (paused || netBlk || lim)) {
                int x = r.left() + 6;
                auto drawPill = [&](const QString &txt, const QColor &bg, const QColor &tfg) {
                    QFont pf = opt.font;
                    pf.setPointSizeF(qMax(7.5, opt.font.pointSizeF() - 1.0));
                    pf.setBold(true);
                    p->setFont(pf);
                    const int tw = p->fontMetrics().horizontalAdvance(txt);
                    const int pw = tw + 14;
                    const int ph = 20;
                    if (x + pw > r.right() - 4)
                        return;
                    const QRect pr(x, r.top() + (r.height() - ph) / 2, pw, ph);
                    p->setPen(Qt::NoPen);
                    p->setBrush(bg);
                    p->drawRoundedRect(pr, 9, 9);
                    p->setPen(tfg);
                    p->drawText(pr, Qt::AlignCenter, txt);
                    x += pw + 6;
                };
                if (paused)
                    drawPill(i18n("Pausado"),
                             dark ? QColor(0x6b, 0x52, 0x1c) : QColor(0xfc, 0xe8, 0xb2),
                             dark ? QColor(0xff, 0xe2, 0x99) : QColor(0x66, 0x45, 0x00));
                if (netBlk)
                    drawPill(i18n("Sem internet"),
                             dark ? QColor(0x6e, 0x26, 0x26) : QColor(0xf9, 0xd1, 0xd1),
                             dark ? QColor(0xff, 0xc2, 0xc2) : QColor(0x7c, 0x16, 0x16));
                if (lim)
                    drawPill(i18n("Limitado"),
                             dark ? QColor(0x1f, 0x4a, 0x6e) : QColor(0xd2, 0xe8, 0xfa),
                             dark ? QColor(0xb8, 0xde, 0xff) : QColor(0x13, 0x47, 0x73));
            } else {
                p->setFont(opt.font);
                p->setPen(muted);
                const QString txt = index.data(Qt::DisplayRole).toString();
                p->drawText(r.adjusted(8, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(txt, Qt::ElideRight, qMax(10, r.width() - 16)));
            }
        } else {
            // ColIo
            p->setFont(opt.font);
            p->setPen(muted);
            p->drawText(r.adjusted(6, 0, -10, 0), Qt::AlignRight | Qt::AlignVCenter,
                        index.data(Qt::DisplayRole).toString());
        }

        // Linha divisória bem sutil entre aplicativos de topo
        if (isGrp && !selected) {
            QColor sep = opt.palette.color(QPalette::Mid);
            sep.setAlpha(dark ? 40 : 50);
            p->setPen(sep);
            p->drawLine(r.bottomLeft(), r.bottomRight());
        }

        p->restore();
    }
};

} // namespace

AppsPanel::AppsPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);

    // ---- Barra superior: filtros amigáveis de categoria ----
    auto *topBar = new QHBoxLayout;
    topBar->setSpacing(6);

    auto *catGroup = new QButtonGroup(this);
    catGroup->setExclusive(true);

    auto mkPill = [this, catGroup](const QString &label, int id) {
        auto *b = new QPushButton(label, this);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFlat(false);
        catGroup->addButton(b, id);
        return b;
    };
    m_btnApps = mkPill(i18n("Aplicativos"), AppGroupProxy::AppsOnly);
    m_btnBg   = mkPill(i18n("Apps + Segundo plano"), AppGroupProxy::AppsAndBackground);
    m_btnAll  = mkPill(i18n("Todos"), AppGroupProxy::AllCategories);
    m_btnApps->setChecked(true);

    m_btnApps->setToolTip(i18n("Mostra apenas os aplicativos abertos do seu usuário, agrupados por programa."));
    m_btnBg->setToolTip(i18n("Inclui serviços da sessão, bandejas e processos em segundo plano do seu usuário."));
    m_btnAll->setToolTip(i18n("Mostra também os processos do sistema e de outros usuários."));

    topBar->addWidget(m_btnApps);
    topBar->addWidget(m_btnBg);
    topBar->addWidget(m_btnAll);
    topBar->addStretch();

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setEnabled(false);
    topBar->addWidget(m_summaryLabel);
    root->addLayout(topBar);

    // ---- Modelo + Proxy + Lista de Aplicativos ----
    m_model = new AppGroupModel(this);
    m_proxy = new AppGroupProxy(this);
    m_proxy->setSourceModel(m_model);

    m_tree = new QTreeView(this);
    m_tree->setObjectName(QStringLiteral("appsTree"));
    m_tree->setModel(m_proxy);
    m_tree->setItemDelegate(new AppItemDelegate(m_tree));
    m_tree->setSortingEnabled(true);
    // Ordena por Memória decrescente por padrão: os apps abertos ficam estáveis
    // (não ficam pulando de posição a cada segundo como acontece com CPU).
    m_tree->sortByColumn(AppGroupModel::ColMem, Qt::DescendingOrder);
    m_tree->setAlternatingRowColors(true);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(20);
    m_tree->setAnimated(false);
    m_tree->setExpandsOnDoubleClick(false);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(AppGroupModel::ColApp, 360);
    m_tree->setColumnWidth(AppGroupModel::ColCpu, 100);
    m_tree->setColumnWidth(AppGroupModel::ColMem, 130);
    m_tree->setColumnWidth(AppGroupModel::ColIo, 105);
    root->addWidget(m_tree, 1);

    // Restaura filtro salvo
    const int savedCat = QSettings().value(QStringLiteral("ui/appsCategory"), int(AppGroupProxy::AppsOnly)).toInt();
    if (auto *btn = catGroup->button(savedCat)) {
        btn->setChecked(true);
        m_proxy->setCategoryFilter(static_cast<AppGroupProxy::CategoryFilter>(savedCat));
    }

    connect(catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_proxy->setCategoryFilter(static_cast<AppGroupProxy::CategoryFilter>(id));
        QSettings().setValue(QStringLiteral("ui/appsCategory"), id);
        updateActionBar();
    });

    connect(m_model, &AppGroupModel::countsChanged, this, [this](int apps, int bg, int sys) {
        m_btnApps->setText(i18n("Aplicativos (%1)", apps));
        m_btnBg->setText(i18n("Apps + Segundo plano (%1)", apps + bg));
        m_btnAll->setText(i18n("Todos (%1)", apps + bg + sys));
        m_summaryLabel->setText(i18n("%1 aplicativo(s) aberto(s) · clique na seta para ver os subprocessos", apps));
    });

    // Duplo-clique: num aplicativo expande/recolhe seus subprocessos; num subprocesso abre Propriedades.
    connect(m_tree, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex &idx) {
        const QModelIndex src = m_proxy->mapToSource(idx);
        if (m_model->isGroup(src)) {
            const QModelIndex col0 = idx.siblingAtColumn(0);
            m_tree->setExpanded(col0, !m_tree->isExpanded(col0));
        } else {
            const ProcInfo pi = m_model->procForIndex(src);
            if (pi.pid > 0)
                Q_EMIT propertiesRequested(pi);
        }
    });

    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this]() { updateActionBar(); });
    connect(m_tree->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this]() { updateActionBar(); });
    connect(m_tree, &QWidget::customContextMenuRequested,
            this, &AppsPanel::showContextMenu);

    // Atalhos com a lista em foco
    auto addKey = [this](const QKeySequence &seq, auto fn) {
        auto *a = new QAction(m_tree);
        a->setShortcut(seq);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, fn);
        m_tree->addAction(a);
    };
    addKey(QKeySequence::Delete, [this]() {
        const auto s = currentSelection();
        if (s.valid) Q_EMIT closeTargetsRequested(s.label, s.targets, false);
    });
    addKey(QKeySequence(Qt::SHIFT | Qt::Key_Delete), [this]() {
        const auto s = currentSelection();
        if (s.valid) Q_EMIT closeTargetsRequested(s.label, s.targets, true);
    });
    addKey(QKeySequence(Qt::Key_Return), [this]() {
        const auto s = currentSelection();
        if (s.valid && s.primary.pid > 0) Q_EMIT propertiesRequested(s.primary);
    });

    // ---- Barra contextual de controle rápido (rodapé) ----
    auto *frame = new QFrame(this);
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFrameShadow(QFrame::Raised);
    m_actionBar = frame;

    auto *barLay = new QHBoxLayout(frame);
    barLay->setContentsMargins(10, 8, 10, 8);
    barLay->setSpacing(10);

    m_selIcon = new QLabel(frame);
    m_selIcon->setFixedSize(28, 28);
    m_selIcon->setScaledContents(true);
    barLay->addWidget(m_selIcon);

    auto *infoCol = new QVBoxLayout;
    infoCol->setSpacing(1);
    infoCol->setContentsMargins(0, 0, 0, 0);
    m_selTitle = new QLabel(i18n("Selecione um aplicativo acima"), frame);
    QFont tf = m_selTitle->font();
    tf.setBold(true);
    m_selTitle->setFont(tf);
    m_selMeta = new QLabel(i18n("Clique em qualquer aplicativo para focar, pausar, cortar a rede, limitar ou encerrar."), frame);
    m_selMeta->setEnabled(false);
    infoCol->addWidget(m_selTitle);
    infoCol->addWidget(m_selMeta);
    barLay->addLayout(infoCol, 1);

    auto mkActionBtn = [frame](const char *iconName, const QString &text, const QString &tip) {
        auto *b = new QToolButton(frame);
        b->setIcon(ic(iconName));
        b->setText(text);
        b->setToolTip(tip);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setAutoRaise(false);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_btnFocus = mkActionBtn("go-top", i18n("Focar janela"),
                             i18n("Traz a janela do aplicativo para frente (Wayland / KWin)."));
    m_btnPause = mkActionBtn("media-playback-pause", i18n("Pausar"),
                             i18n("Congela ou retoma todos os processos deste aplicativo (SIGSTOP / SIGCONT)."));
    m_btnNet   = mkActionBtn("network-disconnect", i18n("Cortar rede"),
                             i18n("Bloqueia ou restabelece o acesso à internet deste aplicativo."));
    m_btnLimit = mkActionBtn("configure", i18n("Limitar"),
                             i18n("Limita CPU, memória ou disco deste aplicativo ao vivo (cgroup)."));
    m_btnClose = mkActionBtn("window-close", i18n("Fechar"),
                             i18n("Pede para o aplicativo fechar normalmente (SIGTERM, tecla Del)."));
    m_btnKill  = mkActionBtn("process-stop", i18n("Forçar"),
                             i18n("Encerra imediatamente todos os processos deste aplicativo (SIGKILL, Shift+Del)."));

    m_btnMore = new QToolButton(frame);
    m_btnMore->setIcon(ic("overflow-menu"));
    if (m_btnMore->icon().isNull()) m_btnMore->setIcon(ic("application-menu"));
    m_btnMore->setText(i18n("Mais"));
    m_btnMore->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnMore->setPopupMode(QToolButton::InstantPopup);
    m_btnMore->setCursor(Qt::PointingHandCursor);
    m_moreMenu = new QMenu(m_btnMore);
    m_btnMore->setMenu(m_moreMenu);
    connect(m_moreMenu, &QMenu::aboutToShow, this, &AppsPanel::buildMoreMenu);

    barLay->addWidget(m_btnFocus);
    barLay->addWidget(m_btnPause);
    barLay->addWidget(m_btnNet);
    barLay->addWidget(m_btnLimit);
    barLay->addWidget(m_btnClose);
    barLay->addWidget(m_btnKill);
    barLay->addWidget(m_btnMore);
    root->addWidget(frame);

    connect(m_btnFocus, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (!s.valid) return;
        QList<int> pids;
        for (const ProcInfo &p : s.targets) pids.append(p.pid);
        Q_EMIT focusWindowRequested(pids);
    });
    connect(m_btnPause, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (s.valid) Q_EMIT pauseToggleRequested(s.label, s.targets, !s.paused);
    });
    connect(m_btnNet, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (s.valid && !s.targets.isEmpty()) Q_EMIT netBlockRequested(s.label, s.targets, !s.netBlocked);
    });
    connect(m_btnLimit, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (s.valid && !s.targets.isEmpty()) Q_EMIT limitResourcesRequested(s.label, s.targets);
    });
    connect(m_btnClose, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (s.valid) Q_EMIT closeTargetsRequested(s.label, s.targets, false);
    });
    connect(m_btnKill, &QToolButton::clicked, this, [this]() {
        const auto s = currentSelection();
        if (s.valid) Q_EMIT closeTargetsRequested(s.label, s.targets, true);
    });

    updateActionBar();
}

void AppsPanel::setFilterText(const QString &text)
{
    m_proxy->setFilterText(text);
    if (m_proxy->isFiltering())
        m_tree->expandAll();
}

void AppsPanel::applySnapshot(const QList<ProcInfo> &procs)
{
    m_model->applySnapshot(procs);
    updateActionBar();
}

AppsPanel::Selection AppsPanel::currentSelection() const
{
    Selection s;
    QModelIndexList rows = m_tree->selectionModel() ? m_tree->selectionModel()->selectedRows(0) : QModelIndexList{};
    if (rows.isEmpty()) {
        const QModelIndex cur = m_tree->currentIndex();
        if (cur.isValid())
            rows.append(cur.siblingAtColumn(0));
    }
    if (rows.isEmpty())
        return s;

    QSet<int> seenPids;
    int allPausedCount = 0;
    for (const QModelIndex &idx : rows) {
        const QModelIndex src = m_proxy->mapToSource(idx);
        if (!src.isValid())
            continue;
        ++s.itemCount;
        if (m_model->isGroup(src)) {
            const app_catalog::AppGroup g = m_model->groupForIndex(src);
            if (!s.valid) {
                s.valid = true;
                s.isGroup = true;
                s.label = g.displayName;
                s.subtitle = g.subtitle;
                s.icon = app_catalog::iconForGroup(g);
                s.primary = g.members.isEmpty() ? ProcInfo{} : g.members.first();
            }
            if (g.netBlocked) s.netBlocked = true;
            if (g.limited) s.limited = true;
            for (const ProcInfo &p : g.members) {
                if (!seenPids.contains(p.pid)) {
                    seenPids.insert(p.pid);
                    s.targets.append(p);
                    s.cpuPercent += p.cpuPercent;
                    s.rssBytes += p.rssBytes;
                    if (p.state == 'T' || p.state == 't') ++allPausedCount;
                }
            }
        } else {
            const ProcInfo pi = m_model->procForIndex(src);
            if (!s.valid) {
                s.valid = true;
                s.isGroup = false;
                s.label = pi.name;
                s.subtitle = i18n("PID %1", QString::number(pi.pid));
                s.icon = src.data(Qt::DecorationRole).value<QIcon>();
                s.primary = pi;
            }
            if (src.data(AppGroupModel::NetBlockedRole).toBool()) s.netBlocked = true;
            if (src.data(AppGroupModel::LimitedRole).toBool()) s.limited = true;
            if (!seenPids.contains(pi.pid)) {
                seenPids.insert(pi.pid);
                s.targets.append(pi);
                s.cpuPercent += pi.cpuPercent;
                s.rssBytes += pi.rssBytes;
                if (pi.state == 'T' || pi.state == 't') ++allPausedCount;
            }
        }
    }

    if (s.itemCount > 1) {
        s.isGroup = true;
        s.label = i18n("%1 selecionados", s.itemCount);
        s.icon = ic("applications-other");
    }
    s.paused = (!s.targets.isEmpty() && allPausedCount == s.targets.size());
    return s;
}

void AppsPanel::updateActionBar()
{
    const auto s = currentSelection();
    const bool en = s.valid && s.primary.pid > 0;
    m_btnFocus->setEnabled(en);
    m_btnPause->setEnabled(en);
    m_btnNet->setEnabled(en);
    m_btnLimit->setEnabled(en);
    m_btnClose->setEnabled(en);
    m_btnKill->setEnabled(en);
    m_btnMore->setEnabled(en);

    if (!en) {
        m_selIcon->clear();
        m_selTitle->setText(i18n("Selecione um aplicativo acima"));
        m_selMeta->setText(i18n("Clique em qualquer aplicativo para focar, pausar, cortar a rede, limitar ou encerrar."));
        m_btnPause->setIcon(ic("media-playback-pause"));
        m_btnPause->setText(i18n("Pausar"));
        m_btnNet->setIcon(ic("network-disconnect"));
        m_btnNet->setText(i18n("Cortar rede"));
        return;
    }

    static const KFormat fmt;
    m_selIcon->setPixmap(s.icon.pixmap(28, 28));
    m_selTitle->setText(s.label);

    QStringList meta;
    if (s.isGroup) {
        meta << (s.targets.size() == 1 ? i18n("1 processo") : i18n("%1 processos", s.targets.size()));
    } else {
        meta << i18n("PID %1", QString::number(s.primary.pid));
    }
    meta << fmt.formatByteSize(s.rssBytes, 1);
    meta << i18n("CPU %1%", QLocale().toString(s.cpuPercent, 'f', 1));
    if (s.paused) meta << i18n("Pausado");
    if (s.netBlocked) meta << i18n("Sem internet");
    if (s.limited) meta << i18n("Limitado");
    m_selMeta->setText(meta.join(QStringLiteral(" · ")));

    m_btnPause->setIcon(s.paused ? ic("media-playback-start") : ic("media-playback-pause"));
    m_btnPause->setText(s.paused ? i18n("Retomar") : i18n("Pausar"));

    m_btnNet->setIcon(s.netBlocked ? ic("network-connect") : ic("network-disconnect"));
    m_btnNet->setText(s.netBlocked ? i18n("Restabelecer rede") : i18n("Cortar rede"));
}

void AppsPanel::buildMoreMenu()
{
    m_moreMenu->clear();
    const auto s = currentSelection();
    if (!s.valid || s.primary.pid <= 0)
        return;

    connect(m_moreMenu->addAction(ic("document-properties"), i18n("Propriedades...")),
            &QAction::triggered, this, [this, p = s.primary]() { Q_EMIT propertiesRequested(p); });
    connect(m_moreMenu->addAction(ic("view-list-tree"), i18n("Ver na aba Processos")),
            &QAction::triggered, this, [this, pid = s.primary.pid]() { Q_EMIT goToProcessRequested(pid); });
    m_moreMenu->addSeparator();

    auto *prioMenu = m_moreMenu->addMenu(i18n("Prioridade"));
    struct { QString label; int nice; } prios[] = {
        {i18n("Alta (nice -10)"), -10},
        {i18n("Acima do normal (nice -5)"), -5},
        {i18n("Normal (nice 0)"), 0},
        {i18n("Abaixo do normal (nice 5)"), 5},
        {i18n("Ociosa (nice 19)"), 19},
    };
    for (const auto &pr : prios) {
        auto *a = prioMenu->addAction(pr.label);
        a->setCheckable(true);
        a->setChecked(s.primary.nice == pr.nice);
        connect(a, &QAction::triggered, this,
                [this, lbl = s.label, tgts = s.targets, n = pr.nice]() {
                    Q_EMIT setPriorityRequested(lbl, tgts, n);
                });
    }

    if (s.limited) {
        connect(m_moreMenu->addAction(i18n("Remover limites (cgroup)")),
                &QAction::triggered, this, [this, lbl = s.label, tgts = s.targets]() {
                    Q_EMIT releaseLimitsRequested(lbl, tgts);
                });
    }

    auto *winMenu = m_moreMenu->addMenu(i18n("Janela"));
    QList<int> pids;
    for (const ProcInfo &p : s.targets) pids.append(p.pid);
    connect(winMenu->addAction(i18n("Trazer para frente")), &QAction::triggered,
            this, [this, pids]() { Q_EMIT focusWindowRequested(pids); });
    connect(winMenu->addAction(i18n("Minimizar")), &QAction::triggered,
            this, [this, pids]() { Q_EMIT minimizeWindowRequested(pids); });
    connect(winMenu->addAction(i18n("Fechar janela")), &QAction::triggered,
            this, [this, pids]() { Q_EMIT closeWindowRequested(pids); });

    m_moreMenu->addSeparator();
    connect(m_moreMenu->addAction(ic("edit-find"), i18n("Scanner de memória...")),
            &QAction::triggered, this, [this, p = s.primary]() { Q_EMIT scannerRequested(p); });
    connect(m_moreMenu->addAction(ic("document-open-folder"), i18n("Abrir local do arquivo")),
            &QAction::triggered, this, [this, p = s.primary]() { Q_EMIT openLocationRequested(p); });
}

void AppsPanel::showContextMenu(const QPoint &pos)
{
    const auto s = currentSelection();
    if (!s.valid || s.primary.pid <= 0)
        return;

    QMenu menu(this);
    menu.addSection(s.isGroup
                        ? i18n("%1 (%2 processo(s))", s.label, s.targets.size())
                        : i18n("%1 (PID %2)", s.label, QString::number(s.primary.pid)));

    QList<int> pids;
    for (const ProcInfo &p : s.targets) pids.append(p.pid);

    connect(menu.addAction(ic("go-top"), i18n("Trazer janela para frente")), &QAction::triggered,
            this, [this, pids]() { Q_EMIT focusWindowRequested(pids); });
    connect(menu.addAction(s.paused ? ic("media-playback-start") : ic("media-playback-pause"),
                           s.paused ? i18n("Retomar aplicativo") : i18n("Pausar aplicativo")),
            &QAction::triggered, this, [this, s]() { Q_EMIT pauseToggleRequested(s.label, s.targets, !s.paused); });
    connect(menu.addAction(s.netBlocked ? ic("network-connect") : ic("network-disconnect"),
                           s.netBlocked ? i18n("Restabelecer rede") : i18n("Cortar rede (sem internet)")),
            &QAction::triggered, this, [this, s]() { Q_EMIT netBlockRequested(s.label, s.targets, !s.netBlocked); });
    connect(menu.addAction(ic("configure"), i18n("Limitar recursos (cgroup)...")),
            &QAction::triggered, this, [this, s]() { Q_EMIT limitResourcesRequested(s.label, s.targets); });
    if (s.limited) {
        connect(menu.addAction(i18n("Remover limites (cgroup)")),
                &QAction::triggered, this, [this, s]() { Q_EMIT releaseLimitsRequested(s.label, s.targets); });
    }

    menu.addSeparator();
    connect(menu.addAction(ic("window-close"), i18n("Fechar")), &QAction::triggered,
            this, [this, s]() { Q_EMIT closeTargetsRequested(s.label, s.targets, false); });
    connect(menu.addAction(ic("process-stop"), i18n("Forçar encerramento")), &QAction::triggered,
            this, [this, s]() { Q_EMIT closeTargetsRequested(s.label, s.targets, true); });

    menu.addSeparator();
    if (s.isGroup) {
        const QModelIndex col0 = m_tree->currentIndex().siblingAtColumn(0);
        const bool exp = m_tree->isExpanded(col0);
        connect(menu.addAction(exp ? i18n("Recolher subprocessos") : i18n("Expandir subprocessos")),
                &QAction::triggered, this, [this, col0, exp]() { m_tree->setExpanded(col0, !exp); });
    }
    connect(menu.addAction(ic("document-properties"), i18n("Propriedades...")), &QAction::triggered,
            this, [this, p = s.primary]() { Q_EMIT propertiesRequested(p); });
    connect(menu.addAction(ic("view-list-tree"), i18n("Ver na aba Processos")), &QAction::triggered,
            this, [this, pid = s.primary.pid]() { Q_EMIT goToProcessRequested(pid); });
    connect(menu.addAction(ic("edit-find"), i18n("Scanner de memória...")), &QAction::triggered,
            this, [this, p = s.primary]() { Q_EMIT scannerRequested(p); });
    connect(menu.addAction(ic("document-open-folder"), i18n("Abrir local do arquivo")), &QAction::triggered,
            this, [this, p = s.primary]() { Q_EMIT openLocationRequested(p); });

    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}
