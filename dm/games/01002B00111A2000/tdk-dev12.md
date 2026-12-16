# Age of Calamity · Auditoria cruzada do Temporal DiagKit dev12

**Decisão de engenharia.** Manter a orientação vertical do viewport para este caminho e encerrar a busca indiscriminada por velocidade nativa. O sinal da câmera já permite testar a composição. Antes de acumular história, verificar a correspondência entre cor e profundidade no fim da cena 3D. A captura antecipada de Z precedeu a última escrita de profundidade em **14 a 20 passes nos 128 quadros**. Isso pode deixar objetos visíveis sem profundidade correspondente. A distância em passes por si só não demonstra alteração em cada pixel.

A apresentação desta execução continuou em SGSR1. O ensaio não acionou a reconstrução temporal no jogo. Esta auditoria acrescenta análise offline e testes. O binário observado é o da revisão `0068868503af`.

## Evidência e limites

- Título `01002B00111A2000`, atualização 1.3.0 / 327680, Build ID `C3CF52BF2B05D731`. Samsung SM-S928B, API 37, Adreno 750, Turnip Adreno Driver T31v2, Android 0.2.1-dev12. Somente esse driver foi observado.
- O JSONL do ZIP de esquema 6 passou na verificação SHA-256. Os 11.115 eventos coincidem em ordem, tipo e campos com o log de lançamento. São duas representações da mesma execução. Zero malformados e zero truncamento do arquivo. Houve limites de instrumentação dentro dos quadros.
- 4 fases, cada uma com 1 descoberta e 32 quadros gravados. 128 poses com consenso, 124 pares tardios válidos e 116 campos densos validados. As fases descrevem os avisos mostrados ao jogador. Nenhum sensor confirma que ele executou exatamente cada movimento.
- A sessão é parcial. Nos quadros 1387, 1393, 2025 e 2027, todos os 15, 15, 19 e 20 prefixos, respectivamente, estavam pendentes de GPU para a leitura antecipada. Sem dois votos em CPU no passe 18, o produtor rejeitou o par. Os quatro quadros seguintes a essas falhas reiniciaram o histórico. Preservar a rejeição. Usar o consenso obtido depois da fence como se estivesse disponível no passe 18 seria um erro temporal.
- Os relatórios anteriores indicavam também lacunas de testemunhos nas fases 1 e 4 por exigir 31 conjuntos mesmo quando o produtor pulou pares. A correção compara os testemunhos com os pares efetivamente produzidos e conserva os erros de validação. A nova lista de cobertura é `motion_1` e `motion_4`. Todos os 116 pares aceitos têm testemunhos íntegros.

## Orientação e movimento

| Fase solicitada | Pares | Cobertura Z | Acordo Z | Vitórias, empates, derrotas contra Y oposto | Contra posição fixa |
|---|---:|---:|---:|---:|---:|
| Parada | 27/31 | 90,18% | 92,54% | 2 / 24 / 1 | 5 / 21 / 1 |
| Rotação lenta | 31/31 | 86,84% | 88,69% | 31 / 0 / 0 | 27 / 3 / 1 |
| Personagem | 31/31 | 88,31% | 92,87% | 31 / 0 / 0 | 31 / 0 / 0 |
| Combate | 27/31 | 86,69% | 78,01% | 27 / 0 / 0 | 27 / 0 / 0 |

O cálculo usa posição anterior menos atual em pixels de renderização. Em cada par, só entram na comparação com um controle os pontos válidos para ambos. A vitória requer mais acertos exclusivos da hipótese escolhida. Os conjuntos de pontos diferem entre controles. As três fases com movimento deram 89 vitórias em 89 pares contra a inversão alternativa e 85 vitórias, três empates e uma derrota contra posição fixa. Os quadros adjacentes são correlacionados. A superioridade geométrica nesta sessão não mede qualidade visual ou precisão do personagem.

| Fase | Escolhido / Y oposto | Pontos comuns | Escolhido / parado | Pontos comuns |
|---|---:|---:|---:|---:|
| Parada | 92,90% / 92,90% | 26.453 | 93,03% / 93,01% | 26.178 |
| Rotação | 89,39% / 85,46% | 29.036 | 89,45% / 87,21% | 29.031 |
| Personagem | 93,58% / 89,03% | 29.459 | 93,61% / 83,87% | 28.910 |
| Combate | 78,68% / 64,39% | 24.383 | 78,73% / 69,54% | 24.636 |

Em 130.500 centros de controle, 101.352 concordaram, 13.454 divergiram, 15.380 ficaram em bordas, 299 fora da imagem e 15 indefinidos. O acordo foi 88,28% sobre 114.806 comparáveis. A leitura independente de 5.220 pontos exportados encontrou 3.991 acordos, 539 divergências, 686 bordas e 4 não comparáveis. Os 518 pontos com dilatação são um subconjunto desses pontos. O erro máximo da reprojeção offline contra o centro FP32 foi 0,001252 px, arredondado para cima. O controle CPU/GPU interno teve máximo de 0,000187 px. Divergir no teste de Z é diferente de falhar ao reproduzir o cálculo.

A rotação média medida pelo campo na dev10 foi 23,68 px e na dev12, 1,71 px. Portanto, atribuir a melhoria inteira entre sessões à correção de Y seria injustificado. A comparação simultânea dentro da dev12 é a evidência mais forte.

## Câmera, interface e ponto de integração

1. Em 2.391 registros de uniformes, 2.125 tiveram divergência de região ou tamanho durante a observação. O segundo prefixo elegível confirmou a mesma VP em 1.882 casos. Nos outros 509 registros não há segundo prefixo. Uma segunda região igual reforça a hipótese de câmera compartilhada. O teste não valida todas as instâncias.
2. Nenhum candidato de projeção pura nos prefixos observados, nenhuma chamada explícita de reconstrução registrada e nenhum ajuste Halton de 8 ou 16 fases passou. O erro de ajuste ficou próximo de 0,375 px para o filtro de 0,025 px. O jitter ainda pode ocorrer depois da VP, em outro estágio ou por outra sequência. Não ativar deslocamento global da interface.
3. O coletor de HUD registrou 7.694 draws em 1.700 passes candidatos sem perdas declaradas nesse contador. O grafo detalhado teve 2.524 eventos descartados por seus próprios limites. Em 100 quadros houve dois passes candidatos a 1920×1080. Em outros 28, três. Nos 128 quadros, os candidatos nessa resolução começam no primeiro draw de cada passe e compartilham uma mesma vista dentro do quadro. Blend sem Z também pode representar efeitos. Isso ainda não identifica a máscara da interface.
4. Nos 12 quadros com grafo detalhado, a consulta local observou a mesma sequência. Um alvo de cor 1440×810 é lido numa operação que grava 1920×1080. Outra lê esse intermediário e grava a vista 1920×1080 que recebe posteriormente os candidatos a HUD. O primeiro quadro detalhado apresentou passes 50, 51, 53 e depois 55, 56 e 63. A ordem varia. A consulta usa serial, geração, dimensões, mip, camada, formato da vista, descarte e acessos observados. Ela rejeita escritas intermediárias detectadas. Os outros 116 quadros não têm o grafo detalhado. Cópias, acessos não observados e efeitos anteriores ainda podem mudar a interpretação.
5. O primeiro local a inspecionar é **a entrada da operação de 1440×810 para 1920×1080**, preservando as operações posteriores. Comparar em modo diagnóstico a cor anterior à ampliação, a mesma vista após a composição e as versões antecipada e tardia de Z. Conferir movimento de câmera, personagem com câmera parada, efeitos e texto. Determinar se a operação original também faz correção de cor ou outro pós-processamento antes de substituí-la. Não ligar um passe por número fixo.
6. Os 90.621 registros repetidos em 161.047 draws indexados elegíveis e 84 esgotamentos da tabela impedem usar a chave atual como identidade única de objeto. Priorizar uma família com pose anterior verificável e rejeitar topologia ou associação ambígua. Esses contadores não estimam o número de objetos.

## Comparação direta com implementações

| Fonte consultada | O que ela demonstra | Consequência para o fork |
|---|---|---|
| [Qualcomm SGSR2 Convert](https://github.com/SnapdragonGameStudios/snapdragon-gsr/blob/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v2/include/glsl_3_pass_cs/sgsr2_convert.comp#L54-L98) | Usa a profundidade próxima e `clipToPrevClip` quando a velocidade codificada falta. A orientação de Y é explícita. | A evidência sustenta `flip_y=1` nessa vista. O shader de referência considera Z convencional nesse trecho. O D24 invertido do fork exige máximo local. |
| [AMD FSR2 Depth Clip](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/master/src/ffx-fsr2-api/shaders/ffx_fsr2_depth_clip.h#L29-L65) | Pondera a vizinhança bilinear e calcula separação em espaço de vista com projeção e resolução. | Comparar em paralelo com o limiar atual de Z antes de alterar a métrica. Um limiar diferente impede comparação direta com este ensaio. |
| [DittoSR](https://github.com/Vancete/DittoSR/blob/fa2b9ed4480ee0d3d3d55633960d28aa313baa74/shaders/motion_core.hlsli#L13-L42) | Combina mudança do movimento, desoclusão e luminância temporal. | O campo atual contém confiança geométrica. Para combate faltam luminância e rejeição de transparências validadas. |
| [GTA SA recompilado](https://github.com/batinium/gta-sa-ps2-recompiled/blob/31f757c950ad53157d8df78aabfbde01f40417e8/src/render/shaders/gs_draw.hlsl#L286-L300) e [ps_motion](https://github.com/batinium/gta-sa-ps2-recompiled/blob/31f757c950ad53157d8df78aabfbde01f40417e8/src/render/shaders/gs_draw.hlsl#L653-L680) | Jitter seletivo em clip, posição anterior e repetição de testes de visibilidade. | Reconstruir apenas objetos com histórico demonstrado. Garantir a mesma cobertura de alfa nos dois passes. |
| [SpartanPort](https://github.com/FelipePrado0/SpartanPort/blob/main/docs/motion_vectors.md#L7-L16) | O autor restringiu o segundo passe a candidatos com ossos ou poses por custo e usou Z para oclusão. | Medir no Adreno antes de ampliar a cobertura. Os limiares de tamanho e FPS do outro jogo não são transferíveis. |
| [DQXI S](https://github.com/eduaguiar122/N-Plus-Recomp-DQXI-SGSR2/blob/codex/vetores-sgsr2-2026-12/sgsr2/reports/2026-12-10/VETORES_RESULTADO.md#L56-L64) | Distingue câmera de objetos e identifica jitter e máscara reativa como pendências. | Manter esses critérios separados da cobertura matemática da câmera. |
| [Fenyx FXCap](https://github.com/eduaguiar122/Fenyx-Android-Native/blob/nplus/fenyx-creator/docs/17-fxcap.md#L42-L48) | Captura estados finais de passes e buffers. A reutilização de uma vaga pode preservar somente o último estado. | Separar as versões da mesma vista antes e depois da composição em uma futura captura seletiva. |
| [Polar, No Man’s Sky](https://github.com/eduaguiar122/Polar/blob/c4613d2e043ecb43ceb4b0db0de13403a192cd5b/dm/games/0100853015E86000/README.md#L34-L40) | Registra riscos de profundidade e vistas de armazenamento na cadeia FSR2. | Conferir formato da vista e da alocação, sub-recurso e geração. Não transferir o tratamento de D24 sem stencil para D24S8 por analogia. |

O [Convert do fork](../../../dm/gfx/vk_android/gsr2/gsr2_convert.comp) lê uma textura de velocidade e já faz a mudança de unidade com `-2 * p.mvs`. O caminho [vka_dlss_run](../../../dm/gfx/vk_android/vka_dlss.c) monta as escalas e recebe jitter da chamada do jogo. O [produtor diagnóstico](../../../dm/gfx/vk_android/vka_tdk_motion.inc) grava um buffer temporário. A apresentação precisa de uma interface de recurso sincronizada, conversão de unidades uma única vez, dados válidos a tempo, reset e fallback espacial. A execução do produtor não conecta automaticamente esses caminhos.

## Desempenho e reprodução

Nas janelas de ritmo que terminam entre os quadros 1381 e 2133, a execução relatou 29,4–30,2 FPS e tempo ocupado de GPU p90 de 19,1–26,5 ms. São médias de janelas mistas. Uma janela posterior terminou no quadro 2447 com 4,0 FPS e a seguinte registrou 29,5 FPS. O log também contém avisos sobre quads indiretos e ID de textura além da tabela. Não há erro fatal explícito no trecho. Não há medida isolada de custo da sonda, garantia de estabilidade ou teste de reconstrução temporal no aparelho.

Na raiz da revisão, com Python 3.9 ou posterior, use os arquivos locais originais. O relatório agregado não contém os prefixos de uniformes, as matrizes da sessão, os testemunhos brutos ou os dados pessoais do log.

    python3 peanuts/scripts/tdk_audit.py captura.zip execucao.log.txt > resultado.json
    python3 peanuts/tests/test_tdk_audit.py

[Agregados desta execução](tdk-dev12.json) · [Contrato e testes do coletor](../../../peanuts-docs/reference/temporal-diagkit.md)
