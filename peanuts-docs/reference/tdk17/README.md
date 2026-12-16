# Temporal DiagKit dev17 · revisão independente e parecer

[Simulador do fluxo dev17](android.html) · [Modelo do recorte por profundidade](depthclip_model.py) · [dev16](../tdk16/README.md) · [Auditoria dev14/dev15](../tdk16/Auditoria.md)

**HEAD revisado:** `935d64cc2b0e852cf36e99dc0c7224fd4bdac040` (`review/temporal-diagkit-dev16`). Base de comparação `79f7e2828b7455277c8469ca8262ec6eabe383aa`. APK dev16 gerado de `22682a7ab20ea20212bd6bb1f5fdce05235a16c2`, com o auditor alterado depois. As correções estão em `review/temporal-diagkit-dev17`, em sete commits pequenos sobre o HEAD revisado.

**Evidências usadas.** Foram quatro pares ZIP + log privados, todos em Galaxy S24 Ultra com Turnip T31v2: dev14 (053624), dev15 (072745), dev16 B (093411) e dev16 C (093740). Este documento traz só agregados. Os logs, os ZIPs e os endereços continuam fora do repositório.

## Parecer em uma linha

**Revisar antes de D/E. Prosseguir com B/C instrumentados depois de validar a dev17 no aparelho.** O kit mede o que promete, e as falhas encontradas são locais e já têm correção testada. Mesmo assim, os dados atuais não sustentam uma decisão de substituição: falta um par B/C em condição térmica equivalente, o combate não teve nenhuma execução SGSR2 e o teste de profundidade do Activate rejeita geometria estática quando a câmera se desloca (modelo numérico, seção 3.5).

## 1 · Especificação verificável

| Item | Valor fixado pelo proprietário | Como verificar |
|:--|:--|:--|
| Aparelho | Galaxy S24 Ultra, Adreno 750, Turnip T31v2 | Linhas de dispositivo e driver no log |
| Jogo | Age of Calamity 1.3.0, `01002B00111A2000`, build `C3CF52BF2B05D731` | Build ID no log; deve constar em `game.tsv` como build do pack |
| Pack | Reusar o pack já construído, sem root | Instalação como atualização com a mesma assinatura (ver Entrega) |
| Saída | 1920×1080 a 30 quadros reais/s, painel 60 Hz, teto 33,33 ms | `hz` e intervalos de apresentação por janela de 5 s (`janelas.py`) |
| Prioridades | Estabilidade e HUD nítido; geração de quadros desligada | `hud_lost=0`; nenhuma linha de geração de quadros |
| Modos | A só jogo · B movimento · C B + SGSR2 privado · D/E substituição futura (2 passes de fragmento / 3 de compute) | `test_mode` no ZIP; `DM_VK_TDK` 1–4 = C, 11–14 = B |

**Critérios de aceitação propostos (H1, a confirmar pelo proprietário).**

- **A:** 15 s ou mais no mesmo trecho da missão com HUD. Por janela de 5 s: fps ≥ 29,5, intervalo de replay p95 ≤ 33,33 ms, `hz` = 60. Registre térmico e teto de MHz no início.
- **B:** ZIP com `capture_status=recorded`, 4×64 poses com consenso, 252/252 pares de movimento verificados e 256/256 comparações de Z. A estimativa B−A só vale com A e B no mesmo trecho e no mesmo estado térmico.
- **C:** os mesmos critérios de B mais 252 linhas SGSR2, `timed` em todas e histórico positivo. A estimativa C−B só vale em par pareado. Nenhum byte da saída privada chega ao compositor.
- **D/E (futuro):** a substituição precisa caber em p95 ≤ 33,33 ms sem dados atrasados para o quadro atual, com HUD nativo em 1920×1080 depois da composição.

**Hipóteses registradas.**

| ID | Hipótese | Situação |
|:--|:--|:--|
| H1 | Os critérios acima são suficientes para A/B/C | Proposta, aguarda o proprietário |
| H2 | A diferença B×C de custo é dominada pelo estado térmico | Apoiada pelos dados (3.4); falta par pareado |
| H3 | O teste de profundidade do kit rejeita geometria estática sob translação da câmera | Apoiada pelo modelo (3.5); falta teste no aparelho |
| H4 | A corrida de `vka_after` inline (F9) nunca ocorreu nas capturas | Sem evidência contrária; não observada |
| H5 | Com o kit fechado, a instrumentação custa só verificações de ponteiro e desvio por passe | Por inspeção; não medida |
| H6 | O passe que promove #9227 a 1920×1080 faz só escala, sem efeitos | Não verificada; necessária antes de D/E |

**Perguntas que mudam uma decisão** (sem bloquear o restante):

1. **Assinatura.** O APK dev17 gerado aqui usa outra chave e não atualiza a dev16 sem desinstalar, o que apagaria o pack. Prefere gerar o APK com a sua chave pelo comando da seção Entrega?
2. **Par pareado.** É possível repetir B e C no mesmo trecho da missão, partindo do térmico 0 e de 1000 MHz, alternando a ordem? Sem isso, C−B continua indeterminado.

## 2 · Fluxo Android

O protótipo dev16 divergia do Java em pontos que mudam o que o jogador vê. A revisão também achou dois defeitos no próprio Java.

| Divergência ou defeito | Protótipo dev16 | Java (TemporalDiagKit) | Correção |
|:--|:--|:--|:--|
| Contagem | Fases concluídas | Fases solicitadas (`sent`) | Protótipo dev17 mostra "Fases solicitadas n de 4" |
| Pausa antes da 1ª fase | Dizia que o modo ficava | Volta à escolha B/C (`sent==0`) | Protótipo segue o Java |
| Perda de foco | Ignorada | Verificada em cada etapa | Protótipo trata `blur`/`visibilitychange` e o diálogo como perda de foco |
| Estados ausentes | — | Exportando, falha de gravação, controle indisponível, fase sem confirmação | Protótipo dev17 tem todos |
| Interrupção silenciosa | — | `next`/`awaitPhase` desligavam sem aviso; a retomada pulava a confirmação pendente; a fase 4 interrompida não podia ser concluída | **F10**, commit `d84e799c` |
| Diálogo durante a captura | — | O `AlertDialog` toma o foco da janela, e o próximo verificador (a cada 1 s na espera) interrompia a captura que o diálogo pedia para aguardar | **F11**, commit `a5e0d52f`: aviso curto, sem diálogo |
| Texto da fase 2 | "inclusive" | "também" | Alinhado |
| Foco do teclado | Caía no `body` | — | Diálogo com foco no título, Tab preso, Esc fecha e devolve o foco |

**Teste do protótipo dev17 (Playwright, Chromium).** Telas 280×560, 320×568, 412×915, 915×412, 640×360 e 568×320. Em todas: sem rolagem horizontal, botões com 44 px ou mais e dentro da tela (a mensagem rola e a barra de botões fica fixa, como no `AlertDialog`), quatro solicitações `DM_VK_TDK=11..14` exatamente uma vez cada. Cenários verificados: pausa antes da 1ª fase volta à escolha; kit aberto durante a captura não interrompe; perda de foco na espera da fase 1 seguida de Continuar conclui sem repetir a solicitação; interrupção na espera da fase 4 oferece Continuar e só conclui a espera; fase 2 sem confirmação avisa e marca "captura parcial"; rotação no meio mantém o estado; falha de gravação não abre o compartilhamento; reinício do processo zera o estado; controle indisponível não inicia. `aria-live=polite`, `lang=pt-BR`, diálogo com `aria-labelledby`. Resultado: 0 falhas.

**Só o telefone valida:** perda de foco real pela cortina de notificações, leitura dos avisos pelo TalkBack, layout do `AlertDialog` do sistema e o ciclo exportar → compartilhar → voltar ao jogo.

## 3 · Revisão por tarefa

### 3.1 Vida útil de consultas e recursos

- **Timestamps (dev15).** Todos os tempos da dev15 são inválidos: cerca de 1 µs, e o quadro 2093 com activate de 1,3254·10¹³ µs. Causa: reset e timestamps eram gravados no `g_cb` da thread de replay enquanto `chunk()` já tinha enfileirado reset/begin da parte seguinte no encoder. A dev16 envia tudo pela fila do encoder com argumentos copiados. Evidência: na dev16 C, 129 de 129 execuções foram cronometradas, com 0 falhas de validação. A dev16 mascara o contador por `timestampValidBits`, aceita um wrap real e rejeita intervalos reversos ou ambíguos (`vka_tdk_sgsr_gpu.inc` 32–33 e 62).
- **Histórico contaminado (dev15 1806, 2132).** Depois de uma saída rejeitada, os quadros 1807–1811 e 2133–2139 continuaram usando histórico sem anterior verificado. Correção sem espera por quadro: gerações invalidáveis (`ts_failed`/`ts_chain`, **F7**). A reprodução determinística está em `test_sgsr_chain.inc`.
- **Recursos.** As imagens SGSR2 (cerca de 106 MB locais ao dispositivo) só são liberadas ao fim de uma sessão completa (**F8**). `vka_after` roda o callback na thread chamadora quando o fence já terminou (**F9**). `vka_enc_call` não confere `cb == g_ecb` (**F6**, latente).

### 3.2 Modos B e C, testes do README

- B pula `ts_draw`, `ts_end`, `ts_run` e `ts_report` (`td_sgsr` fica travado na fase 0). O ZIP B não tem linhas SGSR2. O processamento comum (movimento, Z esparso, UBO, cor) é o mesmo nos dois modos. O modo chega à exportação como `test_mode` (`motion`/`sgsr`) e o auditor o lê. Com o kit fechado, restam verificações de ponteiro e desvio por passe (H5, sem medição).
- Comandos, todos com resultado OK no HEAD final:
  - `VK_ICD_FILENAMES=<lavapipe icd> TD_TEST_ARCHIVE=1 sh dm/host/tests/temporal/run.sh`: rc 0 em 12,9 s. SGSR2 1920×1080 com rejeições 30/30/144/30, histórico 0/114/0/0 e timestamp 1. Os testes de duplicata, par ausente e adulteração passaram.
  - `python3 peanuts/tests/test_tdk16.py`, `test_tdk_audit.py`, `test_tdk_polar.py`: OK.
  - `python3 dm/tools/tdk/sgsr_spv.py --check` e `motion_spv.py --check` com o glslc do NDK 28.2: SPIR-V idêntico byte a byte. O glslc do apt (shaderc 2023.8) gera bytes diferentes.
- **Lacuna:** o teste local usa um substituto do encoder, sem concorrência real nem Adreno.

### 3.3 Reenvios após escrita GPU (gw_*)

Totais de 64 intervalos por fase:

| Fase | B chamadas | B GB | B ms p50/p95 | C chamadas | C GB | C ms p50/p95 | C wide∩tiny ≥ |
|:--|--:|--:|--:|--:|--:|--:|--:|
| 1 | 9220 | 1,64 | 2,3/4,2 | 9919 | 2,28 | 4,8/10,8 | 1756 |
| 2 | 12903 | 2,43 | 6,3/17,2 | 8020 | 2,14 | 4,9/13,2 | 2150 |
| 3 | 7494 | 1,56 | 2,1/2,4 | 7378 | 2,15 | 5,1/13,6 | 2787 |
| 4 | 9997 | 1,61 | 2,4/2,8 | 13161 | 2,55 | 6,1/12,6 | 1165 |

A sonda escreve só na thread de replay. `gw_bytes` é a variação do contador de upload do backend, incrementado sob `g_tmu`. `gw_ns` é tempo de parede e inclui o fechamento do intervalo. `gw_wide` e `gw_tiny` se sobrepõem, e a dev16 não tinha como medir quanto. A dev17 registra `gw_both` exato, e o auditor informa `both` quando o campo existe e `both_min` (limite inferior) para a dev16 (**F5**). A diferença B×C está confundida pelo térmico (3.4). Não proponho deduplicação antes de preservar aliases, fences, gerações e consumidores entre escritas.

### 3.4 Auditor e janelas

- A referência da dev15 foi reproduzida exatamente: 252 pares, 80 encaminhados, 78 aceitos, 66 com continuidade, 63 com histórico positivo. A dev16 C dá 252/129/129/129/126.
- **B fase 1 perdida.** O perfil escolhido foi um mapa de sombra 1024×2048 com 150 desenhos, empatado em 550 pontos com a cena 1440×810 de 30 desenhos. Resultado: `no_mrt` 63, Z `unsupported` 64, consenso 0, e o auditor abortava o ZIP inteiro (**F1**, **F2**). Os outros 15 perfis de fase das dev14–16 escolheram 1440×810 (551–580 pontos).
- **Tempos SGSR2 (dev16 C, 129 cronometrados):** convert p50 1,06 ms, activate 1,57, upscale 2,80; total p50 5,42 / p90 5,91 / máx 8,54 ms, medidos com teto de 366 MHz.
- **Térmico.** No trecho A, B ficou em térmico 0 a 1000 MHz (gpu p50 15,5–21,2 ms) e C em térmico 1 (16,1–22,1 ms). Nas fases, B caiu para tetos de 834 → 720 → 629 MHz, com uma janela a 422 MHz. C passou o SGSR2 em térmico 2 com teto de 366 MHz: fps 27,2–30, gpu p90 até 39,6 ms, intervalo p90 até 71,4 ms. Logo depois do kit, ainda a 366 MHz e sem coleta, C mostra gpu 30,7 / 37,3 ms (p50/p90) a 28,9 fps. **Somar cerca de 5,4 ms passa do teto de 33,33 ms; D/E precisam substituir trabalho, não acrescentar.** C−B não pode ser estimado com este par.
- **Combate:** 0 execuções SGSR2 de novo (gates `viewport` 52, `view` 11). A resolução dinâmica reduz a área ativa (1184×666 a 1360×765 na dev15), e o kit exige leitor e composição em 1440×810 → 1920×1080.
- Por que as duas dev16 saem "parcial": nenhuma foi truncada. As fases ocupam 0,64–1,40 MiB do log, abaixo da cauda de 4 MiB de `settled()`. O status vem dos critérios de qualidade: em B, consenso 0 na fase 1, 189 pares e 192 spans; em C, 231 pares (**F13**).

### 3.5 Grafo da cena e referências

**Grafo (quadro 2081 da dev15; numeração específica da captura).** HDR B10G11R11 1440×810 (#8907) → leitor promovido a 1920×1080 (#9227, escala seletiva) → composição R8G8B8A8 SRGB/UNORM → HUD. O SGSR2 privado lê o HDR e grava RGBA16F 1920×1080 com alfa diagnóstico e cor limitada pelo tonemap simples. **Essa saída não pode ir direto ao compositor.** O upstream inverte o tonemap ao gravar (`sgsr2_upscale.comp`), e o kit não. Para D/E, o resultado precisa voltar a HDR linear, substituir só a escala do leitor e manter o tonemap/gradação do jogo, a codificação sRGB da composição e o HUD nativo depois dela. Antes, é preciso verificar se o passe do #9227 aplica outros efeitos além da escala (H6). Repetir o 1× só depois de desacoplar o detector da promoção do #9227.

| Ponto | Kit | Referência | Situação |
|:--|:--|:--|:--|
| Convert: movimento | Campo só de câmera do TDK (`motion = -2·v·mvs`), máscara 1000 se inválido | snapdragon-gsr `d926f074`, `glsl_3_pass_cs/sgsr2_convert.comp` L90–99: reprojeção `clipToPrevClip` a partir de `NearestZ` | Equivalente para câmera; objetos sem vetor nos dois |
| Convert: cor | RGBA16F | R32UI YCoCg 11/11/10 (L103–124) | O empacotamento economizaria 9.331.200 B por quadro (auditoria dev15) |
| Z reverso | `max`, d > 1e-5 | `1 - min` (L73, L97) | Adaptação correta |
| Activate: profundidade comparada | **Z mais próximo do quadro anterior** em PrevUV | Z do **quadro atual** em PrevUV (L92–103); FSR2 2.2.1: Z reconstruído, teste unilateral (`ffx_fsr2_depth_clip.h` L27–80) | Desvio intencional, documentado no shader |
| Kfov | 1 (`ts_dispatch`, `vka_tdk_sgsr_gpu.inc` 185) | O exemplo Vulkan da Qualcomm passa `tan(fov/2)·aspecto` (`sgsr2_context.cpp` `60a13ff4`); FSR2 usa \|canto\|/\|centro\| | Para o FOV do jogo (37,0° vertical, 61,5° horizontal, estável nas três capturas): 0,595 na Qualcomm, 1,21 no FSR2 |
| Ordem e dependências | Barreiras por passe, timestamps pela fila do encoder | Exemplo Qualcomm: cena → HUD → SGSR2 → blit de composição | O HUD fica fora do upscale nos dois |

**Modelo do recorte por profundidade** (`depthclip_model.py 37`, cena sintética estática, 1440×810, 30 fps, câmera 1,6 m acima do chão e inclinada 10° para baixo). A tabela mostra a porcentagem de pixels estáticos com `depthclip ≥ 0,1` (histórico desligado):

| Caso | Kit atual | Upstream (Kfov Qualcomm) | Kit unilateral (FSR2) | Kit com Z reprojetado |
|:--|--:|--:|--:|--:|
| Câmera parada | 1,8 | 3,2 | 0,0 | 1,8 |
| Frente 4 m/s | 47,3 | 81,9 | 0,0 | 5,7 |
| Frente 8 m/s | 79,0 | 96,6 | 0,0 | 5,2 |
| Ré 4 m/s | 32,8 | 57,2 | 32,8 | 0,0 |
| Giro 60°/s | 3,7 | 26,5 | 0,0 | 2,3 |
| Parede a 5 m, frente 4 m/s | 72,8 | 29,0 | 0,0 | 0,0 |
| Desoclusão lateral atrás de um pilar (detectada) | 94,3 | 14,4 | 94,3 | 94,3 |

O restante de 2–6% nas colunas da direita é a faixa do horizonte. Ali o chão rasante muda muito de profundidade por linha, e todas as variantes rejeitam. Com 50° e 70° de FOV, a ordem entre as variantes se mantém.

**Leitura.** O desvio do kit em relação ao upstream ajuda na desoclusão (94% contra 14%) e no giro puro. Mas o teste simétrico contra a profundidade atual rejeita geometria estática quando a câmera avança ou recua, e o upstream sofre do mesmo problema. Comparar o Z anterior com o Z que o mesmo ponto tinha na vista anterior remove esse efeito e mantém a detecção de desoclusão. Isso combina com a rejeição maior na fase 3 da dev16 C (4629/9072 pontos da grade, clip p50 0,40) do que na fase 2 (2801/9072, p50 0,20). **Contraprova:** pelo modelo, o giro puro rejeita só 3,7%, então os 31% da fase 2 têm outra origem, provavelmente a translação de uma câmera orbital, a rejeição por velocidade (`vrej`), personagens ou partículas. O modelo não reproduz o jogo e não mede qualidade visual.

**Referências.**

| Referência | Commit e arquivos | Uso nesta revisão |
|:--|:--|:--|
| [eduaguiar122/snapdragon-gsr](https://github.com/eduaguiar122/snapdragon-gsr/tree/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v2/include/glsl_3_pass_cs) | `d926f074`, `sgsr2_convert/activate/upscale.comp` | Leitura linha a linha; a fórmula do Activate foi reproduzida no modelo |
| [Exemplo Vulkan Qualcomm](https://github.com/SnapdragonGameStudios/adreno-gpu-vulkan-code-sample-framework/blob/60a13ff4bfa2eb4e5b293babbeccb9be9e4bfc4f/samples/sgsr2/code/main/sgsr2_context.cpp#L355-L380) | `60a13ff4`, `sgsr2_context.cpp` L355–380, `application.cpp` L895–994 | Kfov, jitter Halton, ordem cena → HUD → SGSR2 → blit; lido, não executado |
| [AMD FSR2](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/1680d1edd5c034f88ebbbb793d8b88f8842cf804/src/ffx-fsr2-api/shaders/ffx_fsr2_depth_clip.h#L27-L80) | `1680d1e` (2.2.1), `ffx_fsr2_depth_clip.h` L27–80 | Sinal unilateral e Kfov; reproduzidos no modelo |
| Polar, Godot 4.4, BananaNative, N-Plus-Recomp-DQXI-SGSR2, gt-2-pc | — | **Pendentes** nesta rodada; nada foi concluído a partir deles |

## 4 · Defeitos

| ID | Gravidade | Arquivo e linhas (dev17) | Hipótese → evidência | Contraprova | Reprodução e teste | Correção | Estado |
|:--|:--|:--|:--|:--|:--|:--|:--|
| F1 | Alta | `peanuts/scripts/tdk_audit.py` 505–513 | Fase sem consenso abortava a auditoria de todo o ZIP B | — | `diagkit.sh`, caso `noconsensus.log` | Informa `consensus_poses` e `consensus_N` | `e21eb65a`, verificado com os 4 pares |
| F2 | Alta | `dm/temporal/diagkit.h` 25–33 | Empate entre sombra 1024×2048 e cena 1440×810; o `>` estrito manteve a sombra | Os outros 15 perfis acertaram; só falha no empate | `diagkit_mock.c` (falhou antes, passa depois) | Rejeitar alvos quadrados e em retrato | `4dd71a0e`; telefone: B fase 1 com consenso 64 |
| F3 | Alta (dev15) | `vka_tdk_sgsr_gpu.inc`, `vka_exec.c` `chunk()` | Timestamps fora da fila do encoder | dev16: 129/129 válidos | Evidência dev15 × dev16 | Já corrigido na dev16 | Fechado |
| F7 | Alta | `vka_tdk_sgsr.inc` 13–17, 100–107, 130–145 | Histórico seguia após saída rejeitada (dev15 1807–1811, 2133–2139) | Nenhuma rejeição por validação na dev16 C | `test_sgsr_chain.inc` (falhou antes) | Gerações `ts_failed`/`ts_chain`, sem espera | `993ac201` |
| F5 | Média | `vka_tex.c` 5290–5300, `vka.h`, `vka_diagkit.inc` | `wide` e `tiny` se sobrepõem sem medida | Limite inferior já calculável | `test_tdk16.py` `test_overlap` | Contador `both` | `ffe1f85d` |
| F10 | Média | `TemporalDiagKit.java` | Interrupção silenciosa; retomada pulava a confirmação; fase 4 sem conclusão | — | Protótipo + javac API 36 | `awaited`, `interrupted()` | `d84e799c`; telefone pendente |
| F11 | Média | `TemporalDiagKit.java` `open()` | O diálogo do kit tira o foco e interrompe a própria captura | Antes de `d84e799c` a interrupção era silenciosa | Protótipo (cenário 3) + javac | Aviso em vez de diálogo durante a captura | `a5e0d52f`; telefone pendente |
| F12 | Média (bloqueia D/E) | `gsr2/gsr2_activate.comp` 31–44; `kfov=1` em `vka_tdk_sgsr_gpu.inc` 184–186 | Teste simétrico contra o Z atual rejeita geometria estática sob translação | Giro puro não explica a fase 2; o upstream é pior | `depthclip_model.py`; falta caso de translação em `run.sh` | Comparar com o Z reprojetado (canal extra no campo do TDK) | Proposta |
| F8 | Média | `vka_tdk_motion.inc` 66–74, `vka_tdk_sgsr_gpu.inc` 214 | Cerca de 106 MB retidos após sessão parcial ou falha de submissão | Liberados ao fim do processo | Sessão parcial no lavapipe, contagem de alocações | Liberar ao sair do estado ativo, via `vka_after(fence)` | Proposta |
| F9 | Média | `vka_dev.c` 725–730 | Callback inline na thread de replay, concorrente com a de conclusão | Nunca observado (H4) | Teste de estresse com fences já concluídos | Sempre enfileirar para a thread de conclusão | Proposta; `ts_failed` já é atômico |
| F6 | Baixa (latente) | `vka_enc.c` 535 | `vka_enc_call` não confere `cb == g_ecb` | Hoje sempre coincidem | Asserção em build de teste | Recusar a chamada com `cb` diferente | Proposta |
| F13 | Baixa | `TemporalArchive.java` 145–156 | "parcial" mistura truncamento e qualidade | Os critérios estão no `session.json` | Comparar campos | Separar `truncated` de `quality` | Proposta |
| L1 | Limitação | `vka_tdk_sgsr.inc` (`ts_draw`/`ts_end`) | Área ativa da resolução dinâmica bloqueia o SGSR2 no combate | Documentado na dev16 | Gates `viewport` 52 | Separar tamanho físico, área ativa e UV | Próxima rodada |

Os commits seguem a ordem da tabela, cada um revertível sozinho. Nenhum toca a cadeia de shaders (`dmsh_*`, `vk_android_*`).

## 5 · Decisão

**Bloqueios para D/E**

1. Falta um par B/C pareado (H2). Sem ele, C−B não pode ser estimado.
2. Logo depois do kit, a 366 MHz, já há gpu p50 de 30,7 ms. Mais 5,4 ms de SGSR2 passa do teto, então só uma substituição real cabe.
3. Combate sem execução SGSR2 (L1).
4. F12: o teste de profundidade precisa da variante reprojetada antes de qualquer leitura de qualidade.
5. As correções da dev17 ainda não rodaram no aparelho.

**Evidências**

| Afirmação | Base | Tipo |
|:--|:--|:--|
| Referência dev15 252/80/78/66/63 | Auditor sobre 072745 | Medida, reproduzida |
| Tempos da dev15 inválidos e da dev16 válidos | 072745 × 093740 | Medida |
| SGSR2 5,42 ms p50 a 366 MHz | 093740, 129 execuções | Medida, térmico 2 |
| B fase 1 perdida por empate de perfil | 093411 + `td_score` | Medida + código |
| Confusão térmica B×C | `janelas.py` sobre 093411/093740 | Medida |
| Sobreposição `wide`/`tiny` ≥ 1165–2787 por fase | 093740 | Limite inferior |
| Rejeição estática sob translação | `depthclip_model.py` | Modelo |
| Rejeição maior na fase 3 que na 2 | 093740 | Medida, causa não isolada |
| Diálogo interrompe a captura | Código + `onWindowFocusChanged` | Inspeção + protótipo |
| Custo com o kit fechado | Código | Inspeção (H5) |
| Qualidade visual | — | Não medida |

**Reinício?** Não. Os dados da C são privados e nada atrasado alimenta o quadro exibido. O HUD não é afetado, e a C só acrescenta trabalho porque é diagnóstica. A base `935d64cc` com os commits da dev17 continua sendo a última base válida. D/E devem nascer isolados dela, depois de desacoplar o detector do #9227.

**Próximo experimento mínimo**

1. Instalar a dev17 assinada pelo proprietário sobre a dev16, preservando o pack.
2. Escolher um trecho fixo da missão e rodar, a partir do térmico 0 e de 1000 MHz e com resfriamento entre execuções: A 15 s → B → C, e depois A → C → B. Se possível, três repetições.
3. Para cada par, compartilhar o ZIP e o log. Aceitar quando B tiver consenso 64 na fase 1, nenhuma interrupção indevida ao abrir o kit e C−B estimável por janela no mesmo teto de MHz.
4. Em paralelo, sem telefone: acrescentar a `run.sh` quadros sintéticos com translação para frente e comparar o Activate atual com a variante reprojetada no lavapipe.

**Só o telefone valida:** o consenso da fase 1 com F2, o fluxo Android com F10 e F11, o custo real de `gw_both`, os tempos no Adreno, o térmico e o HUD.

## Entrega

- Branch `review/temporal-diagkit-dev17` com os commits `4dd71a0e`, `e21eb65a`, `993ac201`, `ffe1f85d`, `d84e799c`, `a5e0d52f` e o deste documento.
- APK de referência `Peanuts-0.2.1-dev17.apk`, pacote `dev.nxnative.android.peanutsdev`, versão 0.2.1-dev17, código 200116, 38.736.696 bytes, SHA-256 `f43383a0c4db9172196ebaa1e588f1dbedbc48456f1bd8eb6f63488311b0c975`. Ele é gerado do commit `a5e0d52f`, e cada log registra o commit `a5e0d52f3ac7` na linha `nxnative`. O commit da documentação não altera o app. Os assets `pack/` (ferramentas do construtor), `profiles/`, `python.zip` e as bibliotecas de tradução coincidem com a dev16. **A assinatura é de uma chave de depuração descartável** (certificado SHA-256 `51e7e7e7…0e16`), diferente da chave da dev16. O Android não aceita este APK como atualização, e desinstalar a dev16 apaga o pack. Use-o para conferência ou em instalação limpa.
- Para reusar o pack, gere com a sua chave, na raiz do repositório:

```sh
cd android/app && ANDROID_HOME=<sdk> gradle apk -PnxApp=peanuts -PnxAppId=peanutsdev \
  -PnxGames=01002B00111A2000 -PnxVersion=0.2.1-dev17 -PnxVersionCode=200116 -PnxPackStage=<estágio do pack>
```

O estágio é o mesmo usado na dev16. O `fontTools` precisa estar instalado; sem ele, a fonte `nintendo_ext.ttf` sai vazia e os ícones de botão aparecem como "?".
