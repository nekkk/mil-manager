# Branches, congelamento e regressão

Decisão de 19/12/2026: a versão atual foi congelada antes da modernização e nada publicado foi substituído.

| Referência | Para que serve |
| --- | --- |
| `main` | Versão estável publicada (release `v1.0`). Não recebe a modernização até ela estar validada. |
| `legacy/v1` | Congelamento exato do `main` em `db5d1ef` (19/12/2026). Não deve receber commits. |
| `archive/1.4`, `archive/v1.4-on-demand-summaries` | Commits que só existiam em tags locais e não estão no histórico do `main`; preservados no GitHub. |
| `next` | Modernização (etapas do plano). Cada push compila o NRO e roda os testes de PC, sem criar release. |
| tag `v1.0` / release v1.0 | Intocadas. |

As tags locais `1.4`…`1.8.1`, `V1`…`V1.4-on-demand-summaries` continuam no clone local. As que estão no histórico do `main` podem ser recriadas a qualquer momento; as duas fora dele estão nas branches `archive/*`.

## Como testar uma build da `next`

GitHub → Actions → **Build** → execução desejada → artefato `mil_manager-<sha>` (contém `mil_manager.nro`). Copie para `sdmc:/switch/mil_manager_next/` para não sobrescrever o app estável.

## Como regredir

- Interface/código: `git checkout legacy/v1` (ou `main`) e compilar; ou usar o `.nro` da release v1.0.
- Descartar a modernização inteira: basta não mesclar `next` no `main`.
- O catálogo (`mil-manager-catalog`) e o delivery não mudam por causa da modernização; mudanças de schema, quando houver, serão aditivas para o app v1.0 continuar funcionando.

## Testes no PC

```bash
cmake -S tests -B build-host && cmake --build build-host && ctest --test-dir build-host --output-on-failure
build-host/parse_benchmark <pasta com index.json, cheats-index.json, cheats-summary.json, saves-index.json>
```
