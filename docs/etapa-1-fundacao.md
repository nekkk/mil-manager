# Etapa 1 — Fundação (branch `next`)

Objetivo: melhorar a base sem mudar o visual, deixando o código pronto para a nova interface.

## Feito

| Item | Detalhe | Como foi verificado |
| --- | --- | --- |
| CI | NRO compilado com devkitPro a cada push na `next`; artefato na execução | GitHub Actions |
| Testes no PC | Parsers (catálogo, cheats, saves), URLs do delivery, compatibilidade/variantes, LRU, encoding do texto | `ctest` no CI |
| Simulador | App real no PC com shim da libnx, roteiros de entrada e capturas (`tests/sim`) | Roteiros `smoke` e `cancel` no CI |
| Cache de imagens | LRU com teto de 24 MB (originais) + 48 MB (redimensionadas); falha não relida a cada quadro | Teste unitário + simulador |
| Miniaturas | Download em `.part` e renomeação ao concluir | Simulador |
| Instalação em segundo plano | Interface continua desenhando durante download/extração | Simulador + ThreadSanitizer |
| Cancelamento | `B` cancela o download; sem pacote, recibo ou arquivo parcial | Roteiro `cancel` (rede limitada) |
| HTTPS verificado | Certificados checados com `romfs:/certs/cacert.pem`; `verify_tls=0` desliga | Simulador (bundle válido e inválido) |
| Textos | ~35 mensagens com `?`/`Ã§` no lugar de acentos corrigidas; teste impede regressão | `check_text_encoding.py` |
| Rótulo de fonte | Console mostrava "Catálogo sincronizado do emulador" | Simulador |
| Código | URLs do delivery e compatibilidade saíram do `app.cpp` para `src/core/` | Testes + simulador |

## Medições (PC, picojson)

| Arquivo | Tamanho | Leitura | Pico de memória |
| --- | --- | --- | --- |
| `index.json` | 258 KB | 2 ms | — |
| `cheats-summary.json` | 3,6 MB | 42 ms | — |
| `cheats-index.json` | 10 MB | 140 ms | ~75 MB |

Decisão: a troca do leitor JSON fica para a etapa 2, junto com a reorganização do carregamento de dados.
O ganho existe, mas não é o gargalo principal hoje.

## Para validar no console e no emulador (marco da etapa)

1. Abrir o app, navegar pelas 5 seções, buscar com `+`.
2. Instalar e remover uma tradução; durante o download apertar `B` em outra tentativa.
3. Ver se o catálogo carrega online (agora com verificação de certificado; requer relógio do console correto).
4. Navegar bastante pelas capas e conferir se não fica lento nem fecha.
5. Instalar um cheat e um save (partes que o simulador não cobre por completo).

## Pendências conhecidas

- Downloads de pacotes hospedados no MEGA usam HTTP (padrão do MEGA, conteúdo cifrado) e o catálogo não
  publica hash dos pacotes. Proposta: o gerador do catálogo publicar `sha256` por pacote e o app conferir.
- Separar o restante do `app.cpp` (dados, instalação, desenho) acontece junto com a etapa 2.
