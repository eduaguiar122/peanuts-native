# Temporal DiagKit dev14 · Coleta e validação depois da conclusão na GPU

**[Resultado da execução na dev14 e encerramento da coleta](AUDITORIA.md)**
[Auditoria dev13](dev13.json) · [Reconstrução esparsa](centros.json) · [Contrato original](../tdk13/README.md)

## Evidência do aparelho na dev13

Galaxy S24 Ultra SM-S928B, Turnip T31v2, Age of Calamity 01002B00111A2000, build C3CF52BF2B05D731, escala 810p-1080p. A dev13 em 0dc6be17 exportou 11.227 eventos idênticos no ZIP e no log, sem truncamento. Cada janela começou cerca de sete segundos após a anterior. A duração abaixo mede do evento begin ao último frame de replay, incluindo a descoberta. Não mede a duração da ação do jogador.

| Fase pedida | Janela | Poses | Quadros com todos os UBOs pendentes na CPU | Pares densos aceitos | Pares esparsos reproduzidos |
|---|---:|---:|---:|---:|---:|
| Câmera parada | 1,114 s | 32 | 3 | 25/31 | 31/31 |
| Rotação | 1,108 s | 32 | 0 | 31/31 | 31/31 |
| Personagem | 1,329 s | 32 | 30 | 0/31 | 31/31 |
| Combate | 1,481 s | 32 | 30 | 0/31 | 30/31 |

O motivo imediato das 68 perdas densas foi a ausência de duas leituras antecipadas da CPU em 61 pares e a reinicialização do histórico em sete. Um quadro indisponível pode afetar dois pares. A fase de combate mudou de 1440×810 para 1152×648 entre os quadros 2036 e 2037. A auditoria esparsa exclui esse par. Os intervalos de quadro NVN da janela de 300 quadros até 2100 tiveram mediana de 36,78 ms e p95 de 48,29 ms. A janela inclui outras atividades. A estabilidade a 30 FPS não foi demonstrada.

- **Cor e composição.** As 12 sequências observadas tinham amostras ordenadas, contra 5/12 com todas as leituras de cor na dev12. As grades estavam concentradas nos três primeiros quadros. Em cada sequência mudaram apenas as posições 43 e 44 da grade 9×5, contando a partir de zero. São dois pontos na última linha da vista. Em um caso a mudança só ocorreu no segundo passe candidato. A evidência localiza uma região para controle visual. Não identifica todos os elementos do HUD, transparências ou pós-processamento.
- **Profundidade.** Das 466.560 comparações na mesma posição, 415.122 mantiveram valores positivos idênticos, 51.437 permaneceram zeradas e uma aproximou a superfície no quadro 2030. O atraso em número de passes não implica, por si, mudança de geometria. Os centros de cor e profundidade representam posições normalizadas em vistas de tamanhos diferentes.
- **Câmera.** O script tdk_centers.py usa as duas VP e os centros tardios D24 exportados. Confere a máscara projetada e a média dos vetores com a medição nativa de cada par. Reproduziu 4.894 vetores em 123 pares. Entre eles, 2.404 vetores em 67 pares sem campo denso. Maior erro da média por par de 0,001247 pixel. Esse resultado não limita o erro individual nem mede o movimento independente dos objetos. Os mapas densos ausentes não são recuperáveis integralmente a partir da grade.
- **Origem das poses.** Os 123 pares tinham no mínimo 12 chaves distintas de vertex shader em comum com candidatos únicos que concordavam com a pose final antes ou no passe escolhido. Os valores foram confirmados após a GPU concluir o trabalho. A dev13 já tinha desistido do cálculo nesses casos de leitura antecipada indisponível.

## Mudanças da dev14 em c2a69789

- O início de cada janela passa de 2,4 para 3,5 s após o aviso. A captura tem uma descoberta e 64 quadros consecutivos por fase. A 30 FPS são cerca de 2,17 s de replay. O grafo detalhado é medido nos passos 6, 32 e 58. Uma nova solicitação não substitui a fase durante os 64 passos.
- TemporalDiagKit verifica o progresso no log em segundo plano 6,5 s após solicitar cada fase e admite até oito verificações adicionais a intervalos de um segundo. TemporalArchive.settled procura 65 eventos de quadro, 64 poses e 63 resultados de movimento nos últimos 4 MiB. Resultados rejeitados também contam para a conclusão. Se faltar confirmação, o painel avisa e prossegue após uma tolerância. O ZIP continua disponível para análise parcial. O mecanismo não exige acesso externo.
- tv_record guarda seis planos rotativos de Z. td_complete publica votos de shaders independentes a partir das cópias de uniformes confirmadas. A estimativa da CPU permanece como controle. tv_pump grava o cálculo Vulkan fora do passe, após ambas as confirmações, na fila de replay. tv_commit agenda a leitura das amostras após a segunda conclusão. Sem bloqueio global. O campo é transitório e o renderizador não o usa na apresentação.
- O esquema 8 registra o índice da amostra e os votos comuns. O auditor verifica a identidade do quadro, os votos, a assinatura de cada linha e o erro de reprojeção. Mudança de vista, menos de dois votos comuns, falha de envio ou plano sobrescrito produzem rejeição explícita. Os seis planos são um limite de retenção. O cálculo diferido serve ao diagnóstico e não resolve a latência de um upscaler em tempo real.
- Custo estimado para 1440×810 de 23.924.736 bytes de staging das poses e 47.450.112 bytes para profundidade, campo e testemunhos, além dos outros recursos e alinhamentos. O consumo e o tempo efetivos ainda precisam de medição no aparelho.

## Teste e revisão para Claude Code

Atualize sobre a dev13. Mesmo pacote de diagnóstico, certificado e arquivos de assets/pack/. Use o pack atual, Turnip T31v2, 810p-1080p, limite de 30 FPS e geração de quadros desligada. Mantenha a refrigeração constante. Espere o carregamento estabilizar. No painel em jogo abra **Temporal DiagKit → Iniciar**. Comece cada ação no aviso e mantenha até o próximo. Reserve cerca de 40 s, com tempo adicional se houver atrasos. Volte ao painel após a indicação de compartilhamento e exporte ZIP e log da mesma execução. Mantenha os originais privados.

Na raiz, com Python 3.9 ou posterior, execute os comandos abaixo. O log é opcional nos dois últimos. Se faltar uma fase, comece pelo primeiro.

    python3 peanuts/scripts/temporal_diagkit.py captura.zip > detalhes.json
    python3 peanuts/scripts/tdk_audit.py captura.zip execucao.log.txt > auditoria.json
    python3 peanuts/scripts/tdk_centers.py captura.zip execucao.log.txt > centros.json

Compare por fase window_ms, graph_steps, depth_gates, composition_gates, dense e witnesses. Trate 252 como teto de pares. Uma transição de resolução válida pode deixar o ZIP parcial. Para expired, meça o atraso das confirmações antes de aumentar memória. Para gpu_sources, inspecione a interseção de VS, passes e submissões. Para view, confirme o corte real. Não tente corrigir esses três casos apenas aumentando o temporizador. Se o grafo permanecer coerente, priorize um controle de interface visível e oculta ou uma região de texto conhecida. Jitter, movimento de objetos e isolamento do HUD continuam sem prova. SGSR2 permanece desativado.

## Validação local

Passaram os testes Python, o mock com UBSan e a exportação Java, inclusive fases incompletas, callbacks atrasados, planos expirados, falha de envio e validação de índices acima de 127. O mock com câmera estacionária aceitou 249 pares de 252 possíveis, com perdas provocadas por mudança de vista e quadro ausente. Em SwiftShader, 123 transformações desta sessão e três controles, com profundidade sintética a 1440×810, produziram 139.948 comparações CPU/GPU por execução em dois modos. O maior erro reportado nesses pontos foi zero. Isso não reconstitui as cenas originais. A dev14 foi compilada e verificada sem execução em dispositivo físico.
