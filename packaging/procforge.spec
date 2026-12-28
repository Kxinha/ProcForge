Name:           procforge
Version:        0.7.1
Release:        1%{?dist}
Summary:        Gerenciador e manipulador ativo de aplicativos e processos para Linux

License:        GPL-3.0-or-later
URL:            https://github.com/Kxinha/ProcForge
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  extra-cmake-modules
BuildRequires:  gettext
BuildRequires:  qt6-qtbase-devel
BuildRequires:  kf6-kcoreaddons-devel
BuildRequires:  kf6-ki18n-devel
BuildRequires:  kf6-kwidgetsaddons-devel

Requires:       qt6-qtbase
Requires:       kf6-kcoreaddons
Requires:       kf6-ki18n
Requires:       kf6-kwidgetsaddons
Requires:       polkit
Requires:       hicolor-icon-theme
Requires:       curl
# Recomendados para funcionalidades específicas (eBPF, rede, namespaces, token, janelas):
Recommends:     bpftrace
Recommends:     iproute
Recommends:     util-linux
Recommends:     libcap
Recommends:     kwin-wayland
Recommends:     iptables

%description
ProcForge é uma reimplementação independente do Process Hacker / System Informer
para Linux, com GUI nativa Qt6 / KDE Frameworks 6 em Wayland. Diferente de um
monitor, ele MANIPULA o sistema em tempo real: sinais e suspend/resume, kill de
árvore, renice/afinidade/escalonamento/ionice/prlimit, scanner e editor de memória
(estilo Cheat Engine), injeção de biblioteca (dlopen via ptrace), fechar descritores
alheios, limitar CPU/RAM/PIDs/I/O ao vivo via cgroups v2, rastreamento eBPF por
processo, entrar em namespaces de containers, e manipular janelas via KWin scripting.

A GUI nunca roda como root: ações privilegiadas passam por um helper D-Bus de sistema
com polkit por AÇÃO e capabilities mínimas.

%prep
%autosetup -n %{name}-%{version}

%build
%cmake -G Ninja -DPROCFORGE_BUILD_TESTS=OFF
%cmake_build

%install
%cmake_install

%post
%systemd_post procforged.service
/usr/bin/systemctl daemon-reload >/dev/null 2>&1 || :
touch --no-create %{_datadir}/icons/hicolor &>/dev/null || :

%postun
%systemd_postun_with_restart procforged.service
if [ $1 -eq 0 ] ; then
    touch --no-create %{_datadir}/icons/hicolor &>/dev/null
    gtk-update-icon-cache %{_datadir}/icons/hicolor &>/dev/null || :
fi

%posttrans
gtk-update-icon-cache %{_datadir}/icons/hicolor &>/dev/null || :

%files
%license LICENSE
%doc README.md docs/STATUS.md
%{_bindir}/procforge
%{_bindir}/procforge-update
%{_libexecdir}/procforged
%{_datadir}/polkit-1/actions/org.procforge.helper.policy
%{_datadir}/dbus-1/system.d/org.procforge.Helper1.conf
%{_datadir}/dbus-1/system-services/org.procforge.Helper1.service
%{_unitdir}/procforged.service
%{_datadir}/applications/org.procforge.ProcForge.desktop
%{_datadir}/icons/hicolor/*/apps/procforge.png
%{_datadir}/locale/en/LC_MESSAGES/procforge.mo

%changelog
* Wed Dec 09 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.7.1-1
- Nova opcao: o X da janela fecha o ProcForge de verdade por padrao; manter na
  bandeja ao fechar virou opcao em Arquivo > Opcoes.

* Fri Nov 27 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.7.0-1
- Corrigido: janela de Propriedades explodia em largura ("janela enorme") em
  processos com linha de comando ou capabilities longas; agora usa áreas com
  rolagem, campos quebrados/selecionáveis e filtros nas abas Ambiente, Handles
  e Memória, além de cache de capsh e limite à área útil da tela.
- Controle real em aplicativos multiprocesso: novos métodos D-Bus multi-PID no
  helper (NetBlockPids, CgroupThrottlePids, CgroupReleasePids) bloqueiam rede
  e limitam CPU/RAM/PIDs/I/O do aplicativo inteiro com um único pedido polkit.
- Diálogo de Limitar recursos (cgroup) mantém todos os campos técnicos, agora
  lê e exibe os limites já ativos, oferece atalhos rápidos opcionais (25%/50%
  CPU, RAM 2/4 GiB) e botão direto de Remover limites.
- Seleção múltipla (Ctrl/Shift) nas abas Aplicativos e Processos para pausar,
  fechar, forçar, cortar rede, limitar e mudar prioridade em lote.
- Agrupamento aprimorado mesclando launchers .service e scopes filhos do mesmo
  app; aba Rede com ícone/nome amigável do app, anotação de portas comuns
  (HTTPS/SSH/DNS/etc.) e ação de cortar rede; aba Serviços com cores semânticas
  e tooltips explicativos; mini-barras de CPU e RAM na barra de status.
- Corrigidos: caixa vazia de processos bloqueados na aba Rede, posicionamento
  da janela Informação do sistema, vírgulas em PIDs e URLs Kxinha/ProcForge.

* Fri Nov 27 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.6.0-1
- Interface humanizada: nova aba principal "Aplicativos" que agrupa os apps
  abertos no Linux (via cgroups v2 do systemd, .desktop, Flatpak, Snap,
  AppImage e Wine/Proton) com nome amigável, ícone real, uso somado de CPU,
  memória e disco, barras visuais discretas e pílulas de estado (Pausado,
  Sem internet, Limitado).
- Barra de controle direto no rodapé da aba Aplicativos: Focar janela,
  Pausar/Retomar todo o aplicativo, Cortar/Restabelecer rede, Limitar recursos,
  Fechar, Forçar encerramento e menu Mais (Propriedades, Prioridade, Scanner de
  memória, Ver na aba Processos, Abrir local do arquivo).
- Expandir um aplicativo mostra seus subprocessos com papéis legíveis
  (Processo principal, Aba / Renderização, Processo gráfico GPU, Serviço de
  rede, etc.).
- Aba Processos reformulada: alternância entre Lista simples (ordenação global
  por CPU/RAM) e Árvore (PID) com kthreadd recolhido por padrão, filtros rápidos
  (Meus processos, Todos, Serviços, Sistema), opção Ocultar threads do kernel e
  painel inferior de Detalhes recolhível.
- Menu de contexto organizado em grupos (Desempenho e recursos, Ferramentas
  avançadas), menu principal renomeado para Arquivo, controle de janelas KWin
  multi-PID e contraste corrigido no tema Escuro.

* Wed Nov 18 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.5.0-1
- Atualização dentro do app: Ajuda > Verificar atualizações mostra as notas da
  versão e instala com um clique (procforge-update), conferindo SHA256SUMS.
- Janela Informação do sistema com gráficos de CPU (total e por núcleo), RAM,
  swap, disco e rede.
- Localizar handles ou DLLs em todos os processos, em segundo plano.
- Colunas opcionais (PID pai, threads, estado, nice, memória virtual, tempo de
  CPU, início, leitura e escrita de disco) e escolha de colunas no cabeçalho.
- Processos encerrados ficam em vermelho por 1,5 s; menu de prioridade,
  ir para o pai, abrir local do arquivo, copiar, salvar lista em TXT/CSV,
  atalhos de teclado e confirmação antes de terminar.
- Serviços do usuário, filtros e ações assíncronas nas abas Serviços e Rede.
- Scanner de memória busca em segundo plano; Propriedades detecta processo
  encerrado; salvar cópia de arquivo aberto (inclusive apagado).
- Correções: filtro por usuário, CPU total, ordenação numérica do disco,
  abas ocultas consumindo CPU, reuso de PID e helper antigo após atualização.
- Testes automatizados com apps falsos e CI em Arch, Fedora e Debian.

* Wed Nov 18 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.4.0-1
- Corrigido: o verificador de atualizações acusava "versão nova" para sempre,
  porque a versão do app ("0.3") era comparada com as tags "v0.3.0" e 0.3.0 >
  0.3. A versão agora tem três segmentos (0.4.0).
- Corrigido: religar "Atualização em tempo real" nas Opções conectava o sinal
  de eventos do helper uma segunda vez, dobrando os rescans. A assinatura
  anterior agora é desconectada antes de reconectar.
- Corrigido: "Matar árvore inteira" em processo de root/outro usuário não fazia
  nada (kill direto sem privilégio). Novo método KillTree no helper encerra a
  árvore toda com um único diálogo do polkit (reusa a action signal.other).
- Limpeza: removido o uso de API deprecada (invalidateFilter) no filtro.

* Thu Sep 17 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.3.0-1
- Cortar/restabelecer TODA a rede de um processo (menu de contexto): DROP via
  iptables+ip6tables casando pelo cgroup v2 (`-m cgroup --path`), reaproveita o
  mesmo leaf do "Limitar recursos" quando ambos estão ativos no mesmo processo
  (cgroup v2 só permite um cgroup por vez). Action polkit `net.block`.
- Corrigido: "Intervalo de atualização" não tinha opção de parar, e eventos de
  processo em tempo real (cn_proc) disparavam rescans bem mais rápido que o
  intervalo configurado em sistemas com bastante atividade — travava a seleção
  de processos. Adicionado "Parar (manual)"; eventos em tempo real agora
  respeitam o intervalo como piso (com resposta rápida só se o sistema estava
  ocioso).

* Thu Sep 17 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.2.0-1
- Ícone na bandeja do sistema (QSystemTrayIcon): reabrir a janela, checar
  atualizações (GitHub + GitLab releases) e alternar "iniciar com o sistema"
  (entrada XDG autostart). Fechar a janela agora minimiza para a bandeja;
  "Sair" (menu Hacker ou tray) encerra de verdade. Novo flag --tray para abrir
  já minimizado (usado pela entrada de autostart). Requer Qt6Network.
- Corrigido: Renice/SetAffinity/ReadMem/WriteMem no helper não validavam
  (pid, starttime) contra reuso de PID como todo o resto das ações
  privilegiadas; Renice/SetAffinity via helper também tinham descasamento de
  assinatura D-Bus com o cliente assíncrono e sempre falhavam (elevar
  prioridade ou mudar afinidade de processo de outro usuário não funcionava).

* Fri Aug 14 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.1.1-1
- Ícone definitivo do app (monitor/EKG) em PNG nos tamanhos do tema hicolor;
  atualização do cache de ícones no pós-instalação.

* Fri Aug 14 2026 Gabriel (kxinha) <110578985+Kxinha@users.noreply.github.com> - 0.1.0-1
- Primeira versão empacotada: lista de processos, manipulação, scanner de memória,
  injeção, cgroup-bisturi, eBPF, namespaces, cn_proc, janelas KWin, temas e i18n.
