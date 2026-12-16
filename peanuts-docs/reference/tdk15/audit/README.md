# Auditoria da dev15 e ensaio de armazenamento do SGSR2

**Decisão.** Manter a apresentação atual. A dev15 demonstrou acumulação em saída privada, mas o combate teve zero saídas reconstruídas. Antes de medir ganho de GPU, é preciso corrigir a ordem das consultas e validar as coordenadas da resolução dinâmica. A compactação da luminância é a primeira candidata a entrar no renderizador.

[Resultados agregados do aparelho](device.json) · [Comparação de formatos](storage.json) · [Ensaio reproduzível](../../../../dm/tools/tdk/compare_storage.py)

## Evidência do aparelho

Age of Calamity 1.3.0, Galaxy S24 Ultra, Turnip T31v2, APK dev15 em 060878e7. A integridade interna do ZIP passou na verificação SHA-256. Os 17.029 eventos coincidem com o log em sequência e campos. Há quatro descobertas, 256 quadros com consenso de câmera e 252 pares candidatos. A sessão é parcial apesar de completa no tempo. Prolongar a mesma coleta não corrige os filtros.

O log registra DM_RES_SCALE=810p-1080p, limite de 30 FPS e DM_LSFG=0. A escala seletiva difere da configuração 1× sugerida. Alocação de imagem, área ativa de desenho e resolução final são grandezas separadas. Não há evidência de que só trocar a escala resolva o problema. Os cálculos usam o alvo informado de 60 Hz, ou 16,67 ms por atualização e 33,33 ms por quadro real. O valor informado pelo swapchain diverge da configuração declarada. O ZIP grava o alvo, sem comprovar a frequência física a cada quadro.

| Fase solicitada | Pares com movimento validado | Trocas de área | Área menor estável | SGSR2 aceito pelo app | Continuidade verificada | Com histórico positivo |
|---|---:|---:|---:|---:|---:|---:|
| Câmera parada | 54 | 9 | 48 | 6 | 6 | 5 |
| Giro | 54 | 8 | 44 | 10 | 5 | 4 |
| Personagem | 62 | 0 | 0 | 62 | 55 | 54 |
| Combate | 52 | 11 | 52 | 0 | 0 | 0 |
| Total | 222 | 28 | 144 | 78 | 66 | 63 |

O kit acionou o caminho de reconstrução em 80 pares. Dois falharam na leitura. Dos 78 aceitos, o app registrou 75 com uso de histórico. A auditoria exclui outros 12 por falta de continuidade demonstrável. Em 66 saídas restam três reinícios e 63 com contribuição temporal. A grade cobre 9.504 pontos, dos quais 5.628 usaram histórico. O peso médio foi 45,60% incluindo vetos e reinícios. Esses números não equivalem a qualidade visual.

## Falhas, confiança e risco de rastros

- Nos quadros 1806 e 2132, falharam todas as 1.125 testemunhas de movimento e os 144 pontos SGSR2 de cada quadro. Ambos registram timed=0. O segundo fence foi sinalizado para a lógica de coleta, porém os dados não passaram na verificação. A evidência não discrimina perda de comandos, leitura prematura ou outro erro do driver.
- Em vka_tdk_sgsr.inc, ts_run avança ts_last na gravação. A confirmação em ts_report vem depois. Os quadros 1807–1811 e 2133–2139 voltam com reset=0. Os resultados podem ser numericamente bons, mas falta comprovação do predecessor. Usar uma geração de histórico invalidável pelo callback, propagar a dependência dos voos pendentes e reiniciar no primeiro despacho seguro. Evitar espera síncrona por quadro.
- Em 2133, os 3.645 pontos de Z tinham valor na âncora e desapareceram na leitura tardia. A pose informa zpoints=0. As grades de cor dos passes 57, 58, 60 e 62 têm máximos RGBA zerados, voltando a apresentar valores em 63 e 70. O SGSR2 registrou luminância positiva e 97 pontos com histórico. As grades e etapas são diferentes. Essa coincidência exige verificar a submissão e o conteúdo com marcadores próprios. Pode ter ocorrido uma limpeza real. O evento depth_span gate=ok registra a comparação concluída. O auditor agora também sinaliza all_late_depth_missing.
- No conjunto de 933.120 amostras de profundidade, há 861.905 iguais, 67.516 limpas nos dois momentos, 29 mais próximas, 25 com desvio pequeno e os 3.645 desaparecimentos em 2133. A concentração do erro em um único quadro se perde na média.
- As 222 verificações de movimento correspondem a 99,11% dos 224 pares após as transições. A concordância geométrica entre pontos comparáveis é 125.207 / 150.323 = 83,29%. Por fase, 87,31%, 80,88%, 75,77% e 92,68%. O denominador exclui bordas, exterior e indefinidos. O maior erro de reprodução offline nas testemunhas é 0,00379 px. Reproduzir a conta com precisão não valida o movimento independente de cada objeto.
- Em giro, a comparação pareada contra posição estática favorece a câmera por 81,42% a 45,84%. Com personagem, 76,45% a 64,50%. No combate, 93,37% a 83,03%. Conservar os controles. Aumentar a tolerância apenas para elevar a concordância pode admitir histórico incorreto.
- No quadro 2080, o maior desvio absoluto de Y medido na mistura foi 0,39697 em um ponto, com média de 0,01724 no quadro. É uma prioridade de inspeção visual. Não há imagem de referência, vetores independentes comprovados nem jitter validado. O teste usa jitter zero e não permite declarar ausência de ghosting.

## Resolução dinâmica e HUD

Os 12 grafos detalhados mostram uma cadeia candidata até blends de interface. Cinco têm área ativa plena e sete têm área menor dentro da imagem 1440×810. Nesses sete, o primeiro leitor da cena usa uma variante de fragmento diferente dos cinco plenos. Os registros de módulos base apontam para os mesmos dois bindings de uniformes, conjunto 0, bindings 258 e 259. Os maiores deslocamentos estáticos observados são 156 e 16 bytes. Esses valores não definem o tamanho de uma matriz nem provam o significado dos campos. O grafo tem operações omitidas e descritores não resolvidos.

Em combate a área ativa foi de 1184×666 a 1360×765. ts_end descarta a captura HDR com área diferente de 1440×810 e ts_gate veta esses pares. No shader de conversão, a largura fixa também determina a indexação. Remover apenas o veto pode desalinhá-la com o campo de movimento.

1. Gravar a área ativa dos passes de cor e Z, scissor, origem, identificação do leitor e os coeficientes efetivamente usados na transformação UV, com proveniência por submissão. Instrumentar apenas esse caminho curto. Reservar leituras da fonte HDR nos três grafos de cada fase.
2. Separar passo de linha físico da área ativa e testar duas hipóteses, recorte dentro da textura ou imagem já reamostrada para a extensão física. Comparar pontos internos e bordas com o leitor original, incluindo inversão Y e centros de texel. A grade atual não determina a transformação.
3. Só após validar as coordenadas, habilitar primeiro os pares com área menor estável. Manter reinício nas trocas. Há 144 candidatos adicionais nesta execução, dos quais 52 em combate. É um teto de cobertura. Não comprova que todos produziriam saída válida.
4. Validar visualmente em composição anterior ao HUD, com câmera rápida, personagens, partículas e texto fixo. A confirmação atrasada impede trocar diretamente a imagem apresentada.

## Por que descartar os tempos dos passes

O log confirma o gravador de comandos em outra thread. Em vka_enc.c, ENC_FNS enfileira vkCmdDispatch, barreiras e cópias. Em vka_tdk_sgsr_gpu.inc, ts_clock obtém vkCmdResetQueryPool e vkCmdWriteTimestamp diretamente. ts_dispatch os invoca enquanto a gravação anterior ainda pode estar pendente. Isso permite medições fora de ordem e acesso simultâneo ao mesmo command buffer. Há 77 saídas marcadas timed=1. O quadro 2093 registra 13.254.047.122.244,18 µs em Activate e zero em Upscale. O mascaramento da subtração sem sinal pode ocultar inversões. A causa exata dos dois erros de leitura continua aberta.

O auditor desta revisão suprime gpu_ms para a dev15 e preserva os motivos. Para corrigir o runtime, seguir seg_write em vka_exec.c e passar cópias dos argumentos de reset e marcação por vka_enc_call. Usar chamada direta apenas quando o gravador estiver desligado. O profiler em vka_gprof.c usa vka_enc_sync como controle, com potencial de alterar a cadência. Verificar disponibilidade, contador válido, ordem, retorno de cada consulta e intervalo externo da submissão. Não converter ausência de medição em zero.

A mediana dos intervalos do replay na fase 3 foi 38,99 ms, com p95 de 46,26 ms. A janela de cinco segundos até o quadro 2167 registrou 27,2 FPS e GPU ocupada em 35,0 ms de mediana. A janela até 2456 registrou 28,0 FPS e 32,8 ms. Elas incluem trabalho de jogo e coleta. O replay teve picos de 598 e 833 ms nas fases 1 e 2. A criação dos recursos no primeiro uso merece pré-aquecimento medido. Não se pode atribuir os picos ou o custo total ao SGSR2 isoladamente. Manter o gerador de quadros desligado até medir o caminho real.

## Ensaio de armazenamento

O fork [eduaguiar122/snapdragon-gsr](https://github.com/eduaguiar122/snapdragon-gsr/tree/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v2) aponta exatamente para d926f074, base dos shaders locais. A Qualcomm oferece dois passes de fragmento, dois de compute e três de compute. A primeira variante é recomendada para velocidade móvel. A adaptação local trabalha com Z reverso, movimento reconstruído e veto por confiança. Uma troca de backend exige validar essas diferenças.

| Recurso da dev15 | Bytes lógicos |
|---|---:|
| Seis imagens 1440×810 RGBA16F | 55.987.200 |
| Três imagens 1920×1080 RGBA16F | 49.766.400 |
| Seis planos HDR e grades SGSR2 | 28.583.424 |
| Profundidade, campo e testemunhas | 47.450.112 |
| Poses, UBOs e amostras de Z | 23.924.736 |
| Grades de cor | 224.640 |
| Soma das parcelas | 205.936.512 |

O subtotal SGSR2 é 134.337.024 bytes, 128,11 MiB. A soma é 196,40 MiB, sem considerar alinhamento, alocador, compressão, estruturas auxiliares e demais recursos do jogo. Não é uma medição de RAM nem de tráfego externo.

Teste em SwiftShader com NDK 28.2, cinco quadros sintéticos com padrão em movimento, reprojeção, veto integral e reinício. Foram comparadas a imagem final e a textura de histórico completas em RGBA16F, 165.888.000 bytes por variante. Três execuções produziram os mesmos resultados.

| Variante isolada | Economia lógica | Resultado contra dev15 |
|---|---:|---|
| Dois históricos de luminância em R32_UINT com dois FP16 | 9.331.200 bytes | Zero bytes diferentes |
| Luminância compacta e YCoCg em 11/11/10 | 13.996.800 bytes no total | 28.591.906 bytes diferentes na cena e 27.389.567 no histórico |

No primeiro caso, Activate só lê XY. A referência empacota o par de meios em uma palavra de 32 bits. Validar suporte do formato, amostragem inteira e preservação dos valores no Adreno antes de adotar. A economia nominal de uma leitura e uma escrita de luma é 9.331.200 bytes por quadro integral, até 279.936.000 bytes/s a 30 FPS, ignorando caches e leituras condicionais. No segundo caso o erro médio absoluto RGB normalizado da cena foi 0,0005605, máximo 0,003357. A diferença é pequena, mas a quantização atinge quase todos os pixels. Priorizar só a luminância. Não inferir ganho de FPS com um teste de igualdade.

Para diagnóstico posterior, avaliar uma opção de gravar somente a grade no SSBO, sem a imagem privada final de 16.588.800 bytes nem as 144 regiões de cópia. Manter o modo completo como controle, pois remover essa saída elimina a leitura independente da imagem. Não reaproveitar memória de duas imagens com vidas sobrepostas.

## Referências e reprodução

- [Polar, captura Vulkan](https://github.com/eduaguiar122/Polar/blob/c4613d2e043ecb43ceb4b0db0de13403a192cd5b/dm/gfx/vk_android/vka_capture.c#L400) e [formato NVNCAP](https://github.com/eduaguiar122/Polar/blob/c4613d2e043ecb43ceb4b0db0de13403a192cd5b/dm/gfx/nvn/nvn_capture.h#L35). Aplicar identidade e diferenças por envio aos recursos selecionados. O formato prevê hashes em blocos de 4 KiB. Evitar esperar pela GPU a cada passo durante medições de desempenho.
- [Qualcomm, Activate](https://github.com/eduaguiar122/snapdragon-gsr/blob/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v2/include/glsl_3_pass_cs/sgsr2_activate.comp#L111) e [Convert](https://github.com/eduaguiar122/snapdragon-gsr/blob/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e/sgsr/v2/include/glsl_3_pass_cs/sgsr2_convert.comp#L112). As variantes do ensaio isolam as mudanças de formato.
- [AMD FSR2](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/1680d1edd5c034f88ebbbb793d8b88f8842cf804/src/ffx-fsr2-api/ffx_fsr2.cpp#L498). Dimensionar recursos pela resolução máxima, usar formatos por sinal e estudar aliasing só com prova de vida útil. O campo local também contém confiança e classificação, portanto reduzir para apenas XY perderia dados.

Na raiz desta revisão, com Python, NumPy, Linux, GCC, cabeçalhos Vulkan, ICD, glslc e spirv-val no ambiente, execute os comandos abaixo. O ensaio usa cópias temporárias e memória anônima. As leituras completas são sintéticas. Preserve os arquivos de jogo e as capturas reais em privado.

```sh
python3 peanuts/scripts/tdk_audit.py captura.zip jogo.log > auditoria.json
python3 peanuts/tests/test_tdk_audit.py
python3 peanuts/tests/test_tdk_polar.py
python3 dm/tools/tdk/compare_storage.py > formatos.json
```

Esta revisão altera o auditor offline e inclui um ensaio isolado. O APK, o pack e o renderizador da dev15 permanecem como estavam.
