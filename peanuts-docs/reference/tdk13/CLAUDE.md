# Revisão para Claude Code · Temporal DiagKit dev13

Revise a sincronização entre profundidade, cor e os passes candidatos de interface. Mantenha a apresentação existente, a câmera e o pack intactos. Antes de sugerir SGSR2, apresente as provas a favor e contra cada hipótese e um teste que a possa refutar. [Contrato e protótipo](README.md) · [Referência do aparelho e comparação com outros projetos](../../../dm/games/01002B00111A2000/tdk-dev12.md).

## Ponto de partida

Na raiz do fork, leia AGENTS.md e PEANUTS.md. Em uma cópia nova, use a tag tdk-dev13 e compare com tdk-dev12-audit. Para trabalho em andamento, mantenha a árvore do usuário intacta e use um worktree separado. O APK foi compilado em 0dc6be17. A documentação posterior registra a verificação. A pasta de downloads fica numa branch separada.

```sh
git fetch origin tag tdk-dev13 tag tdk-dev12-audit
git diff --stat tdk-dev12-audit..tdk-dev13
python3 peanuts/tests/test_tdk_audit.py
python3 peanuts/tests/test_tdk_polar.py
python3 dm/tools/tdk/motion_spv.py --check
sh dm/host/tests/temporal/modules.sh
sh dm/host/tests/temporal/diagkit.sh
python3 peanuts/tests/test_ctl.py
```

Use Python 3.9+, JDK, compilador C com UBSan, headers Vulkan e ferramentas de shader do NDK no PATH. Se preciso, defina VULKAN_INCLUDE com a pasta que contém vulkan/vulkan.h. O ZIP offline contém o primeiro teste Python, os analisadores e referências. Os demais testes requerem o repositório.

## Sequência de auditoria

1. **Reprodução.** Confira versão, build do jogo, driver e escala. O controle dev12 usou 01002B00111A2000, C3CF52BF2B05D731, Turnip T31v2 e 810p-1080p. Registre qualquer mudança. Mantenha sessão e log originais locais. Compare os eventos de ambos, quando disponíveis. Sem log, indique a falta dessa verificação independente.
2. **Profundidade.** Em dm/gfx/vk_android/vka_diagkit.inc, siga td_begin, td_end, tv_record, td_depth_span e td_complete. Confira os limites da região de staging, a vida útil até a fence, as barreiras e um caso com vários reaproveitamentos dos dois planos tardios. Em dm/temporal/diagkit.h e peanuts/scripts/temporal_diagkit.py, compare td_zclass com depth_spans. Verifique a mesma vista e a ordem estrita entre leitura inicial, última escrita e leitura tardia. Um zero representa o fundo segundo a convenção de Z invertido adotada. Estime mudanças com e sem tolerância.
3. **Cor.** Examine tc_begin, tc_end e tc_done em vka_tdk_color.inc, a barreira em vka_draw.c e candidate_chain e scene_alignment em peanuts/scripts/tdk_audit.py. Procure vistas diferentes com o mesmo tamanho, reuso de geração, cópia ou escrita intermediária, perda de HUD, descarte e diferenças de cobertura. Exija uma única amostra por passe e slot zero. O índice de passe só tem significado local. Não use a ordem dos callbacks para ordenar o replay.
4. **Controles visuais.** Compare a mesma cena parada e em movimento. Se o jogo permitir, repita com HUD visível e oculto. Se não permitir, use referência local de uma área de texto conhecida e uma área sem texto. Procure efeitos que também alteram RGB. Verifique crop, orientação, transformação de UV e transparências antes de comparar texels. Os 45 centros pareiam coordenadas normalizadas, sem garantia de correspondência geométrica entre vistas. Nenhum efeito pode ser classificado como HUD só por usar blend.
5. **Custo.** Compare trechos equivalentes com coleta desligada e ligada. Informe duração, driver, condição térmica, p50/p95/p99 de intervalos de apresentação, fração acima de 33,33 ms, travamentos e quedas de foco. Se faltarem tempos de apresentação, declare a lacuna. O intervalo entre eventos de replay não mede o instante de exibição.
6. **Decisão.** Entregue uma tabela por fase, com numerador e denominador, exceções por causa e a primeira evidência contraditória. Para cada falha reproduzível, acrescente teste antes de mudar um único componente. Se o caminho depender de uma lista fixa de passes ou alterar a imagem para validar a própria hipótese, siga o reinício condicionado do contrato. Preserve os dados e os commits anteriores.

## Leitura de uma coleta

```sh
python3 peanuts/scripts/temporal_diagkit.py captura.zip > detalhes.json
python3 peanuts/scripts/tdk_audit.py captura.zip execucao.log.txt > auditoria.json
```

Sem o log, omita o último argumento. Para uma sessão interrompida, use o primeiro comando. O segundo exige quatro sequências completas de quadros e consenso. Um arquivo marcado como parcial por pares de câmera ausentes pode ter dados úteis de cor e Z. Não publique a sessão, os detalhes nem o log. Compartilhe apenas agregados revisados.

- Espere 32 comparações de Z por fase e até 3 cadeias com cor por fase. Verifique depth_gates, depth_samples, observed_chains, composition_gates, composition_samples e coverage_issues. Um campo ausente ou um quadro sem grafo permanece desconhecido. A confirmação da câmera é separada, com até 31 pares por fase.
- Para mudança exata de Z, some appeared, gone, small, nearer e farther. Para a versão com tolerância, exclua small. Divida pelo total de 3.645 vezes o número de quadros válidos e informe a fração clear. Os 45 pares D24 por quadro permitem conferir os centros. Os demais texels só têm contagens agregadas.
- ordered_samples demonstra a ordem das observações disponíveis. color_changed conta centros que mudaram em alguma etapa. returned_to_base identifica os que voltaram ao valor inicial. both_changed usa Z com tolerância e cor por código RGB. max_code_step_sum dividido por points dá a média do maior salto por centro, em unidades de código de 8 bits. A métrica não mede luminância linear.
- O grafo tem limites. Inspecione graph_dropped, entradas não resolvidas e operações fora do registro. Mesmo 12/12 cadeias deixam 116 quadros sem esse teste e não provam que o Z produziu a cor ou que o HUD foi isolado.

## Critério para a próxima etapa

Se a cobertura falhar, localize o primeiro ponto perdido, distingua limitação do coletor de recurso ausente no jogo e faça uma tentativa dirigida com critério de parada. Se as leituras forem coerentes mas as grades não atingirem o texto, proponha uma pequena região de interesse antes e depois do blend e uma referência controlada. Não repita o mesmo experimento esperando informação que ele não exporta.

Ainda faltam uma fronteira de HUD comprovada visualmente, associação de profundidade à cena, exclusão de movimento independente e transparências, origem e sinal do jitter e regras de reinício do histórico. Verifique vetores de câmera contra objetos em movimento. Sem essas provas, preserve SGSR1 e mantenha a reconstrução temporal desativada. Não atribua FPS, estabilidade ou qualidade à dev13 sem execução no aparelho.
