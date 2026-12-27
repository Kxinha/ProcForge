// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AppCatalog.h"
#include "ProcessIcons.h"

#include <KLocalizedString>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <algorithm>

namespace {

using app_catalog::Category;
using app_catalog::DesktopApp;

QList<DesktopApp>       g_apps;
QHash<QString, int>     g_byId;        // desktopId lower -> índice em g_apps
QHash<QString, int>     g_byShortId;   // último segmento após '.' -> índice
QHash<QString, int>     g_byBin;       // execBin lower -> índice
QHash<QString, int>     g_byWmClass;   // StartupWMClass lower -> índice
bool                    g_loaded = false;

QString preferredLocale()
{
    const QStringList langs = KLocalizedString::languages();
    if (!langs.isEmpty() && !langs.first().isEmpty())
        return langs.first();
    return QLocale().name();
}

// Extrai o basename do executável a partir da linha Exec= de um .desktop.
QString extractExecBin(const QString &execLine, QString *flatpakIdOut = nullptr)
{
    QString s = execLine.trimmed();
    QStringList toks;
    QString cur;
    bool inQuotes = false;
    QChar quoteChar;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (inQuotes) {
            if (c == quoteChar) inQuotes = false;
            else cur.append(c);
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            inQuotes = true;
            quoteChar = c;
        } else if (c.isSpace()) {
            if (!cur.isEmpty()) { toks.append(cur); cur.clear(); }
        } else {
            cur.append(c);
        }
    }
    if (!cur.isEmpty()) toks.append(cur);

    for (int i = 0; i < toks.size(); ++i) {
        const QString &t = toks.at(i);
        if (t == QLatin1String("env") || t.contains(QLatin1Char('=')))
            continue;
        const QString base = t.section(QLatin1Char('/'), -1);
        if (base == QLatin1String("flatpak") && i + 1 < toks.size() && toks.at(i + 1) == QLatin1String("run")) {
            for (int j = i + 2; j < toks.size(); ++j) {
                if (!toks.at(j).startsWith(QLatin1Char('-')) && !toks.at(j).startsWith(QLatin1Char('%'))) {
                    if (flatpakIdOut) *flatpakIdOut = toks.at(j);
                    return toks.at(j).section(QLatin1Char('.'), -1).toLower();
                }
            }
        }
        return base.toLower();
    }
    return {};
}

// Pontua qual entrada .desktop deve vencer em colisão de chave (apps visíveis > NoDisplay).
bool betterDesktopCandidate(const DesktopApp &cand, const DesktopApp &existing)
{
    if (cand.noDisplay != existing.noDisplay)
        return !cand.noDisplay;
    if (cand.terminal != existing.terminal)
        return !cand.terminal;
    return cand.iconName.size() > existing.iconName.size();
}

void indexKey(QHash<QString, int> &map, const QString &key, int idx)
{
    if (key.isEmpty())
        return;
    auto it = map.constFind(key);
    if (it == map.constEnd() || betterDesktopCandidate(g_apps.at(idx), g_apps.at(*it)))
        map.insert(key, idx);
}

void ensureDesktopCatalog()
{
    if (g_loaded)
        return;
    g_loaded = true;

    const QString loc = preferredLocale();               // ex.: "pt_BR"
    const QString langShort = loc.section(QLatin1Char('_'), 0, 0); // ex.: "pt"
    const QString nameLocKey = QStringLiteral("Name[") + loc + QLatin1Char(']');
    const QString nameShortKey = QStringLiteral("Name[") + langShort + QLatin1Char(']');
    const QString genLocKey = QStringLiteral("GenericName[") + loc + QLatin1Char(']');
    const QString genShortKey = QStringLiteral("GenericName[") + langShort + QLatin1Char(']');

    QStringList dirs = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("applications"),
        QStandardPaths::LocateDirectory);
    // Garante Flatpak e Snap mesmo que XDG_DATA_DIRS esteja mínimo.
    const QStringList extras = {
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/snapd/desktop/applications"),
    };
    for (const QString &d : extras)
        if (QDir(d).exists() && !dirs.contains(d))
            dirs.append(d);

    QSet<QString> seenFiles;
    for (const QString &dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList(
            {QStringLiteral("*.desktop")}, QDir::Files);
        for (const QFileInfo &fi : files) {
            const QString id = fi.completeBaseName();
            if (seenFiles.contains(id.toLower()))
                continue;
            seenFiles.insert(id.toLower());

            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            QTextStream ts(&f);
            bool inEntry = false;
            QString type, nameDef, nameLoc, nameShort, genDef, genLoc, genShort;
            QString execLine, icon, wmClass;
            bool noDisplay = false, hidden = false, terminal = false;

            while (!ts.atEnd()) {
                const QString line = ts.readLine();
                if (line.startsWith(QLatin1Char('['))) {
                    inEntry = (line == QLatin1String("[Desktop Entry]"));
                    continue;
                }
                if (!inEntry || line.isEmpty() || line.startsWith(QLatin1Char('#')))
                    continue;
                const int eq = line.indexOf(QLatin1Char('='));
                if (eq <= 0)
                    continue;
                const QString k = line.left(eq).trimmed();
                const QString v = line.mid(eq + 1).trimmed();
                if (k == QLatin1String("Type")) type = v;
                else if (k == QLatin1String("Name")) nameDef = v;
                else if (k == nameLocKey) nameLoc = v;
                else if (k == nameShortKey) nameShort = v;
                else if (k == QLatin1String("GenericName")) genDef = v;
                else if (k == genLocKey) genLoc = v;
                else if (k == genShortKey) genShort = v;
                else if (k == QLatin1String("Exec")) execLine = v;
                else if (k == QLatin1String("Icon")) icon = v;
                else if (k == QLatin1String("StartupWMClass")) wmClass = v;
                else if (k == QLatin1String("NoDisplay")) noDisplay = (v.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
                else if (k == QLatin1String("Hidden")) hidden = (v.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
                else if (k == QLatin1String("Terminal")) terminal = (v.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
            }
            if (hidden || (!type.isEmpty() && type != QLatin1String("Application")))
                continue;
            const QString finalName = !nameLoc.isEmpty() ? nameLoc
                                    : (!nameShort.isEmpty() ? nameShort : nameDef);
            if (finalName.isEmpty())
                continue;

            QString flatpakId;
            DesktopApp app;
            app.id = id;
            app.name = finalName;
            app.genericName = !genLoc.isEmpty() ? genLoc : (!genShort.isEmpty() ? genShort : genDef);
            app.iconName = icon;
            app.execBin = extractExecBin(execLine, &flatpakId);
            app.startupWmClass = wmClass.toLower();
            app.noDisplay = noDisplay;
            app.terminal = terminal;

            const int idx = g_apps.size();
            g_apps.append(app);

            const QString idLow = id.toLower();
            indexKey(g_byId, idLow, idx);
            if (!flatpakId.isEmpty())
                indexKey(g_byId, flatpakId.toLower(), idx);
            if (idLow.contains(QLatin1Char('.'))) {
                const QString tail = idLow.section(QLatin1Char('.'), -1);
                if (tail.size() >= 3 && tail != QLatin1String("desktop") && tail != QLatin1String("app"))
                    indexKey(g_byShortId, tail, idx);
            }
            // Não indexa wrappers genéricos como binário do app.
            static const QSet<QString> genericWrappers = {
                QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("zsh"),
                QStringLiteral("fish"), QStringLiteral("python"), QStringLiteral("python3"),
                QStringLiteral("node"), QStringLiteral("java"), QStringLiteral("perl"),
                QStringLiteral("ruby"), QStringLiteral("flatpak"), QStringLiteral("snap"),
                QStringLiteral("xdg-open"), QStringLiteral("gio"), QStringLiteral("gtk-launch"),
                QStringLiteral("env"), QStringLiteral("wine"), QStringLiteral("wine64"),
                QStringLiteral("electron"), QStringLiteral("kstart"), QStringLiteral("kstart5"),
            };
            if (!app.execBin.isEmpty() && !genericWrappers.contains(app.execBin)) {
                indexKey(g_byBin, app.execBin, idx);
                // Também indexa sem sufixo -stable / -bin / -wrapper (ex.: google-chrome-stable -> chrome)
                for (const QString &suf : {QStringLiteral("-stable"), QStringLiteral("-bin"),
                                           QStringLiteral("-wrapper"), QStringLiteral("-browser")}) {
                    if (app.execBin.endsWith(suf) && app.execBin.size() > suf.size() + 2)
                        indexKey(g_byBin, app.execBin.chopped(suf.size()), idx);
                }
            }
            if (!app.startupWmClass.isEmpty() && !genericWrappers.contains(app.startupWmClass))
                indexKey(g_byWmClass, app.startupWmClass, idx);
        }
    }
}

// Processos auxiliares de sessão/desktop que vivem em app.slice ou user@UID.service,
// mas são infraestrutura em segundo plano — não "aplicativos abertos".
bool isSessionInfraName(const QString &nameLow)
{
    static const QSet<QString> infra = {
        QStringLiteral("systemd"), QStringLiteral("dbus-broker"), QStringLiteral("dbus-broker-launcher"),
        QStringLiteral("dbus-daemon"), QStringLiteral("pipewire"), QStringLiteral("pipewire-pulse"),
        QStringLiteral("wireplumber"), QStringLiteral("pulseaudio"),
        QStringLiteral("plasmashell"), QStringLiteral("kwin_wayland"), QStringLiteral("kwin_wayland_wrapper"),
        QStringLiteral("kwin_x11"), QStringLiteral("ksmserver"), QStringLiteral("kded6"), QStringLiteral("kded5"),
        QStringLiteral("startplasma-wayland"), QStringLiteral("startplasma-x11"),
        QStringLiteral("gnome-shell"), QStringLiteral("mutter"), QStringLiteral("gsd-"),
        QStringLiteral("xdg-desktop-portal"), QStringLiteral("xdg-desktop-portal-kde"),
        QStringLiteral("xdg-desktop-portal-gtk"), QStringLiteral("xdg-desktop-portal-gnome"),
        QStringLiteral("xdg-document-portal"), QStringLiteral("xdg-permission-store"),
        QStringLiteral("at-spi-bus-launcher"), QStringLiteral("at-spi2-registryd"),
        QStringLiteral("gnome-keyring-daemon"), QStringLiteral("kwalletd6"), QStringLiteral("kwalletd5"),
        QStringLiteral("flatpak-session-helper"), QStringLiteral("flatpak-portal"),
        QStringLiteral("gvfsd"), QStringLiteral("gvfsd-fuse"), QStringLiteral("gvfsd-metadata"),
        QStringLiteral("dconf-service"), QStringLiteral("baloo_file"), QStringLiteral("baloorunner"),
        QStringLiteral("kactivitymanagerd"), QStringLiteral("org_kde_powerdevil"),
        QStringLiteral("polkit-kde-authentication-agent-1"), QStringLiteral("polkit-gnome-authentication-agent-1"),
        QStringLiteral("xwayland"), QStringLiteral("xembedsniproxy"), QStringLiteral("gmenudbusmenuproxy"),
        QStringLiteral("kglobalacceld"), QStringLiteral("ksecretd"), QStringLiteral("kscreen_backend_launcher"),
        QStringLiteral("kdeconnectd"), QStringLiteral("fcitx5"), QStringLiteral("ibus-daemon"),
    };
    if (infra.contains(nameLow))
        return true;
    return nameLow.startsWith(QLatin1String("xdg-desktop-portal"))
        || nameLow.startsWith(QLatin1String("at-spi"))
        || nameLow.startsWith(QLatin1String("gvfsd"))
        || nameLow.startsWith(QLatin1String("gsd-"))
        || nameLow.startsWith(QLatin1String("flatpak-"))
        || nameLow.startsWith(QLatin1String("plasma-"))
        || nameLow.contains(QLatin1String("org.a11y.atspi"))
        || nameLow.contains(QLatin1String("portal"));
}

// Binário canônico do processo (prioriza /proc/<pid>/exe, depois argv0, depois comm).
QString canonicalBinary(const ProcInfo &p)
{
    if (!p.exePath.isEmpty()) {
        const QString base = p.exePath.section(QLatin1Char('/'), -1);
        if (!base.isEmpty())
            return base;
    }
    QString a0 = p.cmdline.section(QLatin1Char(' '), 0, 0).trimmed();
    if (!a0.isEmpty()) {
        a0 = a0.section(QLatin1Char('/'), -1);
        if (a0.startsWith(QLatin1Char('-'))) a0 = a0.mid(1);
        if (!a0.isEmpty())
            return a0;
    }
    return p.name;
}

// Subprocessos auxiliares de navegadores/Electron/Wine nunca devem abrir um grupo separado
// nem roubar o título de processo principal.
bool isSubprocessHelper(const ProcInfo &p)
{
    const QString &cmd = p.cmdline;
    if (cmd.contains(QLatin1String("--type=renderer"))
        || cmd.contains(QLatin1String("--type=gpu-process"))
        || cmd.contains(QLatin1String("--type=utility"))
        || cmd.contains(QLatin1String("--type=zygote"))
        || cmd.contains(QLatin1String("--type=crashpad"))
        || cmd.contains(QLatin1String("--type=broker"))
        || cmd.contains(QLatin1String("--type=ppapi"))
        || cmd.contains(QLatin1String("-contentproc"))
        || cmd.contains(QLatin1String("chrome_crashpad_handler")))
        return true;

    const QString n = p.name.toLower();
    return n == QLatin1String("isolated web co")
        || n == QLatin1String("web content")
        || n == QLatin1String("webextensions")
        || n == QLatin1String("privileged cont")
        || n == QLatin1String("rdd process")
        || n == QLatin1String("socket process")
        || n == QLatin1String("utility process")
        || n == QLatin1String("crashhelper")
        || n == QLatin1String("chrome_crashpad")
        || n == QLatin1String("nacl_helper")
        || n == QLatin1String("cat")
        || n == QLatin1String("tee");
}

// Detecta nome amigável se o processo for um AppImage.
QString detectAppImageName(const ProcInfo &p)
{
    auto cleanName = [](QString s) -> QString {
        if (s.endsWith(QLatin1String(".appimage"), Qt::CaseInsensitive))
            s.chop(9);
        // Remove sufixos de versão/arquitetura comuns (-1.2.3-x86_64).
        static const QRegularExpression re(QStringLiteral("[-_](?:v?\\d+(?:\\.\\d+)*|x86_64|amd64|linux).*$"),
                                           QRegularExpression::CaseInsensitiveOption);
        QString trimmed = s;
        trimmed.remove(re);
        return trimmed.size() >= 2 ? trimmed : s;
    };
    const QString a0 = p.cmdline.section(QLatin1Char(' '), 0, 0);
    if (a0.endsWith(QLatin1String(".appimage"), Qt::CaseInsensitive))
        return cleanName(a0.section(QLatin1Char('/'), -1));
    if (p.exePath.contains(QLatin1String("/.mount_"))) {
        const QString seg = p.exePath.section(QLatin1String("/.mount_"), 1, 1).section(QLatin1Char('/'), 0, 0);
        if (seg.size() > 6)
            return cleanName(seg.left(seg.size() - 6)); // remove 6 chars aleatórios do mount
    }
    return {};
}

// Detecta um executável Windows rodando via Wine/Proton (ignora daemons internos do Wine).
QString detectWineExeName(const ProcInfo &p)
{
    const QString first = p.cmdline.section(QLatin1Char(' '), 0, 0).trimmed();
    QString exe;
    if (first.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) {
        exe = first;
    } else if (p.name.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) {
        exe = p.name;
    } else {
        return {};
    }
    exe = exe.section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
    const QString low = exe.toLower();
    static const QSet<QString> wineDaemons = {
        QStringLiteral("services.exe"), QStringLiteral("winedevice.exe"),
        QStringLiteral("plugplay.exe"), QStringLiteral("svchost.exe"),
        QStringLiteral("rpcss.exe"), QStringLiteral("explorer.exe"),
        QStringLiteral("tabtip.exe"), QStringLiteral("conhost.exe"),
        QStringLiteral("start.exe"), QStringLiteral("wineboot.exe"),
        QStringLiteral("rundll32.exe"), QStringLiteral("msiexec.exe"),
    };
    if (wineDaemons.contains(low))
        return {};
    return exe.chopped(4); // sem ".exe"
}

// Formata um identificador técnico (ex.: "google-chrome", "org.telegram.desktop") de forma humana.
QString prettifyId(QString id)
{
    if (id.contains(QLatin1Char('.'))) {
        // Ex.: "com.google.Chrome" -> "Chrome", "org.telegram.desktop" -> "Telegram"
        const QStringList parts = id.split(QLatin1Char('.'), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            QString pick = parts.last();
            if ((pick.compare(QLatin1String("desktop"), Qt::CaseInsensitive) == 0
                 || pick.compare(QLatin1String("gui"), Qt::CaseInsensitive) == 0
                 || pick.compare(QLatin1String("client"), Qt::CaseInsensitive) == 0
                 || pick.compare(QLatin1String("app"), Qt::CaseInsensitive) == 0)
                && parts.size() >= 3) {
                pick = parts.at(parts.size() - 2);
            }
            id = pick;
        }
    }
    id.replace(QLatin1Char('-'), QLatin1Char(' '));
    id.replace(QLatin1Char('_'), QLatin1Char(' '));
    id = id.trimmed();
    if (!id.isEmpty() && id.at(0).isLower())
        id[0] = id.at(0).toUpper();
    return id;
}

// Resolve DesktopApp tentando variações comuns (id completo, sem prefixos, alias de binário).
const DesktopApp *resolveDesktop(const QString &candidate)
{
    ensureDesktopCatalog();
    if (candidate.isEmpty())
        return nullptr;
    const QString low = candidate.toLower();

    auto lookup = [](const QString &k) -> const DesktopApp * {
        if (auto it = g_byId.constFind(k); it != g_byId.constEnd())
            return &g_apps.at(*it);
        if (auto it = g_byBin.constFind(k); it != g_byBin.constEnd())
            return &g_apps.at(*it);
        if (auto it = g_byWmClass.constFind(k); it != g_byWmClass.constEnd())
            return &g_apps.at(*it);
        return nullptr;
    };

    if (const DesktopApp *d = lookup(low))
        return d;

    // Ex.: "chrome" -> "google-chrome"; "code-oss" -> "code"; "firefox-bin" -> "firefox"
    static const QHash<QString, QString> aliases = {
        {QStringLiteral("chrome"),            QStringLiteral("google-chrome")},
        {QStringLiteral("com.google.chrome"), QStringLiteral("google-chrome")},
        {QStringLiteral("chromium-browser"),  QStringLiteral("chromium")},
        {QStringLiteral("firefox-bin"),       QStringLiteral("firefox")},
        {QStringLiteral("firefox-esr"),       QStringLiteral("firefox")},
        {QStringLiteral("brave"),             QStringLiteral("brave-browser")},
        {QStringLiteral("vivaldi-bin"),       QStringLiteral("vivaldi-stable")},
        {QStringLiteral("telegram"),          QStringLiteral("org.telegram.desktop")},
        {QStringLiteral("telegram-desktop"),  QStringLiteral("org.telegram.desktop")},
        {QStringLiteral("dolphin"),           QStringLiteral("org.kde.dolphin")},
        {QStringLiteral("konsole"),           QStringLiteral("org.kde.konsole")},
        {QStringLiteral("kate"),              QStringLiteral("org.kde.kate")},
        {QStringLiteral("okular"),            QStringLiteral("org.kde.okular")},
        {QStringLiteral("gwenview"),          QStringLiteral("org.kde.gwenview")},
        {QStringLiteral("spectacle"),         QStringLiteral("org.kde.spectacle")},
        {QStringLiteral("ark"),               QStringLiteral("org.kde.ark")},
        {QStringLiteral("kcalc"),             QStringLiteral("org.kde.kcalc")},
        {QStringLiteral("systemsettings"),    QStringLiteral("systemsettings")},
        {QStringLiteral("procforge"),         QStringLiteral("org.procforge.procforge")},
        {QStringLiteral("vesktop"),           QStringLiteral("vesktop")},
        {QStringLiteral("steamwebhelper"),    QStringLiteral("steam")},
        {QStringLiteral("steam"),             QStringLiteral("steam")},
        {QStringLiteral("discord"),           QStringLiteral("discord")},
        {QStringLiteral("spotify"),           QStringLiteral("spotify")},
        {QStringLiteral("obs"),               QStringLiteral("com.obsproject.studio")},
        {QStringLiteral("code"),              QStringLiteral("code")},
        {QStringLiteral("codium"),            QStringLiteral("codium")},
    };
    if (auto ait = aliases.constFind(low); ait != aliases.constEnd())
        if (const DesktopApp *d = lookup(*ait))
            return d;

    // Tenta pelo último segmento de um reverse-DNS (ex.: com.google.Chrome -> chrome)
    if (low.contains(QLatin1Char('.'))) {
        const QString tail = low.section(QLatin1Char('.'), -1);
        if (auto ait = aliases.constFind(tail); ait != aliases.constEnd())
            if (const DesktopApp *d = lookup(*ait))
                return d;
        if (const DesktopApp *d = lookup(tail))
            return d;
        if (auto sit = g_byShortId.constFind(tail); sit != g_byShortId.constEnd())
            return &g_apps.at(*sit);
    }

    if (auto sit = g_byShortId.constFind(low); sit != g_byShortId.constEnd())
        return &g_apps.at(*sit);

    return nullptr;
}

// Identidade calculada para um único processo antes da herança na árvore.
struct Match {
    bool     matched = false;
    bool     strongApp = false;      // tem certeza que é um app interativo
    bool     matchedDesktop = false; // casou com uma entrada .desktop real
    bool     isWineApp = false;      // executável .exe (não mesclar no Steam pai)
    QString  key;
    QString  displayName;
    QString  subtitle;
    QString  iconName;
    Category category = Category::Background;
};

Match matchSelf(const ProcInfo &p, quint32 myUid)
{
    Match m;
    if (p.kernel || p.uid != myUid) {
        m.matched = true;
        m.category = Category::System;
        if (p.kernel) {
            m.key = QStringLiteral("sys:kernel");
            m.displayName = i18n("Threads do kernel");
            m.subtitle = i18n("Sistema operacional");
            m.iconName = QStringLiteral("applications-system");
        } else {
            const QString bin = canonicalBinary(p).toLower();
            m.key = QStringLiteral("sys:") + p.user + QLatin1Char(':') + bin;
            m.displayName = p.name;
            m.subtitle = i18n("Sistema (%1)", p.user);
        }
        return m;
    }

    const QString bin = canonicalBinary(p);
    const QString binLow = bin.toLower();
    const QString nameLow = p.name.toLower();

    // 1) Infraestrutura da sessão (plasmashell, kwin, pipewire, portais...)
    if (isSessionInfraName(binLow) || isSessionInfraName(nameLow)) {
        m.matched = true;
        m.category = Category::Background;
        m.key = QStringLiteral("bg:") + binLow;
        m.displayName = bin;
        m.subtitle = i18n("Serviço da área de trabalho");
        return m;
    }

    // 2) Analisa cgroup v2 do systemd (sinal mais confiável no Linux moderno)
    bool inAppSlice = false;
    const QString cgAppId = app_catalog::extractCgroupAppId(p.cgroup, &inAppSlice);
    if (!cgAppId.isEmpty() && !isSessionInfraName(cgAppId.toLower())) {
        if (const DesktopApp *d = resolveDesktop(cgAppId)) {
            if (!d->noDisplay) {
                m.matched = true;
                m.strongApp = true;
                m.matchedDesktop = true;
                m.category = Category::Application;
                m.key = QStringLiteral("app:") + d->id.toLower();
                m.displayName = d->name;
                m.subtitle = d->genericName;
                m.iconName = d->iconName;
                return m;
            }
        }
        // Também tenta resolver pelo binário real dentro do scope (ex.: app-com.google.Chrome-1595.scope
        // rodando /opt/google/chrome/chrome onde só google-chrome.desktop existe).
        if (!isSubprocessHelper(p)) {
            if (const DesktopApp *d = resolveDesktop(binLow)) {
                if (!d->noDisplay) {
                    m.matched = true;
                    m.strongApp = true;
                    m.matchedDesktop = true;
                    m.category = Category::Application;
                    m.key = QStringLiteral("app:") + d->id.toLower();
                    m.displayName = d->name;
                    m.subtitle = d->genericName;
                    m.iconName = d->iconName;
                    return m;
                }
            }
        }
        if (inAppSlice) {
            m.matched = true;
            m.strongApp = true;
            m.category = Category::Application;
            // Normaliza chave para juntar scope e service do mesmo app (ex.: vesktop).
            const QString norm = cgAppId.toLower();
            m.key = QStringLiteral("app:") + norm;
            m.displayName = prettifyId(cgAppId);
            return m;
        }
    }

    // 3) Wine / Proton: jogos e programas .exe
    const QString wineApp = detectWineExeName(p);
    if (!wineApp.isEmpty()) {
        m.matched = true;
        m.strongApp = true;
        m.isWineApp = true;
        m.category = Category::Application;
        m.key = QStringLiteral("wine:") + wineApp.toLower();
        m.displayName = wineApp;
        m.subtitle = i18n("Aplicativo Windows (Wine/Proton)");
        m.iconName = QStringLiteral("applications-games");
        return m;
    }

    // 4) AppImage
    const QString appImg = detectAppImageName(p);
    if (!appImg.isEmpty()) {
        m.matched = true;
        m.strongApp = true;
        m.category = Category::Application;
        m.key = QStringLiteral("appimage:") + appImg.toLower();
        m.displayName = appImg;
        m.subtitle = QStringLiteral("AppImage");
        return m;
    }

    // 5) Correspondência direta com .desktop gráfico (ex.: app aberto pelo terminal)
    if (!isSubprocessHelper(p)) {
        const DesktopApp *d = resolveDesktop(binLow);
        if (!d && nameLow != binLow)
            d = resolveDesktop(nameLow);
        if (d && !d->noDisplay && !d->terminal) {
            m.matched = true;
            m.strongApp = true;
            m.matchedDesktop = true;
            m.category = Category::Application;
            m.key = QStringLiteral("app:") + d->id.toLower();
            m.displayName = d->name;
            m.subtitle = d->genericName;
            m.iconName = d->iconName;
            return m;
        }
    }

    // 6) Serviço de usuário explícito no systemd (ex.: trayplay.service, espectadores.service)
    if (p.cgroup.contains(QLatin1String(".service"))) {
        const QString last = p.cgroup.section(QLatin1Char('/'), -1);
        if (last.endsWith(QLatin1String(".service"))
            && !last.startsWith(QLatin1String("user@"))
            && !last.startsWith(QLatin1String("app-"))) {
            QString svc = app_catalog::unescapeSystemd(last.chopped(8));
            // Ex.: "plasma-dolphin" pode ser um app real!
            if (svc.startsWith(QLatin1String("plasma-"))) {
                const QString rest = svc.mid(7);
                if (const DesktopApp *d = resolveDesktop(rest); d && !d->noDisplay) {
                    m.matched = true;
                    m.strongApp = true;
                    m.matchedDesktop = true;
                    m.category = Category::Application;
                    m.key = QStringLiteral("app:") + d->id.toLower();
                    m.displayName = d->name;
                    m.subtitle = d->genericName;
                    m.iconName = d->iconName;
                    return m;
                }
            }
            m.matched = true;
            m.category = Category::Background;
            m.key = QStringLiteral("svc:") + svc.toLower();
            m.displayName = prettifyId(svc);
            m.subtitle = i18n("Serviço em segundo plano");
            return m;
        }
    }

    return m; // não casou sozinho: poderá herdar do pai
}

} // namespace

namespace app_catalog {

QString unescapeSystemd(const QString &s)
{
    if (!s.contains(QLatin1String("\\x")))
        return s;
    QByteArray out;
    const QByteArray raw = s.toUtf8();
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 3 < raw.size() && raw[i + 1] == 'x') {
            bool ok = false;
            const int v = QByteArray(raw.constData() + i + 2, 2).toInt(&ok, 16);
            if (ok) {
                out.append(static_cast<char>(v));
                i += 3;
                continue;
            }
        }
        out.append(raw[i]);
    }
    return QString::fromUtf8(out);
}

QString extractCgroupAppId(const QString &cgroup, bool *inAppSlice)
{
    if (inAppSlice) *inAppSlice = false;
    if (cgroup.isEmpty())
        return {};

    const bool appSlice = cgroup.contains(QLatin1String("/app.slice/"));
    if (inAppSlice) *inAppSlice = appSlice;

    const QString unitRaw = cgroup.section(QLatin1Char('/'), -1);
    const QString unit = unescapeSystemd(unitRaw);

    // 1) dbus-:1.1-org.telegram.desktop@0.service
    if (unit.startsWith(QLatin1String("dbus-:"))) {
        const int secondDash = unit.indexOf(QLatin1Char('-'), 6);
        if (secondDash > 0) {
            QString rest = unit.mid(secondDash + 1);
            const int at = rest.indexOf(QLatin1Char('@'));
            if (at > 0) rest = rest.left(at);
            else if (rest.endsWith(QLatin1String(".service"))) rest.chop(8);
            return rest;
        }
    }

    // 2) snap.<pkg>.<app>-<uuid>.scope
    if (unit.startsWith(QLatin1String("snap.")) && unit.endsWith(QLatin1String(".scope"))) {
        const QStringList parts = unit.split(QLatin1Char('.'));
        if (parts.size() >= 2)
            return parts.at(1);
    }

    // 3) app-flatpak-<appId>-<pid>.scope
    if (unit.startsWith(QLatin1String("app-flatpak-"))) {
        QString rest = unit.mid(12);
        static const QRegularExpression tailRe(QStringLiteral("(?:-[0-9a-fA-F]+)?\\.(?:scope|service)$"));
        rest.remove(tailRe);
        if (!rest.isEmpty())
            return rest;
    }

    // 4) app-<id>@<uuid>.service ou app-<id>-<pid>.scope
    if (unit.startsWith(QLatin1String("app-"))) {
        QString rest = unit.mid(4);
        // Remove prefixos comuns de lançador (gnome-, kde-, flatpak-)
        for (const QString &pfx : {QStringLiteral("gnome-"), QStringLiteral("kde-")}) {
            if (rest.startsWith(pfx)) {
                rest = rest.mid(pfx.size());
                break;
            }
        }
        const int at = rest.indexOf(QLatin1Char('@'));
        if (at > 0) {
            rest = rest.left(at);
        } else {
            // Remove -<pid>.scope ou -<hex>.scope ou .scope / .service
            static const QRegularExpression scopeTail(
                QStringLiteral("(?:-[0-9]+|-[0-9a-f]{8,})?\\.(?:scope|service)$"),
                QRegularExpression::CaseInsensitiveOption);
            rest.remove(scopeTail);
        }
        // Evita capturar "dbus-:1.32-..." quando já tratamos acima ou quando veio só o slice
        if (rest.startsWith(QLatin1String("dbus-:")))
            return {};
        return rest;
    }

    return {};
}

QString subProcessRole(const ProcInfo &p, bool isPrimary)
{
    if (isPrimary)
        return i18n("Processo principal");

    const QString &cmd = p.cmdline;
    if (cmd.contains(QLatin1String("--type=gpu-process")))
        return i18n("Processo gráfico (GPU)");
    if (cmd.contains(QLatin1String("--type=renderer")))
        return i18n("Aba / Renderização");
    if (cmd.contains(QLatin1String("--type=zygote")))
        return i18n("Inicializador");
    if (cmd.contains(QLatin1String("--type=crashpad")) || p.name.contains(QLatin1String("crashpad")))
        return i18n("Relatório de falhas");
    if (cmd.contains(QLatin1String("--type=utility"))) {
        if (cmd.contains(QLatin1String("network.mojom")))
            return i18n("Serviço de rede");
        if (cmd.contains(QLatin1String("audio.mojom")))
            return i18n("Serviço de áudio");
        if (cmd.contains(QLatin1String("storage.mojom")))
            return i18n("Armazenamento");
        return i18n("Processo utilitário");
    }

    const QString low = p.name.toLower();
    if (low == QLatin1String("isolated web co") || low == QLatin1String("web content")
        || cmd.contains(QLatin1String("-contentproc")))
        return i18n("Aba da web");
    if (low == QLatin1String("webextensions"))
        return i18n("Extensões");
    if (low == QLatin1String("privileged cont"))
        return i18n("Conteúdo privilegiado");
    if (low == QLatin1String("rdd process"))
        return i18n("Decodificador de mídia");
    if (low == QLatin1String("socket process"))
        return i18n("Processo de rede");
    if (low == QLatin1String("utility process"))
        return i18n("Processo utilitário");
    if (low == QLatin1String("wineserver"))
        return i18n("Servidor Wine");
    if (low == QLatin1String("reaper"))
        return i18n("Monitor Steam");
    if (low.contains(QLatin1String("pressure-vessel")) || low.contains(QLatin1String("srt-bwrap")))
        return i18n("Contêiner Steam");

    return p.name;
}

const DesktopApp *findDesktopApp(const QString &idOrBin)
{
    return resolveDesktop(idOrBin);
}

QIcon iconForGroup(const AppGroup &g)
{
    if (!g.iconName.isEmpty()) {
        if (g.iconName.startsWith(QLatin1Char('/'))) {
            QIcon i(g.iconName);
            if (!i.isNull())
                return i;
        } else {
            QIcon i = QIcon::fromTheme(g.iconName);
            if (!i.isNull())
                return i;
            for (const char *ext : {".png", ".svg", ".xpm"}) {
                const QString px = QStringLiteral("/usr/share/pixmaps/") + g.iconName + QLatin1String(ext);
                if (QFile::exists(px))
                    return QIcon(px);
            }
            for (const char *dir : {"scalable/apps/", "128x128/apps/", "64x64/apps/", "48x48/apps/"}) {
                for (const char *ext : {".svg", ".png"}) {
                    const QString hi = QStringLiteral("/usr/share/icons/hicolor/")
                                     + QLatin1String(dir) + g.iconName + QLatin1String(ext);
                    if (QFile::exists(hi))
                        return QIcon(hi);
                }
            }
        }
    }
    if (!g.members.isEmpty())
        return proc_icons::iconFor(g.members.first());
    return QIcon::fromTheme(QStringLiteral("application-x-executable"));
}

QString friendlyNameForProc(const ProcInfo &p, QIcon *iconOut)
{
    ensureDesktopCatalog();
    const QString cgAppId = extractCgroupAppId(p.cgroup);
    const DesktopApp *d = !cgAppId.isEmpty() ? resolveDesktop(cgAppId) : nullptr;
    if (!d)
        d = resolveDesktop(canonicalBinary(p).toLower());
    if (!d)
        d = resolveDesktop(p.name.toLower());

    if (d && !d->name.isEmpty()) {
        if (iconOut) {
            AppGroup tmp;
            tmp.iconName = d->iconName;
            tmp.members = {p};
            *iconOut = iconForGroup(tmp);
        }
        return d->name;
    }
    if (iconOut)
        *iconOut = proc_icons::iconFor(p);
    return p.name;
}

void scanProcforgeMarkers(QSet<int> *netBlockedPids, QSet<int> *limitedPids)
{
    if (netBlockedPids) netBlockedPids->clear();
    if (limitedPids) limitedPids->clear();

    QDir d(QStringLiteral("/run/procforge"));
    if (!d.exists())
        return;
    const QStringList entries = d.entryList(QDir::Files);
    for (const QString &e : entries) {
        if (e.endsWith(QLatin1String(".netblock"))) {
            bool ok = false;
            const int pid = e.left(e.size() - 9).toInt(&ok);
            if (ok && pid > 0 && netBlockedPids)
                netBlockedPids->insert(pid);
        } else {
            bool ok = false;
            const int pid = e.toInt(&ok);
            if (ok && pid > 0 && limitedPids)
                limitedPids->insert(pid);
        }
    }
}

QList<AppGroup> groupSnapshot(const QList<ProcInfo> &procs,
                              quint32 myUid,
                              const QSet<int> &netBlockedPids,
                              const QSet<int> &limitedPids)
{
    ensureDesktopCatalog();

    QHash<int, const ProcInfo *> byPid;
    byPid.reserve(procs.size());
    for (const ProcInfo &p : procs)
        byPid.insert(p.pid, &p);

    // 1) Classificação direta por processo
    QHash<int, Match> direct;
    direct.reserve(procs.size());
    for (const ProcInfo &p : procs)
        direct.insert(p.pid, matchSelf(p, myUid));

    // 2) Herança na árvore: subprocessos sem identidade própria herdam do ancestral
    //    mais próximo (respeitando limite de profundidade contra ciclos).
    //    Também mescla filhos em app.slice sem .desktop próprio no app pai (ex.: launcher
    //    .service que cria um .scope filho como Golivebypass / Golive gui).
    QHash<int, Match> resolved;
    resolved.reserve(procs.size());
    for (const ProcInfo &p : procs) {
        Match m = direct.value(p.pid);
        const bool helperChild = isSubprocessHelper(p);
        const bool weakScopeChild = m.matched && m.strongApp && !m.matchedDesktop && !m.isWineApp;
        if (!m.matched || helperChild || weakScopeChild) {
            int cur = p.ppid;
            for (int depth = 0; depth < 32 && cur > 1; ++depth) {
                const ProcInfo *parentProc = byPid.value(cur, nullptr);
                if (!parentProc || parentProc->uid != p.uid)
                    break;
                const Match pm = direct.value(cur);
                if (pm.matched && pm.strongApp) {
                    if (!weakScopeChild || pm.key != m.key) {
                        m = pm;
                        break;
                    }
                }
                if (!m.matched && pm.matched && pm.category == Category::Background) {
                    m = pm;
                }
                cur = parentProc->ppid;
            }
        }
        if (!m.matched) {
            const QString bin = canonicalBinary(p);
            m.matched = true;
            m.category = Category::Background;
            m.key = QStringLiteral("bg:") + bin.toLower();
            m.displayName = bin;
            m.subtitle = i18n("Segundo plano");
        }
        resolved.insert(p.pid, m);
    }

    // 2b) Mescla grupos Application sem .desktop distinto que moram no MESMO diretório
    //     privado de executável (ex.: /opt/app/... ou /home/.../app/..., fora de /usr/bin).
    {
        static const QSet<QString> sharedDirs = {
            QStringLiteral("/usr/bin"), QStringLiteral("/bin"), QStringLiteral("/usr/sbin"),
            QStringLiteral("/sbin"), QStringLiteral("/usr/local/bin"), QStringLiteral("/usr/lib"),
        };
        QHash<QString, Match> dirOwner;
        for (const ProcInfo &p : procs) {
            const Match &m = resolved[p.pid];
            if (m.category != Category::Application || m.isWineApp || p.exePath.isEmpty())
                continue;
            const QString dir = QFileInfo(p.exePath).absolutePath();
            if (dir.isEmpty() || sharedDirs.contains(dir))
                continue;
            auto it = dirOwner.constFind(dir);
            if (it == dirOwner.constEnd() || (!it->matchedDesktop && m.matchedDesktop))
                dirOwner.insert(dir, m);
        }
        for (const ProcInfo &p : procs) {
            Match &m = resolved[p.pid];
            if (m.category != Category::Application || m.matchedDesktop || m.isWineApp || p.exePath.isEmpty())
                continue;
            const QString dir = QFileInfo(p.exePath).absolutePath();
            if (auto it = dirOwner.constFind(dir); it != dirOwner.constEnd() && it->key != m.key)
                m = *it;
        }
    }

    // 3) Agrega processos por chave de grupo
    QHash<QString, int> groupIndex;
    QList<AppGroup> groups;
    groups.reserve(64);

    for (const ProcInfo &p : procs) {
        const Match m = resolved.value(p.pid);
        auto it = groupIndex.constFind(m.key);
        int idx = -1;
        if (it == groupIndex.constEnd()) {
            idx = groups.size();
            AppGroup g;
            g.key = m.key;
            g.displayName = m.displayName;
            g.subtitle = m.subtitle;
            g.iconName = m.iconName;
            g.category = m.category;
            groups.append(std::move(g));
            groupIndex.insert(m.key, idx);
        } else {
            idx = *it;
        }
        AppGroup &g = groups[idx];
        g.members.append(p);
        g.cpuPercent += p.cpuPercent;
        g.rssBytes   += p.rssBytes;
        g.ioRate     += p.ioRate;
        g.threads    += p.threads;
        if (netBlockedPids.contains(p.pid))
            g.netBlocked = true;
        if (limitedPids.contains(p.pid) && !netBlockedPids.contains(p.pid))
            g.limited = true;
    }

    // 4) Para cada grupo, escolhe o processo principal e calcula estado agregado
    for (AppGroup &g : groups) {
        QSet<int> memberPids;
        memberPids.reserve(g.members.size());
        for (const ProcInfo &p : g.members)
            memberPids.insert(p.pid);

        int pausedCount = 0;
        const ProcInfo *best = nullptr;
        int bestScore = -1000;

        for (const ProcInfo &p : g.members) {
            if (p.state == 'T' || p.state == 't')
                ++pausedCount;

            int score = 0;
            // Processo raiz do grupo (pai fora do grupo) é o principal candidato.
            if (!memberPids.contains(p.ppid))
                score += 100;
            if (!isSubprocessHelper(p))
                score += 50;
            if (p.rssBytes > 0)
                score += 10;
            // Desempate: processo mais antigo (menor starttime) costuma ser o principal.
            if (!best || score > bestScore
                || (score == bestScore && p.starttime < best->starttime)) {
                best = &p;
                bestScore = score;
            }
        }
        g.allPaused = (!g.members.isEmpty() && pausedCount == g.members.size());
        g.anyPaused = (pausedCount > 0);
        if (best) {
            g.primaryPid = best->pid;
            g.primaryStarttime = best->starttime;
        }
        // Ordena membros: processo principal primeiro, depois por memória decrescente.
        const int pri = g.primaryPid;
        std::sort(g.members.begin(), g.members.end(), [pri](const ProcInfo &a, const ProcInfo &b) {
            if (a.pid == pri) return true;
            if (b.pid == pri) return false;
            if (a.rssBytes != b.rssBytes) return a.rssBytes > b.rssBytes;
            return a.pid < b.pid;
        });
    }

    return groups;
}

} // namespace app_catalog
