# Temporal DiagKit dev18 · capturas da dev17 no aparelho

[Simulador do fluxo dev18](android.html) · [Parecer dev17](../tdk17/README.md) · [dev16](../tdk16/README.md)

**Base.** A dev17 (`a5e0d52f`) rodou no aparelho em quatro capturas seguidas. As correções desta rodada estão em `review/temporal-diagkit-dev18`, em dois commits sobre `a65cf90d`. O APK dev18 foi gerado de `56fc7eb8`. Este documento traz só agregados: logs, ZIPs e endereços ficam fora do repositório.

**Condições.** Galaxy S24 Ultra, Turnip T31v2, Age of Calamity `C3CF52BF2B05D731`, 30 fps em painel de 60 Hz, com resfriador externo ligado o tempo todo. A ordem foi B1 → C1 → C2 → B2: primeiro B−C, depois o inverso.

## Em uma linha

**As duas capturas C não testaram o SGSR2.** Ao desinstalar a dev16, o Android apagou as preferências e o jogo voltou à escala 1x. Nessa escala, a passada que o modo C substitui não existe. Já o aviso nas fases 3 e 4 da C2 veio de outra causa: uma fragilidade antiga na identidade do perfil de profundidade (F15). Não tem relação com a temperatura nem com o resfriador.

## 1 · O que as quatro capturas mostram

| | B1 | C1 | C2 | B2 |
|:--|:--|:--|:--|:--|
| Modo no ZIP | `motion` | `sgsr` | `sgsr` | `motion` |
| Escala do jogo (log) | 1x | 1x | 1x | 1x |
| Poses com consenso por fase | 64/64/64/64 | 64/64/64/64 | 64/64/**61**/**63** | 64/64/64/64 |
| Pares de movimento verificados | 231/252 | 234/252 | 244/252 | 245/252 |
| Linhas SGSR2 `ok` | — | **0**/252 | **0**/252 | — |
| Gate dominante do SGSR2 | — | `reader` 131, `viewport` 103, `view` 18 | `reader` 244, `view` 4 | — |
| Intervalo entre fases (s) | 10,0 / 10,0 / 10,1 | 10,0 / 10,1 / 10,1 | 10,1 / 10,1 / **30,8** | 10,1 / 10,1 / 10,2 |
| Térmico nas janelas de jogo | 1 | 1 | 2 | 2 |
| Teto de GPU (MHz, em ordem) | 1000 → 366 | 1000 ↔ 366 | 1000 → 422 | 629 → 422 |
| GPU p50 nas janelas de jogo (ms) | 22,2 | 29,1 | 17,2 | 23,2 |

As linhas de ambiente das quatro capturas são idênticas entre si. Comparadas às da dev16, diferem só na versão e na ausência de `DM_RES_SCALE=810p-1080p`. O resfriador manteve o status térmico em 1 nas duas primeiras capturas, mas o teto de clock da GPU caiu para 366–422 MHz em todas. As capturas não servem para medir C−B: em 1x o modo C não despacha o SGSR2 e só copia a entrada de 1440×810.

## 2 · Defeitos novos

| ID | Severidade | Local | Sintoma | Causa | Correção | Estado |
|:--|:--|:--|:--|:--|:--|:--|
| F14 | Alta (bloqueia C) | `TemporalDiagKit.java`, `GameActivity.java`, `tdk_audit.py` | C1 e C2 sem nenhuma saída SGSR2; `scale=unknown` no ZIP | Com 1x, a passada seguinte à produtora de 1440×810 continua em 1440×810. O jogo só sobe para 1080p na composição final, e o kit nunca acha a leitora 1440×810 → 1920×1080 | O kit lê a escala da execução e recusa C fora de 810p → 1080p, com aviso. Mostra a escala no diálogo, grava no `session.json`, e o auditor reporta `scale` e a pendência `scale` | `6e6afcef`, `56fc7eb8`; falta o aparelho |
| F15 | Média | `vka_diagkit.inc` 314–321 (`td_draw`), 83–87 (`td_finish`) | C2, fases 3 e 4: 3 + 1 quadros `profile_changed`, 61 e 63 poses. A espera esgotou as 16 tentativas e o app avisou "Fase N sem confirmação completa" | A passada é identificada pelo shader de vértice do **primeiro** draw. Em cena esparsa (13–22 draws, contra 30–60 nas outras fases), o prepass às vezes começa por outro shader e às vezes vem em duas passadas sobre a mesma profundidade. O quadro se perde e o perfil troca para o outro shader | Proposta: aceitar a passada do perfil (mesmo tamanho, formato e cores) quando o shader do perfil aparece num dos primeiros draws. Testar no `diagkit_mock.c` com o primeiro draw de outro shader, depois no aparelho | Proposta |

**Contraevidência para F15.** Nenhuma das 16 fases das capturas dev14–dev16 nem das outras 14 fases da dev17 teve `profile_changed`. Nas fases afetadas, o perfil alternou entre dois shaders, sempre com o mesmo alvo de 1440×810 sem cor. A perda foi de 4 dos 512 quadros medidos em C1 + C2. Por isso C2 tem 248 linhas SGSR2, e não 252.

## 3 · Correções da dev17 conferidas no aparelho

| Correção | Resultado |
|:--|:--|
| F2 · rejeitar alvos quadrados e retrato (`4dd71a0e`) | Fase 1 dos dois B com perfil de 1440×810 e 64/64 poses (a dev16 B escolheu a sombra de 1024×2048 e teve 0) |
| F1 · fase sem consenso não aborta a auditoria (`e21eb65a`) | C2 auditada inteira, com `consensus_3` e `consensus_4` nas pendências |
| F5 · contador `both` (`ffe1f85d`) | Presente nas 16 fases |
| F10 · espera e aviso de fase (`d84e799c`) | Em C2, o aviso "sem confirmação completa" saiu depois de 16 tentativas e a captura seguiu para a fase 4. Nenhuma interrupção nas quatro capturas |
| F7 · histórico após saída rejeitada (`993ac201`) | Não verificável: nenhuma saída SGSR2 |
| F11 · kit aberto durante a captura (`a5e0d52f`) | Sem evidência: o aviso não deixa linha no log |

## 4 · Próximo experimento mínimo

1. Instale a dev18 **por cima** da dev17, sem desinstalar. É o mesmo pacote e a mesma assinatura, então as preferências e o pack ficam.
2. Em Age of Calamity › Imagem, escolha **Escala de resolução → 810p → 1080p** e reinicie o jogo. O diálogo do kit deve mostrar "Escala desta execução: 810p → 1080p".
3. Rode B e C no mesmo trecho, com o resfriador, e guarde log + ZIP de cada um.

Resultado esperado: C com 63 linhas `ok` nas fases 2 e 3, como na dev16; `scale=810p-1080p` no ZIP; e a primeira verificação de F7 no aparelho. Se uma fase avisar sem confirmação, a auditoria diz se foi `profile_changed` (F15).

## Verificação desta rodada

- `diagkit.sh`, `test_tdk_audit.py` (17 testes) e `test_tdk16.py` passam.
- Simulador dev18 no Playwright: 6 tamanhos de tela e 10 cenários, incluindo C recusado em 1x, B em 1x e C em 810p → 1080p. Zero falhas.
- As seis capturas de aparelho foram reauditadas. As duas C da dev17 recebem `scale=1` e a pendência `scale`; as da dev16, `scale=810p-1080p`, sem pendência nova.
- APK `Peanuts-0.2.1-dev18.apk`: pacote `dev.nxnative.android.peanutsdev`, versionCode 200117, a mesma chave de depuração descartável da dev17 (`51e7e7e7…0e16`), sha256 `bdc92acb193193218cebf0f0b453d72ae91045dbe8f29a23e68fc696d7938315`. Na varredura, nenhum caminho de build nem dado pessoal; só a lista de autores do próprio CPython.
- Não rodou no aparelho: a trava, o campo `scale` e F15.
