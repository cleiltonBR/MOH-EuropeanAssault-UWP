# European Assault 1943 — música do menu de seleção de armazenamento

Pedido do Cleilton: enquanto navega no menu inicial de seleção do local de
armazenamento do jogo, tocar em loop a música de título do próprio jogo,
**"Dogs of War – Main Title"** (Christopher Lennertz, tema principal,
~2:59), com fade suave ao sair/entrar no jogo, volume confortável e sem
travar a navegação com o controle.

## Regra de origem

Nenhum áudio protegido da EA vai embutido no repositório público nem
redistribuído no pacote. A música vem **dos dados do jogo do próprio
usuário**, importados no console.

## Onde a música mora nos dados do jogo (mapeado na estrutura dele)

Na cópia do Cleilton (452 arquivos, `4541005E/DATA/...`), a música de cada
área fica em `DATA/1/<área>/SOUND/mus_str.mus` (formato MUS da EA, com o
controle em `mus_ctrl.mpf` ao lado). Áreas presentes: `1_1`, `1_2`, `1_4`,
`1_5`, `1_8`, `1_9`, `1_11`, `1_15`, `1_21`, `1_22`, `1_24` e `1_99`
(front-end/geral, `mus_str.mus` de ~19 MB). O tema de título é o candidato
natural dentro do banco do front-end (`1_99`) e/ou do `mohfe.viv`
(`DATA/SHARED/UI/FE/`, ~62 MB); a identificação exata da faixa dentro do
banco MUS faz parte da etapa de importação (marco M4), usando o decodificador
de áudio que o runtime já tem — não se chuta faixa por nome de arquivo.

## Como está implementado no host

- `uwp/host/main.cpp` tem o subsistema de música do menu
  (`TryStartMenuMusic` / `UpdateMusicFade` / `StopMenuMusic`):
  - procura, na pasta de dados do app, o arquivo já extraído da cópia do
    usuário: `menu-music.mp3|wav|wma|m4a` (ou `game\menu-music.*`,
    `musica-menu.mp3`);
  - toca em **loop** via `Windows.Media.Playback` (API UWP, sem
    dependência nova), volume alvo 0,55 com **fade-in de ~1,5 s**;
  - máquina de estados da música (refino do Cleilton, 2026-12-18):
    menu inicial/seleção de armazenamento em volume normal (0,55);
    **só para quando a partida realmente começa** (`OnGameStarted`,
    fade-out); com o **menu de pausa aberto volta em volume reduzido**
    (0,30, `OnGamePaused`); ao retomar, fade-out de novo
    (`OnGameResumed`); de volta ao menu, volume normal
    (`OnBackToMenu`). Sem cortes secos em nenhuma transição;
  - tudo assíncrono e um passo de fade por frame: a navegação com o
    controle nunca espera a música;
  - se o arquivo ainda não foi importado (primeira sessão, antes de
    selecionar o armazenamento), o menu abre em silêncio, registra no log
    e passa a tocar a partir da sessão em que a pasta do jogo já estiver
    localizada/lembrada — exatamente o comportamento pedido para esse caso.
- A etapa de importação (M4) extrai a faixa de título do banco MUS dos
  dados dele e grava `menu-music.*` na pasta de dados do app. Até lá, o
  mecanismo está pronto e testável colocando qualquer arquivo com esse
  nome na pasta do app; a prova da faixa certa é no Xbox, ouvindo.

## O que falta provar

1. Identificar a faixa "Dogs of War – Main Title" dentro do banco MUS do
   front-end e extraí-la na importação.
2. Ouvir no Xbox: loop sem corte perceptível, fade de entrada/saída e
   volume confortável ao lado dos sons de navegação.
