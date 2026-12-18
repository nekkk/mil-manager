# Contexto técnico para continuidade

Documento de referência para retomar manutenção do **Gerenciador M.I.L.** Foi elaborado em **18/12/2026**, com leitura do código e das cópias locais dos três repositórios, além de consulta aos repositórios públicos no GitHub. Os dados publicados podem mudar; confira os SHAs e artefatos remotos antes de uma nova publicação.

## Estado verificado

Na leitura de 18/12/2026, os três repositórios apareciam públicos. A proprietária esclareceu depois que `mil-manager-catalog` era privado e foi tornado público temporariamente apenas para permitir a leitura nesta análise; o código de gestão deve voltar a ficar privado. Essa visibilidade precisa ser revertida nas configurações do GitHub. `mil-manager-delivery` deve continuar público porque o homebrew consome seus índices e assets.

| Repositório | Função | main publicado verificado | Ponteiro main local |
| --- | --- | --- | --- |
| [mil-manager](https://github.com/nekkk/mil-manager) | Aplicativo, documentação e releases | 2fd74896ee84e7b145d177f0dd81abe4c1fd4b17 — 06/04/2026 | Mesmo SHA |
| [mil-manager-catalog](https://github.com/nekkk/mil-manager-catalog) | Fonte do catálogo, admin, agregadores e publicação | 30c3130c3341acdb352d7004e2ef8291cdb1b54e — 08/04/2026 | 642cf60e9055933105ec438bdad70b900d06497c; o remoto tem 10 commits adicionais |
| [mil-manager-delivery](https://github.com/nekkk/mil-manager-delivery) | Índices, cheats, saves e imagens públicos consumidos pelo app | 60ba0f1a2cce9801d248b5d29ebf0904906efa2d — 18/12/2026 | 561ea22093cc2a211578ccaa821dd94aad66e3b3; o remoto tem 11 commits adicionais |

O README local do app declara a release v1.0. A API do GitHub confirmou que ela foi publicada em 29/03/2026 e contém mil_manager.nro e mil_manager_forwarder.nsp. O CMakeLists.txt declarava 0.1.0; em 18/12/2026 passou a 1.0.0 para alinhar com a release (o NRO da v1.0 publicada ainda mostra 0.1.0 no menu).

No delivery publicado, os índices consultados em 18/12 foram gerados também em 18/12: catálogo 1.0, revisão 2026.03.21.1, 155 entradas; cheats 1.0, 2.782 títulos; saves 1.0, 540 títulos. catalogRevision não é a data de geração. O endereço padrão configurado no app é:

https://nekkk.github.io/mil-manager-delivery/index.json

**Antes de alterar ou sincronizar catálogo/delivery, atualize as cópias locais.** Elas estão atrás do remoto. O estado de arquivos modificados/não commitados não pôde ser confirmado nesta sessão. Verifique git status e preserve qualquer trabalho local antes de atualizar. O script tools/sync-mil-manager-delivery.ps1 contém fetch, reset --hard e clean -fd no repositório delivery.

### Atualização de 18/12/2026 (sessão de continuidade)

- Clones locais de `mil-manager` e `mil-manager-catalog` sincronizados com o GitHub; o trabalho local não commitado (token só em memória no painel, README e este documento) foi incorporado aos repositórios.
- **Causa do inchaço do delivery encontrada e corrigida.** Cada publicação completa (a cada 3 dias) regravava ~36 MB de JSON/ZIP cuja única diferença era `generatedAt` e a data interna dos ZIPs; o `mil-manager-delivery` chegou a ~3 GB, clones passaram a falhar e o deploy do Pages de 09/12 estourou o tempo. `tools/filter-delivery-noise.py` agora descarta essas publicações (validado na execução de 18/12: "4 arquivo(s) alterado(s) apenas por carimbo… Nada a publicar"). O workflow clona o delivery com `--depth 1` (de ~8 min para ~2 min) e não roda publicações em paralelo.
- O histórico do delivery foi compactado num único commit (e467cb43) com o mesmo conteúdo publicado.
- **Painel online**: `mil-manager-catalog/admin-server/` + `deploy/casaos/`, com login GitHub restrito a uma allowlist, token só no servidor e commits com a pessoa logada como autora. Guia: `mil-manager-catalog/docs/implementacao-online-casaos.md`.
- **Forgejo**: recomendação de manter as origens no GitHub e usar espelhos privados no Forgejo (`mil-manager-catalog/docs/forgejo.md`, `tools/forgejo-mirror.sh`).
- As tarefas agendadas existem e funcionam: `Publish Delivery Differential` roda diariamente às 04:00 UTC e só publica a cada 3 dias; todas as execuções recentes terminaram com sucesso.

## Arquitetura

Fluxo: catalog-source e fontes externas → geradores em mil-manager-catalog → dist/site sanitizados → mil-manager-delivery e GitHub Pages → app no Switch (índices e pacotes).

Há três partes independentes:

- **App** (mil-manager): lê JSON remoto, detecta jogos instalados, apresenta conteúdo, baixa e instala pacotes, mantém cache e recibos no SD.
- **Origem e ferramentas** (mil-manager-catalog): mantém metadados/entradas, curadoria manual, configuração de agregadores, painel administrativo e workflows.
- **Entrega** (mil-manager-delivery): conteúdo público e sanitizado com índices e assets. É a origem que o app deve consumir; não é a pasta para editar o catálogo.

O app não deve depender dos arquivos internos de catalog-source.

## Aplicativo

### Organização do código

- src/main.cpp: inicialização do homebrew.
- src/app.cpp: estado, navegação, listas, pesquisa, diálogos, detalhes e telas.
- src/catalog.cpp, src/cheats.cpp, src/savegames.cpp: parsers dos índices.
- src/installer.cpp: downloads, extração, staging, aplicação, backup/restauração de saves, recibos e remoção.
- src/http.cpp: transporte HTTP(S) e progresso de download.
- src/platform_switch.cpp: serviços de plataforma, descoberta de títulos, ambiente/emulador e leitura de manifesto importado.
- src/config.cpp: leitura e gravação das preferências.
- src/graphics.cpp: renderer e primitives visuais.
- include/mil/models.hpp: modelos compartilhados (índices, entradas/variantes, títulos, configuração e recibo).
- romfs/lang/pt-BR.json e romfs/lang/en-US.json: strings da UI; novas strings devem usar essas tabelas.

O projeto é C++17 e CMake para devkitPro/libnx. Usa libcurl, libarchive e bibliotecas de compressão/TLS do toolchain; font8x8, stb e picojson ficam em external/. MIL_ENABLE_NXLINK é uma opção desligada por padrão.

### Inicialização, catálogo e conteúdo

Na inicialização, o app lê settings.ini, identifica o ambiente e escolhe o método de descoberta da biblioteca. Tenta as URLs de catálogo configuradas, atualiza o cache quando baixa um índice e usa a cópia local quando a rede falha. O catálogo principal alimenta traduções/dublagens e mods; índices de cheats e saves são carregados conforme a seção e o uso. Títulos detectados são combinados com os itens para sugerir conteúdo compatível.

As seções são traduções/dublagens, mods, cheats, jogos salvos e sobre. Um pacote pode declarar minGameVersion, maxGameVersion e/ou exactGameVersions; a comparação de versão tokeniza números. Se a versão instalada for desconhecida/vazia, MatchesCompatibility retorna compatível. Considere isso ao interpretar uma sugestão da UI.

Os índices incluem versão de schema, revisão e data de geração. O índice de cheats pode referenciar summary leve para pesquisa/listagem e arquivos individuais por título/build. O índice de saves organiza variantes por titleId; títulos não detectados continuam pesquisáveis. Não mude nomes/campos de JSON sem atualizar geradores e parsers e validar com o delivery publicado.

### Instalação, remoção e dados locais

Pacotes de tradução/mod são baixados, extraídos em staging e copiados para o destino especificado pelo item. Cheats vão para sdmc:/atmosphere/contents/<titleId>/cheats. Saves seguem fluxo próprio: baixar e extrair, identificar o payload JKSV, guardar cópia local do save existente, aplicar o conteúdo e escrever recibo; a remoção procura o recibo e tenta restaurar o backup.

O código atual define estes caminhos principais em include/mil/config.hpp:

| Dado | Caminho |
| --- | --- |
| Configuração | sdmc:/switch/mil_manager/settings.ini |
| Cache geral e downloads | sdmc:/switch/mil_manager/cache/ |
| Catálogo principal | .../cache/index.json |
| Índices e summary de cheats | .../cache/cheats-index.json e .../cache/cheats-summary.json |
| Índice de saves | .../cache/saves-index.json |
| Títulos detectados | .../cache/installed-titles-cache.json |
| Recibos | .../cache/receipts/ |
| Operações de save | .../cache/save-ops/ |
| Backups de save | .../cache/save-backups/<packageId>/ |

O README antigo dizia que recibos ficavam em sdmc:/switch/mil_manager/receipts/; isso divergia do código e foi corrigido no README e no code-maintenance-guide. Ao solucionar instalação/remoção, use os caminhos do código da revisão compilada no NRO.

O recibo registra pacote/versão, título, raiz e tipo de instalação, URL ou referência do asset, horário, versão do jogo, variante, arquivos afetados e dados de backup/save. Evite remover cache ou recibos manualmente durante uma investigação: sem eles o app pode perder o caminho para remoção ou restauração assistida.

### Configuração e emuladores

settings.ini aceita language, theme, scan_mode e uma ou mais linhas catalog_url. Valores de scan são auto, full, catalog e off. Sem configuração, o app usa PT-BR, tema claro, scan automático e a URL padrão do delivery.

O homebrew não tem acesso direto à biblioteca do host do emulador. Para Ryujinx, catálogo e lista de jogos são exportados/sincronizados antes de abrir o app. As ferramentas atuais do app são tools/mil_emulator_sync.py, tools/sync-emulator.ps1 e tools/start-emulator-with-sync.ps1. O catálogo também mantém ferramentas Ryujinx.

O manifesto importado aceita schemas 1 e 2; v2 carrega metadados de emulador e títulos. O contrato está em docs/emulator-manifest-v2.md no app e no catálogo. Ao alterá-lo, mantenha sincronizados exportador/sincronizador, consumidor src/platform_switch.cpp e documentação.

## Catálogo, admin e publicação

### Fontes e ferramentas

- catalog-source/catalog-metadata.json: nome, canal, revisão e parâmetros globais.
- catalog-source/entries/*.json: entradas de tradução, dublagem ou mod, com variantes e compatibilidade.
- catalog-source/cheats-sources.json e saves-sources.json: fontes/prioridades dos agregadores.
- catalog-source/manual-cheats/ e manual-saves/: correções e itens manuais de prioridade alta.
- tools/generate-index.py: índice principal.
- tools/generate-cheats-index.py: índice/summary/pacote de cheats.
- tools/generate-saves-index.py: índice e pacotes de saves.
- tools/prepare-pages-site.py: saída pronta para publicação.
- tools/prepare_catalog_thumbs.py: preparação de thumbs.
- tools/sync-mil-manager-delivery.ps1: sincronização do delivery.

O painel está em site-src/admin/. O modo principal agora é online (admin-server/, ver acima); como contingência ele ainda pode ser servido localmente por tools/start-admin.ps1 em http://127.0.0.1:8787. Ele usa a API do GitHub e pode criar commit em mil-manager-catalog. O owner, repositório e branch ficam no localStorage; o token GitHub é mantido somente na memória da aba e não é persistido. Ao carregar uma configuração antiga, o código remove o token que estava salvo. O painel edita fontes; os geradores e workflows produzem artefatos finais.

### Publicação automática e manual

- .github/workflows/publish-delivery-differential.yml: no push para main, classifica mudanças e publica diferenças no delivery; main-only cobre índice principal/thumbs e full também regenera cheats/saves. Execução manual/agendada usa publicação completa. Requer secret MIL_DELIVERY_PAT com escrita no delivery.
- .github/workflows/publish-catalog-pages.yml: gera o site e só faz deploy do Pages do catálogo se MIL_ENABLE_CATALOG_PAGES=true.

A documentação operacional existente está em docs/repository-operations.md. Para gerar localmente:

    python tools\generate-index.py
    python tools\generate-cheats-index.py
    python tools\generate-saves-index.py
    python tools\prepare-pages-site.py

Publicação completa manual:

    powershell -ExecutionPolicy Bypass -File tools\sync-mil-manager-delivery.ps1 -Generate -Commit -Push

Para alteração apenas do índice principal e thumbs, o script suporta -MainOnly. Use -BatchPackages apenas em lotes grandes que precisem desse fluxo; o modelo atual deixa traduções/mods/dublagens na origem e publica no delivery índice/thumbs/cheats/saves, sem espelhar delivery/packages.

**Atenção:** o script de sincronização faz reset destrutivo e limpeza do clone delivery antes de copiar artefatos. Não execute em uma cópia atrasada ou com alterações locais não preservadas. Atualize os clones e revise o diff antes de publicar.

### O que é publicado

- index.json: catálogo principal e URLs de download.
- cheats-index.json, cheats-summary.json e manifestos/pacotes de cheats.
- saves-index.json e variantes de saves.
- thumbs e seus manifestos/pacote.
- index.html e .nojekyll para GitHub Pages.

No modelo atual, pacotes de traduções, dublagens e mods ficam no host de origem indicado pelo item; o índice público usa downloadUrl ofuscada, resolvida pelo app na instalação. Ofuscação não é controle de acesso nem proteção criptográfica. Não publique URLs que devam ser segredo.

## Build, validação e release

Requisitos documentados: devkitPro com toolchain/libnx para Switch, CMake 3.20+, e Python 3 para ferramentas locais. A partir da raiz do app:

    cmake -S . -B build-switch2 -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=C:/devkitPro/cmake/Switch.cmake -DDEVKITPRO=C:/devkitPro
    cmake --build build-switch2 --config Release

Artefatos incluem mil_manager.nro, mil_manager.elf e mil_manager.nacp; ROMFS (ícone e idiomas) é embutido no NRO. Confira tamanho/metadata e teste no ambiente pretendido antes de anexar à release. A release publicada é tag v1.0; o CMakeLists.txt agora declara 1.0.0. Aumente a versão antes de cada release.

Não foi identificada pasta de testes automatizados na árvore publicada do app. A documentação exige validação no console e em emuladores. Faça smoke test de boot, conectividade/fallback, pesquisa, download, install/remove de pacote, cheat e backup/restore de save. Confira modo offline e espaço livre. Compilação bem-sucedida não valida comportamento no Switch.

## Divergências e próximos passos

1. ~~Atualizar clones locais de catálogo e delivery~~ (feito em 18/12/2026; o delivery local deve ser recriado raso depois da compactação do histórico).
2. Restaurar `mil-manager-catalog` como privado no GitHub depois de validar o painel online; confirmar que `mil-manager` e `mil-manager-delivery` continuam públicos.
3. ~~Alinhar os caminhos de recibos/configuração nos documentos~~ (feito). O exemplo de `localIconPath` em docs/emulator-manifest-v2.md ainda usa `sdmc:/config/...`; confirme com o exportador antes de mudar.
4. ~~Alinhar project(VERSION) com a release v1.0~~: CMakeLists.txt agora declara 1.0.0 (versão gravada no NACP). Aumente a cada nova release.
5. Definir validação repetível dos parsers/geradores e uma matriz de smoke tests em hardware/emulador.
6. ~~Hospedar o painel~~: implementado em `admin-server/` (login GitHub + allowlist + token só no servidor). Falta a implantação no CasaOS seguindo `docs/implementacao-online-casaos.md` do catálogo.
7. Para qualquer mudança de schema, atualizar documentação, gerador, parser do app e artefatos publicados na mesma sequência.
8. ~~Compactar o histórico do `mil-manager-delivery`~~: feito em 18/12/2026 (commit único e467cb43, mesma árvore de 60ba0f1a). O workflow manual Compact Delivery History fica disponível para repetir no futuro, se precisar.

## Mapa de leitura por tarefa

| Tarefa | Começar por |
| --- | --- |
| Alterar UI ou navegação | src/app.cpp, romfs/lang/*.json |
| Corrigir parsing/campo JSON | include/mil/models.hpp, parser em src/, gerador no catálogo |
| Mudar destino/rollback de instalação | src/installer.cpp, include/mil/installer.hpp |
| Ajustar descoberta/emulador | src/platform_switch.cpp, ferramentas de sincronização, manifesto |
| Editar conteúdo | mil-manager-catalog/catalog-source/, gerador e workflow de delivery |
| Investigar imagem faltando | metadados, preparação de thumbs, site/thumbs/, delivery |
| Preparar build/release | CMakeLists.txt, docs/build-and-release.md, release/tag no GitHub |
| Publicar o painel online no CasaOS | `mil-manager-catalog/docs/implementacao-online-casaos.md` |
| Alterar o servidor do painel online | `mil-manager-catalog/admin-server/` (testes: `python -m pytest`) |
| Investigar publicação/tamanho do delivery | `tools/filter-delivery-noise.py`, workflows do catálogo |
