# SGSR2 no lugar da escala do jogo (modo D) · etapa 1: especificação

[Índice das etapas](README.md) · [Auditoria de viabilidade](../tdk19/README.md)

Esta especificação junta o que o Peanuts já mediu com o que outros projetos fizeram ao pôr um upscaler temporal em jogos que não têm vetores de movimento, jitter nem TAA. Ela traz só agregados e código público ou do próprio fork, sem logs, matrizes, endereços nem dados de jogo.

## 1 · Objetivo

Substituir a ampliação bilinear de 1440×810 para 1920×1080 que o passe leitor do jogo faz por SGSR2 temporal, **no mesmo quadro**. O tonemap e a gradação do jogo, a composição sRGB e o HUD nativo ficam intactos. Desligado, o replay se comporta exatamente como hoje.

Parâmetros fixos: Galaxy S24 Ultra (Adreno 750, Turnip T31v2), Age of Calamity 1.3.0, build `C3CF52BF2B05D731`, escala `810p-1080p`, 30 fps num painel de 60 Hz, geração de quadros desligada, pack reaproveitado, sem root.

## 2 · Cruzamento com os projetos de base

| Projeto | O que fez | O que adotamos | O que não adotamos |
|:--|:--|:--|:--|
| **Peanuts `vka_dlss.c`** (produção) | NVN2 DLSS → SGSR2 3-pass no mesmo quadro: convert, activate, upscale, RCAS, inverso do tonemap, cópia para a saída. Tem ajustes por clareza (`G_TUNES`), sinais de jitter e movimento, e a linha Upscaler do launcher com Motion clarity e Temporal sharpness (`DlssTune`) | **O núcleo do modo D.** Mesmos pipelines, imagens de trabalho, ajustes e UI. O que muda é a origem do movimento: da câmera, não de vetores do jogo | — |
| **Polar** (`c4613d2`) | Mesma base de `vka_dlss.c` e `gsr2/`, sem os acréscimos do TDK. Nota de renderização: a cor entra pela view da textura (sRGB decodifica) e a saída sRGB é codificada no último passe. Um bug de formato D24 fez quadros alternados corromperem o histórico temporal | Ler a cor pela view da textura do jogo e testar o formato de profundidade antes de confiar no histórico | A captura NVNCAP fica para depuração, fora do caminho do quadro |
| **DiagKit `research/aoi-switch2-sgsr2`** (AoI, sequência de AoC) | Contexto SGSR2 com API C gravando no command buffer do chamador. Referência de reprojeção em double (GPU × CPU p95 0,011 px). Achados: o patch de Z reverso do README do SGSR2 desliga a desoclusão (é preciso a variante `full`); o depthclip dispara com a velocidade da câmera (5% parado, 64% a 1×); o upstream lê fora da imagem na última linha e coluna; ganho de só +0,3 dB a 1,2× sem jitter; sem velocity, objeto em movimento erra p95 8 px. ADR 0005: substituir o passe de escala dentro do replay, com chave desligada por padrão e queda para o caminho original | Nosso `gsr2_activate` já usa `max(prev, depth)` (variante `full`) e lê com `clamp`, então os dois defeitos não se aplicam. Adotamos o ADR 0005 como desenho, os critérios G0–G4 e o jitter por deslocamento de viewport como opção experimental | A estimativa de custo de 1,2–1,4 ms, tirada dos números da Qualcomm. Medimos 5,36 ms p50 a 366 MHz no próprio Adreno 750 |
| **pinyon-shift** (recomp de Forza, `850518c`) | Jogo sem MV, jitter nem TAA. Câmera tirada das matrizes dos draws, com corte resetando o histórico quando algum elemento varia mais de 0,25. Vetores de câmera num passe compute. Jitter Halton(2,3) com `ceil(8·razão²)` amostras somado ao `ndc_offset` só nos draws de cena: de +3,6 a +5,3 dB em regiões estáticas. Movimento por objeto via variante de shader com slot por pixel. Motion blur e DOF desligados enquanto o temporal roda. Reset só em cortes e redimensionamento | Câmera, reset por corte e vetores na GPU (D1–D2). Jitter na etapa D4, restrito aos draws com teste de profundidade no alvo da cena, com o sinal conferido numa cena parada | Movimento por objeto (variante em todo shader de cena e mudança da cadeia de shaders) e desligar blur/DOF (patch de perfil). Os dois ficam fora desta rodada |
| **dbz-bt4-recomp** (PS2, Android) | SGSR2 3-pass por padrão no Adreno (ID 0x5143) e FSR 2 como reserva. Descriptor sets clássicos, porque descriptor buffers dão falha no Adreno. A margem térmica limita o upscaler antes de o sistema estrangular. ADPF e categoria de jogo | Guarda térmica e de tempo (R8). Seguimos com push descriptors e sets clássicos, como o replay já faz | FSR 2 (o FSR 3.1 do Peanuts já cobre a reserva) |
| **Gears of War 2 PC port** (Android, `856ba3a`) | No Android só tem escala espacial na apresentação (FSR 1 e SGSR 1). Sem FSR 2/3. Mede com A/B/B/A, celular frio e janelas silenciosas | O método de comparação A/B/B/A no teste único do aparelho (D5) | Escala espacial na apresentação: já existe no Peanuts e não é temporal |
| **DQXI-Android-Lab + UE4.18-DQXI-SGSR2** | Mesmo quadro geral: tonemap → AA de borda → escala → HUD, sem velocity e sem jitter. Decisão: SGSR2 3-pass com reprojeção de câmera, 2-pass só com velocity real. Tamanho e variante separados no A/B | A regra de variante (3-pass primeiro). Medir se o leitor também faz AA antes de ligar (R16) | — |
| **gt-2-pc** | Port nativo sem upscaler temporal | Nada | — |
| **snapdragon-gsr `d926f074`**, exemplo Vulkan da Qualcomm, AMD FSR 2.2.1 | Convert por reprojeção `clipToPrevClip` sem velocity; Kfov; ordem cena → HUD → SGSR2 | O convert por profundidade e `clipToPrevClip` do upstream no lugar da textura de velocity | — |

**Precisão na GPU.** O Adreno 750 não tem float64. Numa câmera sintética com o FOV do jogo (61,5° horizontal) e a origem do mundo a cerca de 6·10⁴ unidades, `prev · inv(cur)` em float32 com pivoteamento parcial erra no máximo 0,08 px (1440×810, cinco casos de movimento). Recentrar no olho da câmera não melhora em todos os casos. Basta Gauss-Jordan com pivoteamento num despacho de uma invocação ([precision.py](precision.py)). Isso corrige a [auditoria](../tdk19/README.md), que pedia a decomposição.

## 3 · Requisitos verificáveis

| ID | Requisito | Verificação |
|:--|:--|:--|
| R1 | Chave `DM_VK_SGSR2` desligada por padrão. Desligada, nenhum gancho novo grava comandos | `run.sh` no lavapipe: a imagem final sai igual bit a bit com e sem o build novo, com a chave desligada |
| R2 | Só liga com `DM_RES_SCALE=810p-1080p`. Em qualquer outra escala, registra o motivo e fica desligada | Teste de unidade da regra e linha de log |
| R3 | Mesmo quadro: o SGSR2 é gravado no command buffer do quadro, entre o fim do passe produtor e o draw do leitor. Nada depende de uma cerca posterior | Teste sintético: a saída que o leitor amostra no quadro N vem da cor do quadro N |
| R4 | Entradas: a imagem produtora (B10G11R11 1440×810) e a profundidade do prepass do mesmo quadro (D24S8, Z reverso), lidas direto, sem cópia para buffer | Inspeção dos comandos gravados no teste |
| R5 | Câmera: a matriz de vista-projeção é lida na GPU, do UBO do jogo, no binding, offset e orientação confirmados pela decodificação pós-cerca. `clipToPrevClip` é calculado na GPU e a matriz anterior fica num buffer próprio. Se a decodificação falhar na GPU, o quadro reinicia o histórico | Teste com UBO escrito pela GPU (`vkCmdUpdateBuffer`) e comparação com `vt_reproject` (≤ 0,1 px) |
| R6 | Saída: imagem HDR linear 1920×1080, com o inverso do tonemap feito no RCAS. O descritor do leitor passa a apontar para ela **antes** do envio (gancho antes de `vkCmdPushDescriptorSetKHR`; o `td_draw` atual roda depois do draw) | Teste: o leitor amostra a saída, e com histórico zerado o resultado bate com a escala espacial |
| R7 | Queda por quadro: se qualquer gate conhecido ao gravar falhar (produtor, leitor previsto, profundidade, slot da câmera ainda não confirmado, área ativa, recursos), o leitor recebe a textura original e o quadro sai como hoje. O que só a GPU sabe, como a câmera do quadro, vira reset (R9), não queda | Teste por gate com a causa no log |
| R8 | Guarda de tempo: se o tempo de GPU do quadro mais o custo medido do SGSR2 passar do teto de 33,33 ms em p90 numa janela de 2 s, o modo D se suspende, com histerese, e volta quando houver folga | Teste do controlador com séries sintéticas; no aparelho, linha de log com os estados |
| R9 | Reset do histórico. Na CPU, ao gravar: primeiro quadro, descontinuidade já conhecida, mudança do tamanho da alocação, primeiro quadro depois de uma queda (`gap`) e volta da guarda (`resume`). Na GPU, no passe da câmera do mesmo quadro: corte (o eixo de visão gira mais de 0,25 rad, ou a focal muda mais de 10%) e câmera que não decodifica. A CPU só conta esses casos depois da cerca. O critério do pinyon-shift (um elemento da matriz de reprojeção variando mais de 0,25) não serve aqui, porque a translação entra nessa matriz dividida pelo plano próximo e dispararia ao andar. A translação fica com o depthclip por pixel | Teste por causa; teste de host do controlador (`sgsr2d_ctl.c`) |
| R10 | Independente do kit: não depende de `td_active` nem das fases. Reaproveita a lógica de identificação, rodando sempre e barata | Build com o kit desligado e teste |
| R11 | Variante: 3-pass compute pelos pipelines do `vka_dlss.c`. O 2-pass de fragmento só entra se o custo medido pedir | — |
| R12 | Área ativa da resolução dinâmica (L1): `renderSize` por quadro e saída sempre 1920×1080 | Teste com viewport menor |
| R13 | Depthclip (F12): comparar com o Z reprojetado, como opção. A variante atual continua sendo a referência | `run.sh` com translação para frente: a rejeição estática cai, a desoclusão continua detectada |
| R14 | Jitter experimental (`DM_VK_SGSR2_JITTER`, desligado): Halton(2,3) no deslocamento do viewport só nos draws com teste de profundidade no alvo da cena, ligado apenas enquanto o D roda | Teste de sinal numa cena parada, e o HUD sem jitter |
| R15 | Diagnóstico: uma linha de log a cada 300 quadros com o estado, as contagens de causas, o p50/p95 dos três passes, os resets e a área. Sem ZIP nem fases | Leitura do log no teste D5 |
| R16 | O leitor: registrar quantas amostragens de textura o shader dele faz (contagem no SPIR-V traduzido, sem conteúdo). Se fizer AA de várias amostras, o D desliga esse caso até haver decisão | Linha de log única por sessão |
| R17 | UI: a mesma linha Upscaler, com "Jogo" ou "GSR 2 temporal", Motion clarity e Temporal sharpness. Ativada por uma linha de perfil (`game.tsv`), em PR separado depois do motor | Teste JVM das linhas de ambiente, como `PanelJvmTest` |

## 4 · Requisitos não funcionais

- Não toca a cadeia de shaders (`dmsh_*`, `vk_android_*`). Shaders novos ou variantes ficam em `gsr2/`, sob BSD-3-Clause.
- Nenhum ramo por título no código compartilhado. A identificação usa formato, tamanho, ordem e o descritor de fato amostrado. O perfil do jogo só liga a chave.
- Memória: as imagens de trabalho do `vka_dlss.c` em RGBA16F somam cerca de 122 MB (6 de 1440×810 e 4 de 1920×1080). O empacotamento R32UI fica como otimização medida.
- Sem espera da CPU pela GPU em nenhum ponto do quadro.

## 5 · Evidência de partida

Detalhes na [auditoria](../tdk19/README.md). Cor, leitor, composição e HUD foram identificados em 129 de 129 quadros de exploração. A profundidade veio com consenso em 21 de 24 fases, e as três exceções eram o F15, já corrigido. A câmera foi verificada depois da cerca em 248 de 252 pares, mas na gravação estava pendente de GPU em até 219 de 256 quadros. O jogo não aplica jitter. O SGSR2 privado mediu 5,36 ms p50 a 366 MHz: convert 1,06, activate 1,53 e upscale 2,80 ms. O jogo sozinho fica em 18–21 ms com teto de 422–834 MHz e em 31,8 ms com teto de 366 MHz.

## 6 · Perguntas e respostas padrão

Sigo com as respostas padrão abaixo, salvo correção do proprietário.

| # | Pergunta | Padrão adotado | Por quê |
|:--|:--|:--|:--|
| P1 | Com o GPU em 366 MHz o D não cabe em 33,33 ms. Suspender sozinho ou manter ligado? | Suspender com histerese (R8) e voltar quando houver folga | A especificação põe a estabilidade e os 30 fps reais acima da qualidade |
| P2 | Injetar jitter? | Só como opção experimental, depois de o D sem jitter estar estável (R14) | Muda a imagem do jogo. Sombras e pós-processo podem tremer |
| P3 | Entrada em 1280×720 para ganhar tempo? | Não nesta rodada. 810p primeiro, e outra resolução em A/B separado | Mudar resolução e algoritmo no mesmo A/B confunde a causa |
| P4 | Desligar motion blur e DOF do jogo enquanto o D roda? | Não nesta rodada | Exige patch de perfil e PR separado |
| P5 | Como validar no aparelho? | Um único teste A/B/B/A com D desligado e ligado no mesmo trecho, com o log de R15 e capturas de tela. Sem kit | Pedido do proprietário: chega de coletas longas |

## 7 · Critérios de etapa (G0–G4, como no DiagKit)

- **G0 identificação:** feito com o TDK (seção 5).
- **G1 desenho:** esta especificação e o [protótipo](2-prototipo.html) validados.
- **G2 sintético:** R1, R3–R7, R9 e R12–R13 passando no lavapipe com camadas de validação.
- **G3 integração:** APK com a chave, nenhum erro de validação no lavapipe e o log de R15 completo.
- **G4 aparelho:** o teste de P5 sem travamento em 10 minutos, sem regressão de fps com D desligado e uma comparação visual registrada.

## 8 · Quando reiniciar (etapa 5)

Reiniciar a partir da última base validada se acontecer qualquer um destes casos:

1. O leitor não puder ser previsto antes do próprio draw sem errar em mais de 5% dos quadros de exploração.
2. A câmera lida na GPU divergir da decodificação pós-cerca em mais de 0,1 px p99.
3. O custo medido no aparelho, com teto de 422 MHz ou mais, não couber no orçamento mesmo com a guarda.

A alternativa nesse caso continua sendo no replay: SGSR2 dentro do próprio passe leitor, como draw de fragmento no lugar do do jogo, com o tonemap reaproveitado do shader dele. Nunca na apresentação, depois do HUD.
