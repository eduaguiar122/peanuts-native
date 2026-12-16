# Modo D: tarefas de implementação (etapa 3)

Esta etapa divide a [especificação](1-especificacao.md) em tarefas pequenas. Cada uma é um commit, ou dois, e pode ser verificada sozinha no lavapipe antes do aparelho. A ordem segue os gates da especificação (seção 7). G0 (identificação pelo TDK) e G1 (especificação e protótipo) já foram cumpridos, então as tarefas levam a G2, G3 e G4. Com `DM_VK_SGSR2=0`, nenhuma tarefa muda o que o replay grava hoje (R1).

O [protótipo](2-prototipo.html) é a referência da lógica por quadro: gates, guarda, resets e log. O teste dele (`2-prototipo.test.cjs`) vira o teste de host do controlador em C (D4).

## Pontos do código

| Onde | O que existe | Uso no D |
|:--|:--|:--|
| `vka_draw.c` `vka_rp_end` | Fim do render pass, depois da barreira de fim de passe. Hoje chama `td_end` (kit) e `vt_end_pass` (escala seletiva) | Ponto do despacho no mesmo quadro (R3), quando o passe que termina é o produtor |
| `vka_draw.c` `stage_writes` | Monta cada `VkDescriptorImageInfo` antes do envio. Há um caminho rápido memorizado e uma tabela de troca para imagens de storage em compute (`g_csa`, `csa_find`) | Tabela equivalente para a textura amostrada do leitor, consultada antes do caminho rápido (R6) |
| `vka_draw.c` `vka_draw`, `DY_SET(vp, …)` | Viewport por draw | Jitter experimental (R14) |
| `vka_dlss.c` `vka_dlss_run` | GSR2 3-pass, tunes `G_TUNES` (c0–c4), RCAS com tonemap desfeito, blit 1:1 na saída | Núcleo reaproveitado: os passes, as imagens de trabalho e os tunes |
| `gsr2/gsr2_convert.comp` | Variantes padrão (texturas) e `TDK_SGSR` (anéis do kit) | Terceira variante com movimento de câmera (D2) |
| `vka_temporal.h` `vt_decode`, `vt_reproject`, `vt_raster_matrix` | Decodificação da câmera e `clipToPrevClip` em double, na CPU | Referência do teste da câmera na GPU (D1) |
| `dm/host/tests/temporal/camera_motion.comp` | Produtor offline de vetores de câmera a partir da profundidade | Base do cálculo de movimento da variante D2 |
| `dm/tools/tdk/sgsr_spv.py --check` | Gera o SPIR-V da variante do kit e confere que as variantes padrão recompilam para os mesmos bytes | Mesmo procedimento para a variante D |

Os shaders de `gsr2/` não fazem parte da cadeia `dmsh_*`/`vk_android_*`. Mesmo assim, toda mudança neles passa pela recompilação e pela comparação de bytes das variantes existentes.

## Tarefas

### D0. Chave e esqueleto (R1, R2, R10) · G2

- Criar o arquivo novo `vka_sgsr2d.inc`, incluído por `vka_draw.c`. Ele lê `DM_VK_SGSR2` uma vez por sessão e aplica a regra de escala: só liga com `DM_RES_SCALE=810p-1080p` e, fora dela, registra o motivo uma vez. Também declara os ganchos vazios em `vka_rp_end` e `stage_writes`.
- Não depende de `td_active` nem das fases do kit.
- **Verificação:** `TD_TEST_ARCHIVE=1 sh dm/host/tests/temporal/run.sh` e `diagkit.sh` sem mudança. A imagem final do teste sintético sai igual bit a bit com a chave em 0, e o build também passa com o kit desligado.

### D1. Identificação leve e câmera na GPU (R5) · G2

- **D1a, identificação:** a cada quadro, sem fases, reconhecer o prepass de profundidade (D24S8 1440×810), o produtor (B10G11R11 1440×810), o leitor (um draw que amostra só o produtor e grava RGBA8 1920×1080) e o slot do UBO da câmera. A lógica é a do perfil do kit (`TD_SEEK` e assinatura do shader), sem o anel nem o ZIP. O slot (binding e offset) só é aceito depois que a decodificação pós-cerca (`vt_decode`) confirmar o mesmo slot em N quadros seguidos.
- **D1b, `sgsr2d_camera.comp`:** uma invocação, despachada em `vka_rp_end` do produtor. Lê 16 floats do UBO do jogo no slot travado, aplica `vt_decode` (as mesmas tolerâncias), Gauss-Jordan em float32 com pivoteamento parcial ([precision.py](precision.py): erro máximo de 0,08 px) e `vt_raster_matrix`. Grava `clipToPrevClip` e a matriz atual num buffer próprio, com dois slots alternados, e as flags de reset. As flags são: câmera que não decodifica, ou corte, quando o eixo de visão gira mais de 0,25 rad ou a focal muda mais de 10%. Os passes seguintes leem essas flags junto com o reset da CPU.
- **Verificação:** teste no lavapipe com o UBO escrito pela GPU (`vkCmdUpdateBuffer`) nos casos de `precision.py`, contra `vt_reproject` em double. O erro de reprojeção deve ficar em até 0,1 px numa grade de pontos, e uma matriz inválida deve gerar o código de falha. **Critério de reinício (seção 8, item 2), conferido em G4:** no aparelho, a câmera da GPU diverge da decodificação pós-cerca em mais de 0,1 px no p99.

### D2. Variante de conversão com movimento de câmera (R4) · G2

- Em `gsr2_convert.comp`, adicionar uma variante `GSR2_CAMERA`. Ela lê a profundidade do prepass (visão de aspecto depth do D24S8, Z reverso, `max` 3×3 como hoje) e a cor do produtor (visão amostrada B10G11R11) direto das imagens, e o `clipToPrevClip` do buffer de D1. O movimento sai como em `camera_motion.comp`: anterior menos atual, convertido para NDC na escala que o activate espera. Fora da tela, ou com `w` inválido, a máscara marca desoclusão.
- Criar `dm/tools/tdk/gsr2d_spv.py --check`, que gera o cabeçalho da variante nova e confere que as variantes padrão e `TDK_SGSR` recompilam para os mesmos bytes, com o glslc do NDK 28.2 e `spirv-val`.
- **Verificação:** `run.sh` com câmera em rotação e translação conhecidas. O vetor de cada pixel deve bater com `vt_reproject`, com o mesmo critério de 0,1 px.

### D3. Despacho no quadro e troca do leitor (R3, R6, R7, R11) · G2

- Dividir `vka_dlss_run` em um núcleo GSR2 (os três passes e o RCAS sobre as imagens de trabalho) e no código específico do DLSS stand-in (texturas da avaliação NVN2 e blit). O stand-in deve gravar os mesmos comandos de antes: comparar as sequências gravadas no teste do DLSS.
- Em `vka_rp_end` do produtor, gravar câmera, conversão `GSR2_CAMERA`, activate, upscale e RCAS. O RCAS usa `itm=1, enc=0` e escreve numa imagem RGBA16F 1920×1080 com alfa 1, como o B10G11R11 amostrado devolve. Sem blit.
- Em `stage_writes`, se o draw for o leitor previsto e o quadro tiver saída válida, a textura do produtor dá lugar à visão da saída do D. O sampler continua o do jogo. A troca entra antes do caminho rápido memorizado, e `push_same` passa a ver a visão nova.
- Qualquer gate que falhar (produtor, leitor, profundidade, câmera, área, recursos) mantém a textura original. O motivo vai para a contagem de R15.
- **Verificação:** no lavapipe, a saída que o leitor amostra no quadro N vem da cor do quadro N. Com histórico zerado, a imagem fica próxima da escala espacial. Com cada gate forçado, o quadro sai igual ao do modo desligado.

### D4. Controlador: gates, guarda, resets e log (R7–R9, R15, R16) · G2

- **Feito:** `vka_sgsr2d_ctl.h`, em C puro, é o port de `decide()` do protótipo. O teste de host `dm/host/tests/temporal/sgsr2d_ctl.c`, rodado por `run.sh`, reproduz as contagens do protótipo quadro a quadro nos sete cenários. Regras:
  - **Guarda:** p90 de uma janela de 60 quadros contra 33,33 ms, retomada com folga de 2 ms em duas janelas.
  - **Resets na CPU:** primeiro quadro, descontinuidade conhecida, tamanho da alocação, lacuna depois de uma queda (`gap`) e volta da guarda (`resume`). Os resets feitos pela GPU (corte e câmera que não decodifica, D1b) são contados depois da cerca (`sd_gpu_note`).
  - **Tempo da guarda:** o tempo de GPU do quadro já medido pelo replay, mais os timestamps dos passes do D. A entrada é `est_ms`, ligada em D3.
- **Falta, R16:** na primeira vez que o leitor é visto, contar no SPIR-V traduzido as amostragens da textura do produtor. Se houver `OpImageFetch` ou `OpImageQuerySize*` nela (a troca por uma imagem maior mudaria o resultado) ou mais de uma amostragem (AA), o gate `reader` ou `reader_aa` fica ligado na sessão. Gravar uma linha de log.
- **R15:** `sd_log` monta a linha no formato do protótipo. Falta chamá-la a cada 300 quadros, em D3.
- **Verificação:** teste de host com as mesmas séries do teste do protótipo, com resultados idênticos:
  - exploração a 422 MHz;
  - guarda a 366 MHz;
  - aquecimento 1000 → 366 → 834, com um `resume` e um `gap`;
  - cortes;
  - menu, com 180 quedas e 2 `gap`;
  - leitor com AA.

### D5. Área ativa e depthclip (R12, R13) · G2

- **L1:** a imagem de saída fica sempre com 1920×1080, isto é, a alocação 1440×810 vezes 4/3. A cada quadro, o D escala a área ativa para o retângulo correspondente da saída, e o leitor continua amostrando as mesmas UVs. No upscale, o histórico é lido com a escala da área do quadro anterior em relação à do atual: dois push constants e uma variante. Uma mudança de área não reinicia o histórico, mas uma mudança de alocação reinicia.
- **F12:** opção no activate para comparar com o Z reprojetado em vez do Z anterior bruto. A variante atual (Z anterior com `max`, a variante `full` de Z reverso) continua como padrão até a medição.
- **Verificação:** `run.sh` com viewport variando: sem reset, e as bordas do retângulo sem lixo do histórico. Com translação para frente, a rejeição estática do F12 cai e a desoclusão continua detectada.

### D6. Jitter experimental (R14) · depois de G4

- Com `DM_VK_SGSR2_JITTER=1` e o D rodando no quadro, aplicar Halton(2,3) ao viewport (`DY_SET(vp, …)`) só nos draws com teste de profundidade no alvo do produtor. O mesmo deslocamento vai para o upscale. HUD, pós-processamento e UI ficam sem jitter.
- **Verificação:** numa cena parada, o sinal do deslocamento produz imagem estável. Os draws fora do alvo do produtor ficam com o viewport inalterado.

### D7. Perfil e UI (R17) · PR separado

- Linha no `game.tsv` de Age of Calamity e entrada "GSR 2 temporal (camera)" na linha Upscaler (`android/app/src/main/java/dev/nxnative/android/GameUpscaler.java`), com Motion clarity e Temporal sharpness (`DlssTune.java`) e a linha de ambiente `DM_VK_SGSR2`. Teste JVM das linhas de ambiente.
- Só entra depois que o motor (D0–D5) estiver no fork, desligado por padrão.

### D8. Teste único no aparelho · G3 e G4

- Monte um APK com a chave (G3: lavapipe sem erros de validação e log de R15 completo). Depois, faça uma sessão no S24 Ultra (Turnip T31v2, Age of Calamity 1.3.0, 810p → 1080p, 30 fps), na mesma cena, com 4 blocos de 2 minutos em A/B/B/A (A = escala do jogo, B = D). Coletar as linhas R15 do log e capturas de tela feitas pelo usuário. Não é preciso descartar blocos por diferença de frequência: o teto de cada bloco aparece no log, e a guarda decide.
- **Decisão (G4):** além do G4 da especificação (10 minutos sem travar, sem regressão de fps com o D desligado e uma comparação visual registrada), o D fica se cumprir todas as condições abaixo. Caso contrário, valem os critérios de reinício da especificação.
  - o histórico ser usado em 95% ou mais dos quadros de exploração com teto ≥ 422 MHz;
  - nenhum quadro de B ultrapassar 33,33 ms por causa do D;
  - a câmera da GPU bater com a pós-cerca.

## Dependências

```
D0 ─ D1 ─ D2 ─ D3 ─ D4 ─ D5 ─ D8 ─ D6
                          └──────── D7 (PR de perfil, depois do motor)
```

D4 pode começar em paralelo com D1, porque é C puro com teste de host. D5 depende de D3 para a troca do leitor.
