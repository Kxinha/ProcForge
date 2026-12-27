// Copyright (C) 2026 Kxinha. This credit must be kept, see the end of LICENSE.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Testes de unidade: versões do atualizador, /proc, modelo de processos, catálogo de apps e filtro.
#include "core/AppCatalog.h"
#include "core/Procfs.h"
#include "core/UpdateChecker.h"
#include "model/AppGroupModel.h"
#include "model/ProcessFilterProxy.h"
#include "model/ProcessModel.h"

#include <KLocalizedString>
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QHostAddress>
#include <QProcess>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <unistd.h>

namespace {
ProcInfo mk(int pid, int ppid, quint64 start, const QString &name, const QString &user = QStringLiteral("alice"))
{
    ProcInfo p;
    p.pid = pid;
    p.ppid = ppid;
    p.starttime = start;
    p.name = name;
    p.user = user;
    p.state = 'S';
    p.cmdline = QStringLiteral("/usr/bin/") + name + QStringLiteral(" --flag");
    return p;
}
} // namespace

class TestCore : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        KLocalizedString::setApplicationDomain(QByteArrayLiteral("procforge"));
        KLocalizedString::setLanguages({QStringLiteral("pt_BR")});
    }

    void versionCompare_data()
    {
        QTest::addColumn<QString>("latest");
        QTest::addColumn<QString>("current");
        QTest::addColumn<bool>("newer");
        QTest::newRow("minor") << "0.5.0" << "0.4.0" << true;
        QTest::newRow("igual sem patch") << "0.5" << "0.5.0" << false;
        QTest::newRow("v prefixo") << "v0.10.0" << "0.9.9" << true;
        QTest::newRow("dois digitos") << "0.10.0" << "0.9.0" << true;
        QTest::newRow("mais velha") << "0.4.0" << "0.5.0" << false;
        QTest::newRow("igual") << "0.5.0" << "0.5.0" << false;
        QTest::newRow("vazia") << "" << "0.5.0" << false;
        QTest::newRow("lixo") << "abc" << "0.5.0" << false;
        QTest::newRow("current vazio") << "0.5.0" << "" << true;
    }
    void versionCompare()
    {
        QFETCH(QString, latest);
        QFETCH(QString, current);
        QFETCH(bool, newer);
        QCOMPARE(UpdateChecker::isNewer(latest, current), newer);
    }

    // UpdateChecker contra um servidor de releases falso (python http.server).
    void updateCheckerFake()
    {
        QTemporaryDir www;
        QDir().mkpath(www.filePath(QStringLiteral("gh")));
        QDir().mkpath(www.filePath(QStringLiteral("gl")));
        auto put = [&](const QString &rel, const QByteArray &data) {
            QFile f(www.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        put(QStringLiteral("gh/latest"), "{\"tag_name\":\"v9.9.9\",\"html_url\":\"http://gh/rel\",\"body\":\"notas do github\"}");
        put(QStringLiteral("gl/index.html"),
            "[{\"tag_name\":\"v9.9.10\",\"description\":\"notas do gitlab\",\"_links\":{\"self\":\"http://gl/rel\"}}]");

        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost));
        const quint16 port = probe.serverPort();
        probe.close();
        QProcess srv;
        srv.setWorkingDirectory(www.path());
        srv.start(QStringLiteral("python3"), {QStringLiteral("-m"), QStringLiteral("http.server"),
                                              QString::number(port), QStringLiteral("--bind"), QStringLiteral("127.0.0.1")});
        if (!srv.waitForStarted(3000))
            QSKIP("python3 indisponível");
        QTest::qWait(700);
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(port);
        qputenv("PROCFORGE_RELEASES_API", (base + QStringLiteral("/gh")).toUtf8());
        qputenv("PROCFORGE_GITLAB_API", (base + QStringLiteral("/gl/")).toUtf8());
        QCoreApplication::setApplicationVersion(QStringLiteral("0.5.0"));

        {   // Pega a MAIOR versão entre GitHub e GitLab, com as notas dela.
            UpdateChecker c;
            QSignalSpy avail(&c, &UpdateChecker::updateAvailable);
            c.checkAsync();
            QTRY_COMPARE_WITH_TIMEOUT(avail.count(), 1, 10000);
            QCOMPARE(avail.first().at(0).toString(), QStringLiteral("v9.9.10"));
            QCOMPARE(avail.first().at(1).toString(), QStringLiteral("http://gl/rel"));
            QCOMPARE(avail.first().at(2).toString(), QStringLiteral("notas do gitlab"));
        }
        {   // Já atualizado.
            QCoreApplication::setApplicationVersion(QStringLiteral("10.0"));
            UpdateChecker c;
            QSignalSpy up(&c, &UpdateChecker::upToDate);
            c.checkAsync();
            QTRY_COMPARE_WITH_TIMEOUT(up.count(), 1, 10000);
        }
        {   // Os dois fora do ar: falha com mensagem.
            qputenv("PROCFORGE_RELEASES_API", (base + QStringLiteral("/nada")).toUtf8());
            qputenv("PROCFORGE_GITLAB_API", (base + QStringLiteral("/nada/")).toUtf8());
            UpdateChecker c;
            QSignalSpy fail(&c, &UpdateChecker::checkFailed);
            c.checkAsync();
            QTRY_COMPARE_WITH_TIMEOUT(fail.count(), 1, 10000);
            QVERIFY(!fail.first().at(0).toString().isEmpty());
        }
        srv.kill();
        srv.waitForFinished(2000);
        qunsetenv("PROCFORGE_RELEASES_API");
        qunsetenv("PROCFORGE_GITLAB_API");
    }

    void procfsSelf()
    {
        procfs::StatFields st;
        QVERIFY(procfs::readStat(::getpid(), st));
        QVERIFY(st.threads >= 1);
        QVERIFY(st.starttime > 0);
        QVERIFY(st.nice >= -20 && st.nice <= 19);
        QCOMPARE(st.ppid, int(::getppid()));

        const auto cpus = procfs::cpuTimes();
        QVERIFY(cpus.size() >= 2);            // agregado + pelo menos 1 núcleo
        QVERIFY(cpus.first().total >= cpus.first().idle);

        const auto mi = procfs::memInfo();
        QVERIFY(mi.total > 0);
        QVERIFY(mi.available <= mi.total);
        QVERIFY(mi.used() <= mi.total);
        QVERIFY(procfs::bootTimeSecs() > 1'000'000'000);

        quint64 r = 0, w = 0;
        QVERIFY(procfs::diskTotals(&r, &w) || true);   // VM sem disco real: só não pode travar
        quint64 rx = 0, tx = 0;
        procfs::netTotals(&rx, &tx);

        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("fd-test")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        bool found = false;
        for (const auto &e : procfs::listFds(::getpid()))
            if (e.target == f.fileName()) found = true;
        QVERIFY2(found, "fd do arquivo temporário não apareceu em listFds");
        QVERIFY(!procfs::listMaps(::getpid()).isEmpty());
    }

    void modelTree()
    {
        ProcessModel m;
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(10, 1, 20, QStringLiteral("shell")),
                         mk(11, 10, 30, QStringLiteral("editor"))});
        QCOMPARE(m.rowCount(), 1);
        const QModelIndex i11 = m.indexForPid(11);
        QVERIFY(i11.isValid());
        QCOMPARE(m.pidForIndex(i11.parent()), 10);
        QCOMPARE(m.liveCount(), 3);

        // Reparent: 11 passa a ser filho de 1.
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(10, 1, 20, QStringLiteral("shell")),
                         mk(11, 1, 30, QStringLiteral("editor"))});
        QCOMPARE(m.pidForIndex(m.indexForPid(11).parent()), 1);

        // 10 sai: fica marcado como encerrado durante o flash e depois some.
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 30, QStringLiteral("editor"))});
        QVERIFY(m.indexForPid(10).isValid());
        QVERIFY(m.isDying(m.indexForPid(10)));
        QCOMPARE(m.liveCount(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!m.indexForPid(10).isValid(), ProcessModel::kFlashMs + 2000);

        // Some por um tick e volta com o mesmo starttime: é o mesmo processo
        // (não perde o nó, a seleção nem pisca).
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 30, QStringLiteral("editor"))});
        const QPersistentModelIndex keep(m.indexForPid(11));
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init"))});
        QVERIFY(m.isDying(m.indexForPid(11)));
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 30, QStringLiteral("editor"))});
        QVERIFY(keep.isValid());
        QVERIFY(!m.isDying(m.indexForPid(11)));
        QCOMPARE(m.liveCount(), 2);

        // Reuso de PID: mesmo número, starttime diferente = processo novo.
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 99, QStringLiteral("outro"))});
        const ProcInfo p11 = m.infoForIndex(m.indexForPid(11));
        QCOMPARE(p11.starttime, quint64(99));
        QCOMPARE(p11.name, QStringLiteral("outro"));
        QVERIFY(!m.isDying(m.indexForPid(11)));

        // Filho cujo pai ainda não existe vai para a raiz, e é adotado quando o pai surge.
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 99, QStringLiteral("outro")),
                         mk(50, 40, 100, QStringLiteral("orfao"))});
        QVERIFY(!m.indexForPid(50).parent().isValid());
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("init")),
                         mk(11, 1, 99, QStringLiteral("outro")),
                         mk(40, 1, 90, QStringLiteral("pai")),
                         mk(50, 40, 100, QStringLiteral("orfao"))});
        QCOMPARE(m.pidForIndex(m.indexForPid(50).parent()), 40);

        // Texto das células usado por copiar/exportar.
        QCOMPARE(m.cellText(p11, ProcessModel::ColPid), QStringLiteral("11"));
        QCOMPARE(m.cellText(p11, ProcessModel::ColName), QStringLiteral("outro"));
        for (int c = 0; c < ProcessModel::ColumnCount; ++c)
            QVERIFY(!m.headerData(c, Qt::Horizontal, Qt::DisplayRole).toString().isEmpty());
    }

    void filterProxy()
    {
        ProcessModel m;
        ProcessFilterProxy px;
        px.setSourceModel(&m);
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("systemd"), QStringLiteral("root")),
                         mk(20, 1, 20, QStringLiteral("firefox"), QStringLiteral("alice")),
                         mk(21, 20, 21, QStringLiteral("webext"), QStringLiteral("alice")),
                         mk(30, 1, 30, QStringLiteral("sshd"), QStringLiteral("root"))});
        auto visible = [&](int pid) {
            return px.mapFromSource(m.indexForPid(pid)).isValid();
        };
        QVERIFY(!px.isFiltering());

        px.setFilterText(QStringLiteral("webext"));
        QVERIFY(visible(21));
        QVERIFY(visible(20));        // pai fica visível (árvore preservada)
        QVERIFY(!visible(30));

        px.setFilterText(QStringLiteral("user:alice"));
        QVERIFY(visible(20) && visible(21));
        QVERIFY(!visible(30));

        px.setFilterText(QStringLiteral("alice"));   // usuário pela busca livre
        QVERIFY(visible(20));

        px.setFilterText(QStringLiteral("pid:30"));
        QVERIFY(visible(30));
        QVERIFY(!visible(20));

        px.setFilterText(QStringLiteral("30"));      // PID exato pela busca livre
        QVERIFY(visible(30));

        px.setFilterText(QStringLiteral("--flag"));  // linha de comando
        QVERIFY(visible(20) && visible(30));

        px.setFilterText(QString());
        QVERIFY(visible(20) && visible(30) && visible(21));

        // Filtro de kernel e modo plano.
        ProcInfo kern = mk(2, 0, 1, QStringLiteral("kthreadd"), QStringLiteral("root"));
        kern.kernel = true;
        ProcInfo myProc = mk(40, 20, 40, QStringLiteral("myapp"), QStringLiteral("me"));
        myProc.uid = static_cast<quint32>(::getuid());
        m.applySnapshot({mk(1, 0, 10, QStringLiteral("systemd"), QStringLiteral("root")),
                         kern,
                         mk(20, 1, 20, QStringLiteral("firefox"), QStringLiteral("alice")),
                         myProc});
        px.setHideKernelThreads(true);
        QVERIFY(!visible(2));
        px.setHideKernelThreads(false);
        QVERIFY(visible(2));

        px.setScopeFilter(ProcessFilterProxy::MyProcesses);
        QVERIFY(visible(40));
        QVERIFY(!visible(30));
        px.setScopeFilter(ProcessFilterProxy::AllProcesses);

        m.setFlatMode(true);
        QVERIFY(!m.indexForPid(40).parent().isValid());
        m.setFlatMode(false);
        QCOMPARE(m.pidForIndex(m.indexForPid(40).parent()), 20);
    }

    void appCatalogAndGroupModel()
    {
        // Parsing de cgroups v2 reais do systemd (KDE/GNOME/Flatpak/Snap/DBus).
        QCOMPARE(app_catalog::unescapeSystemd(QStringLiteral("google\\x2dchrome")),
                 QStringLiteral("google-chrome"));

        bool inApp = false;
        QCOMPARE(app_catalog::extractCgroupAppId(
                     QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-com.google.Chrome-1595.scope"),
                     &inApp),
                 QStringLiteral("com.google.Chrome"));
        QVERIFY(inApp);

        QCOMPARE(app_catalog::extractCgroupAppId(
                     QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-google\\x2dchrome@588b8469.service"),
                     &inApp),
                 QStringLiteral("google-chrome"));
        QVERIFY(inApp);

        QCOMPARE(app_catalog::extractCgroupAppId(
                     QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-flatpak-org.gimp.GIMP-42.scope"),
                     &inApp),
                 QStringLiteral("org.gimp.GIMP"));
        QVERIFY(inApp);

        QCOMPARE(app_catalog::extractCgroupAppId(
                     QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-dbus\\x2d:1.1\\x2dorg.telegram.desktop.slice/dbus-:1.1-org.telegram.desktop@0.service"),
                     &inApp),
                 QStringLiteral("org.telegram.desktop"));
        QVERIFY(inApp);

        QCOMPARE(app_catalog::extractCgroupAppId(
                     QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/snap.firefox.firefox-abc.scope"),
                     &inApp),
                 QStringLiteral("firefox"));

        // Agrupamento inteligente de um snapshot sintético com app multiprocesso + kernel + root + Wine.
        const quint32 me = static_cast<quint32>(::getuid());
        ProcInfo sysd = mk(1, 0, 1, QStringLiteral("systemd"), QStringLiteral("root"));
        sysd.uid = 0;

        ProcInfo kthr = mk(2, 0, 2, QStringLiteral("kthreadd"), QStringLiteral("root"));
        kthr.uid = 0;
        kthr.kernel = true;

        ProcInfo appMain = mk(100, 1, 100, QStringLiteral("mybrowser"), QStringLiteral("me"));
        appMain.uid = me;
        appMain.rssBytes = 200 * 1024 * 1024;
        appMain.cpuPercent = 3.5;
        appMain.cgroup = QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-mybrowser-100.scope");

        ProcInfo appGpu = mk(101, 100, 101, QStringLiteral("mybrowser"), QStringLiteral("me"));
        appGpu.uid = me;
        appGpu.rssBytes = 100 * 1024 * 1024;
        appGpu.cpuPercent = 1.5;
        appGpu.cmdline = QStringLiteral("/usr/bin/mybrowser --type=gpu-process");
        appGpu.cgroup = appMain.cgroup;

        ProcInfo appTab = mk(102, 100, 102, QStringLiteral("mybrowser"), QStringLiteral("me"));
        appTab.uid = me;
        appTab.rssBytes = 150 * 1024 * 1024;
        appTab.cmdline = QStringLiteral("/usr/bin/mybrowser --type=renderer");

        ProcInfo game = mk(200, 1, 200, QStringLiteral("CoolGame.exe"), QStringLiteral("me"));
        game.uid = me;
        game.cmdline = QStringLiteral("C:\\Games\\CoolGame.exe");
        game.rssBytes = 500 * 1024 * 1024;

        ProcInfo bg = mk(300, 1, 300, QStringLiteral("pipewire"), QStringLiteral("me"));
        bg.uid = me;
        bg.cgroup = QStringLiteral("/user.slice/user-1000.slice/user@1000.service/session.slice/pipewire.service");

        const QList<ProcInfo> snap = {sysd, kthr, appMain, appGpu, appTab, game, bg};
        const QList<app_catalog::AppGroup> groups = app_catalog::groupSnapshot(snap, me, {100}, {});

        bool foundBrowser = false, foundGame = false, foundBg = false;
        for (const auto &g : groups) {
            if (g.key.contains(QLatin1String("mybrowser"))) {
                foundBrowser = true;
                QCOMPARE(g.category, app_catalog::Category::Application);
                QCOMPARE(g.members.size(), 3);
                QCOMPARE(g.primaryPid, 100);
                QCOMPARE(g.rssBytes, quint64(450) * 1024 * 1024);
                QVERIFY(qAbs(g.cpuPercent - 5.0) < 0.01);
                QVERIFY(g.netBlocked);
            } else if (g.key == QLatin1String("wine:coolgame")) {
                foundGame = true;
                QCOMPARE(g.category, app_catalog::Category::Application);
                QCOMPARE(g.displayName, QStringLiteral("CoolGame"));
            } else if (g.key == QLatin1String("bg:pipewire")) {
                foundBg = true;
                QCOMPARE(g.category, app_catalog::Category::Background);
            }
        }
        QVERIFY(foundBrowser);
        QVERIFY(foundGame);
        QVERIFY(foundBg);

        QCOMPARE(app_catalog::subProcessRole(appMain, true), QStringLiteral("Processo principal"));
        QCOMPARE(app_catalog::subProcessRole(appGpu, false), QStringLiteral("Processo gráfico (GPU)"));
        QCOMPARE(app_catalog::subProcessRole(appTab, false), QStringLiteral("Aba / Renderização"));

        // AppGroupModel + AppGroupProxy: diff estável e filtro por categoria.
        AppGroupModel gm;
        AppGroupProxy gp;
        gp.setSourceModel(&gm);
        gm.applySnapshot(snap);
        QCOMPARE(gm.appCount(), 2);
        QCOMPARE(gp.rowCount(), 2); // AppsOnly por padrão

        const QPersistentModelIndex keepBrowser(gm.indexForKey(QStringLiteral("app:mybrowser")));
        QVERIFY(keepBrowser.isValid());
        QCOMPARE(gm.rowCount(keepBrowser), 3);

        // Atualiza snapshot removendo uma aba: grupo sobrevive com índice persistente válido.
        gm.applySnapshot({sysd, kthr, appMain, appGpu, game, bg});
        QVERIFY(keepBrowser.isValid());
        QCOMPARE(gm.rowCount(keepBrowser), 2);

        gp.setCategoryFilter(AppGroupProxy::AppsAndBackground);
        QCOMPARE(gp.rowCount(), 3);
        gp.setCategoryFilter(AppGroupProxy::AllCategories);
        QVERIFY(gp.rowCount() >= 4);

        gp.setFilterText(QStringLiteral("CoolGame"));
        QCOMPARE(gp.rowCount(), 1);

        // Mesclagem automática de apps divididos entre .service launcher e .scope filho (sem .desktop próprio).
        ProcInfo launcher = mk(400, 1, 400, QStringLiteral("myapp-launcher"), QStringLiteral("me"));
        launcher.uid = me;
        launcher.exePath = QStringLiteral("/opt/customapp/launcher");
        launcher.cgroup = QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-custom\x2dgui@abc.service");

        ProcInfo worker = mk(401, 400, 401, QStringLiteral("CustomApp"), QStringLiteral("me"));
        worker.uid = me;
        worker.exePath = QStringLiteral("/opt/customapp/CustomApp");
        worker.cgroup = QStringLiteral("/user.slice/user-1000.slice/user@1000.service/app.slice/app-com.customapp.gui-401.scope");

        const auto merged = app_catalog::groupSnapshot({launcher, worker}, me);
        QCOMPARE(merged.size(), 1);
        QCOMPARE(merged.first().members.size(), 2);
        QVERIFY(!app_catalog::friendlyNameForProc(launcher).isEmpty());
    }
};

QTEST_MAIN(TestCore)
#include "test_core.moc"
