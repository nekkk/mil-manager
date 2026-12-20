# mil-manager

## MIL Hub 2.0

Novidades do app da MIL:

- nova interface
- facilidade para ordenar o catálogo
- instalação de NSP através da aba "Sobre"
- atualização automática de versões do aplicativo

Baixe o `mil_hub.nro` na [release mais recente](https://github.com/nekkk/mil-manager/releases/latest) e copie para `sdmc:/switch/mil_hub/`. As próximas versões chegam pelo próprio aplicativo. O código do MIL Hub fica na branch [`next`](https://github.com/nekkk/mil-manager/tree/next); a versão 1.0 continua disponível na release `v1.0`.

---

Aplicativo homebrew para Nintendo Switch focado em listar, baixar e instalar:

- traduções e dublagens
- modificações
- trapaças
- jogos salvos

O app consome catálogos sanitizados publicados em `mil-manager-delivery`. Este repositório público fica focado no código do aplicativo, documentação e releases.

## Início Rapido

Build local:

```powershell
cmake -S . -B build-switch2 -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=C:/devkitPro/cmake/Switch.cmake -DDEVKITPRO=C:/devkitPro
cmake --build build-switch2 --config Release
```

Artefato principal:

- [mil_manager.nro](C:/Users/lordd/source/codex/mil-manager/build-switch2/mil_manager.nro)

Release oficial atual:

- tag `v1.0`
- assets publicados na GitHub Release do repositório `mil-manager`

Catálogo default atual:

- [https://nekkk.github.io/mil-manager-delivery/index.json](https://nekkk.github.io/mil-manager-delivery/index.json)

## Documentação

Contexto técnico para continuidade:

- [continuidade-tecnica.md](docs/continuidade-tecnica.md)

Visão geral:

- [features.md](C:/Users/lordd/source/codex/mil-manager/docs/features.md)
- [build-and-release.md](C:/Users/lordd/source/codex/mil-manager/docs/build-and-release.md)
- [app-structure.md](C:/Users/lordd/source/codex/mil-manager/docs/app-structure.md)
- [code-maintenance-guide.md](C:/Users/lordd/source/codex/mil-manager/docs/code-maintenance-guide.md)
- [technical-stack.md](C:/Users/lordd/source/codex/mil-manager/docs/technical-stack.md)
- [credits-and-references.md](C:/Users/lordd/source/codex/mil-manager/docs/credits-and-references.md)

Operação:

- [tools-and-operations.md](C:/Users/lordd/source/codex/mil-manager/docs/tools-and-operations.md)

Schemas e notas específicas:

- [emulator-manifest-v2.md](C:/Users/lordd/source/codex/mil-manager/docs/emulator-manifest-v2.md)

## Repositórios

- `mil-manager`: codigo-fonte publico do app, releases e documentacao
- `mil-manager-catalog`: fonte do catálogo, painel admin (online) e geração dos índices — repositório privado
- `mil-manager-delivery`: artefatos sanitizados publicados para consumo do app

## Estrutura Local Importante

No SD:

- `sdmc:/switch/mil_manager/`
- `sdmc:/switch/mil_manager/cache/`
- `sdmc:/switch/mil_manager/cache/receipts/`

Configuração:

- `sdmc:/switch/mil_manager/settings.ini`

## Emuladores

O homebrew não enxerga sozinho a biblioteca do host. O fluxo suportado é sincronizar o catálogo e a biblioteca antes de abrir o app:

```powershell
python tools\mil_emulator_sync.py --emulator auto
powershell -ExecutionPolicy Bypass -File tools\sync-emulator.ps1
powershell -ExecutionPolicy Bypass -File tools\start-emulator-with-sync.ps1
```

Detalhes e cuidados operacionais:

- [tools-and-operations.md](C:/Users/lordd/source/codex/mil-manager/docs/tools-and-operations.md)
