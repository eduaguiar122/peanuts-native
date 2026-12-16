# SGSR2 no lugar da escala do jogo (modo D)

Age of Calamity, 1440×810 → 1920×1080 a 30 fps. Esta pasta reúne o trabalho do modo D em cinco etapas. A [auditoria da dev19](../tdk19/README.md) explica por que o modo C, que é diferido, não serve de base e por que o D é viável com as evidências que já existem.

| Etapa | Documento | Estado |
|:--|:--|:--|
| 1. Especificação, com cruzamento das referências e perguntas | [1-especificacao.md](1-especificacao.md), [precision.py](precision.py) | Pronta. As perguntas P1–P5 seguem os padrões indicados até haver resposta |
| 2. Protótipo interativo da UI e da lógica por quadro | [2-prototipo.html](2-prototipo.html), [2-prototipo.test.cjs](2-prototipo.test.cjs) | Pronto. 15 verificações em 3 tamanhos de tela passam |
| 3. Tarefas | [3-tarefas.md](3-tarefas.md) | Pronta: D0–D8 |
| 4. Implementação e ajustes | Commits das tarefas, cada um com o seu teste | D4 (controlador) feito: `vka_sgsr2d_ctl.h` reproduz o protótipo quadro a quadro em `run.sh`. Próximas: D0 e D1 |
| 5. Revisão contra os critérios de reinício | Seção 8 da especificação ("Quando reiniciar") | Em G4, com o teste no aparelho, e antes disso sempre que uma tarefa derrubar uma premissa |

## Como rodar

```sh
python3 peanuts-docs/reference/sgsr2-d/precision.py
NODE_PATH=$(npm root -g) node peanuts-docs/reference/sgsr2-d/2-prototipo.test.cjs   # Playwright com Chromium
```

O protótipo abre direto no navegador, sem servidor. Os números de partida são agregados das capturas da dev18. O custo do SGSR2 a 366 MHz e o tempo de GPU do jogo por teto aparecem na especificação. O resto é modelo.
