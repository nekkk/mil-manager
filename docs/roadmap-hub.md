# MIL Hub — próximas versões

Itens pedidos para depois de estabilizar o MIL Hub no console. Nada aqui está
implementado ainda; cada item tem o desenho proposto e os pontos em aberto.

## 1. Atualização automática do app — IMPLEMENTADO (build CI ≥ este commit)

Implementado em `hub/src/app/updater.*` e no job `hub-publish` do CI: cada push na
`next` publica `mil_hub.nro` + `latest.json` no pré-release `hub-next`. O Hub
compara o número do build, pergunta (Atualizar agora / Depois / Ignorar esta
versão), baixa para `/switch/mil_hub/update/`, confere SHA-256, tamanho e o NACP
"MIL Hub", guarda cópia, grava por cima e confere de novo (restaura se falhar) —
mesmo procedimento do sphaira. Builds locais (build 0) não consultam.

Desenho original:

Objetivo: quando sair um release novo, o Hub avisa com um popup e, se o usuário
aceitar, baixa e troca o próprio `.nro`.

Desenho proposto:

- **Onde olhar:** um `app-release.json` publicado no delivery (GitHub Pages), gerado
  pelo workflow de release do `mil-manager`. Evita a API do GitHub (limite de 60
  pedidos/hora por IP, sem token no console). Campos: `version`, `build`,
  `nroUrl`, `nroSha256`, `nroSize`, `notesPtBr`, `minFirmware`.
- **Quando:** em segundo plano depois que o catálogo carrega, no máximo uma vez por
  sessão; nunca bloqueia a tela inicial.
- **Popup:** versão atual → nova, notas em pt-BR, botões "Atualizar agora" e
  "Depois" (e "Não perguntar para esta versão").
- **Troca segura:** baixa para `mil_hub.nro.new`, confere SHA-256 e tamanho, renomeia o
  atual para `mil_hub.nro.old` e o novo para o nome definitivo; se algo falhar,
  restaura o `.old`. Ao terminar, pede para reabrir (o arquivo em execução não é
  recarregado sozinho).
- **Canal:** `stable` por padrão; `next` opcional em `settings.ini`, para testes.
- **Caminho do executável:** usar `argv[0]` / envArgv do loader para saber de onde
  o Hub foi aberto (pode não ser `/switch/mil_hub/`).

## 2. Instalação embutida como título (forwarder NSP) — IMPLEMENTADO

Implementado em `hub/src/app/forwarder*`, `hub/resources/forwarder/` e `hub/tools/build-forwarder.py` (guia completo em `docs/instalador-embutido.md`): o `.nro` traz `mil_hub_forwarder.nsp` (`01004D494C481000`) + `forwarder.json` no `romfs`; a aba "Sobre" verifica espaço e SHA-256 em `RunHeavy`, instala via NCM/NS (`forwarder_backend_ncm.cpp`), detecta atualização por `forwarderVersion` e permite remover via `nsDeleteApplicationCompletely`. No PC e no CI, `forwarder_backend_fake.cpp` e `tests/forwarder_tests.cpp` cobrem todos os fluxos sem chaves no CI.

Desenho original:

Objetivo: o `.nro` traz um forwarder e oferece instalá-lo, para o MIL Hub aparecer
na tela inicial do console como um jogo e abrir em modo aplicativo (mais memória
que o álbum).

Como o LiteFoil faz (referência de arquitetura, sem copiar código — o LiteFoil é
GPLv3): um NSP de forwarder pronto vai no romfs do `.nro`; o app copia o NSP para
o SD e o instala com o instalador NCM próprio; o forwarder só guarda
`nextNroPath`/`nextArgv` apontando para o `.nro`.

Pontos em aberto antes de implementar:

- **Gerar o NSP:** forwarders precisam ser montados/assinados com ferramentas que
  usam as chaves do console. Não podemos colocar chaves no CI público; o NSP teria
  de ser gerado fora do CI (uma vez por versão do forwarder, que quase nunca
  muda) e versionado como binário.
- **Instalação:** depende de sigpatches no console (NCA não assinado pela
  Nintendo). Precisa de um instalador NCM próprio ou de uma biblioteca com licença
  compatível; avaliar o custo antes.
- **Title ID do forwarder:** reservar um ID diferente do `01004D494C480000` do
  `.nro`, para não confundir saves/cache.
- **Desinstalar/atualizar:** o forwarder não precisa mudar quando o `.nro` atualiza
  (ele só aponta para o arquivo), então combina com o item 1.

Atualização (pesquisa no sphaira e hb-appstore): o sphaira cria forwarders no
próprio console, montando os NCAs com as chaves do console. Implementar isso aqui
envolve manipular chaves e criptografia do console, o que fica fora do que fazemos
neste projeto. O atalho via sphaira foi testado como alternativa e removido a pedido do
usuário (não atende). O akira (chiaki-ng) não tem instalador de forwarder; o
sphaira o faz montando NCAs com as chaves do console, o que fica fora do que este
projeto implementa.

Ordem sugerida: primeiro o item 1 (não depende de sigpatches e resolve a
distribuição), depois o item 2.

## Visual "Menu de jogo" — IMPLEMENTADO

- **Código:** desenho em `hub/src/views/comic.*`, cores e tema em `theme.*`.
- **Tema:** segue o console; tocar na lâmpada do topo ou apertar o analógico direito
  alterna (função escondida, sem aviso na tela, de propósito).
- **Navegação:** pelo menu inicial (B volta a ele). L/R não trocam mais de página;
  ZL/ZR trocam a ordenação das listas.
- **Trapaças e saves:** abrem em "Possuídos"; mostram o ícone (do console ou do
  índice) e depois a capa. O build do jogo é procurado ao abrir os detalhes.
