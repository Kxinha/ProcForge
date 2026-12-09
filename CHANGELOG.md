# Changelog

As notas completas de cada versão ficam em [`docs/releases/`](docs/releases/) e são
as mesmas publicadas nas releases do GitHub e do GitLab.

## 0.7.1 (2026-12-09)

O botão X agora fecha o ProcForge de verdade por padrão. Manter na bandeja ao
fechar virou a opção *"Ao fechar a janela (X), manter o ProcForge na bandeja em
vez de sair"* em **Arquivo › Opções**.
Detalhes em [`docs/releases/v0.7.1.md`](docs/releases/v0.7.1.md).

## 0.7.0 (2026-11-27)

Correções importantes e mais controle sem remover recursos: corrigido o bug da
janela de **Propriedades** gigante em processos com cmdline/capabilities longas
(com rolagem, quebra de linha, cache de `capsh` e filtros em Ambiente/Handles/
Memória); novos métodos **multi-PID** no helper (`NetBlockPids`,
`CgroupThrottlePids`, `CgroupReleasePids`) para cortar rede e limitar recursos
de aplicativos inteiros; diálogo de cgroup lendo limites ativos + atalhos
rápidos opcionais; seleção múltipla em **Aplicativos** e **Processos**;
mesclagem de launchers/scopes do mesmo app; abas **Rede** (ícone/nome do app,
portas conhecidas, cortar rede) e **Serviços** (cores e tooltips) enriquecidas;
mini-barras de CPU/RAM na barra de status e URLs atualizadas para `Kxinha`.
Detalhes em [`docs/releases/v0.7.0.md`](docs/releases/v0.7.0.md).

## 0.6.0 (2026-11-27)

Interface humanizada para Linux: nova aba principal **Aplicativos** agrupando
programas abertos (via cgroups v2 do systemd, `.desktop`, Flatpak, Snap,
AppImage e Wine/Proton) com métricas somadas, barras discretas de uso,
subprocessos com papéis legíveis e barra de controle rápido no rodapé (Focar
janela, Pausar/Retomar, Cortar rede, Limitar, Fechar, Forçar). Aba **Processos**
aprimorada com alternância **Lista simples / Árvore (PID)**, filtros rápidos
(Meus processos, Serviços, Sistema, Ocultar kernel), painel de detalhes
recolhível, menu de contexto reorganizado, controle de janelas KWin multi-PID e
contraste corrigido no tema Escuro.
Detalhes em [`docs/releases/v0.6.0.md`](docs/releases/v0.6.0.md).

## 0.5.0 (2026-11-18)

Atualização dentro do app com verificação SHA256, janela de informação do
sistema com gráficos, localizar handles em segundo plano, colunas opcionais,
destaque de processos encerrados, menu de prioridade, copiar e salvar lista,
atalhos, confirmação antes de terminar, serviços do usuário, filtros nas abas
Serviços e Rede, salvar cópia de arquivo aberto, testes com apps falsos e CI
em três distros. Muitas correções (filtro por usuário, CPU total, abas ocultas
gastando CPU, reuso de PID, scanner travando, helper antigo após atualizar).
Detalhes em [`docs/releases/v0.5.0.md`](docs/releases/v0.5.0.md).

## 0.4.0 (não publicada)

Correções incluídas na 0.5.0 (falso aviso de atualização, eventos duplicados
ao religar o tempo real, matar árvore de outro usuário).

## 0.3.0 (2026-09-17)

Ícone na bandeja, cortar a rede de um processo, "Parar (manual)" no intervalo,
correções de segurança no helper e empacotamento RPM, .deb, Arch e AppImage.

## 0.2.0 e anteriores

Veja `docs/STATUS.md` e o histórico do git.
