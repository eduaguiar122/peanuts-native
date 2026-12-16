# Temporal DiagKit dev15 · SGSR2 em saída privada

**[Auditoria do aparelho e ensaio de armazenamento](audit/README.md)**

A dev15 executa Convert, Activate e Upscale do Snapdragon GSR2 durante a coleta no caminho NVN clássico. A imagem calculada é privada. A tela continua no caminho já configurado. A câmera é confirmada após a conclusão do trabalho da GPU, quando apresentar o resultado poderia combinar uma cena atrasada com outra interface.

Esta prévia testa a captura em Age of Calamity, no Galaxy S24 Ultra. Ainda não há resultado da dev15 no aparelho. O objetivo é uma fonte estável de 30 FPS com tela a 60 Hz. Cada quadro real tem 33,33 ms, dois períodos de 16,67 ms. O kit registra os alvos e preserva as configurações do sistema. A geração de quadros fica desligada no teste.

## Uma sessão no Android

1. Atualize a dev14 com a dev15, sem desinstalar nem limpar os dados. O pacote é dev.nxnative.android.peanutsdev, código 200114. A assinatura e os três arquivos internos de assets/pack coincidem. O pack do jogo permanece no aparelho.
2. Antes de iniciar o jogo, use escala 1×, limite de 30 FPS e painel a 60 Hz. Desative a geração de quadros e mantenha o mesmo driver. A escala seletiva 810p-1080p da execução anterior poderia alterar os alvos que queremos observar. A saída de diagnóstico já faz a ampliação. Preserve o resfriamento habitual.
3. Entre em uma missão com HUD. No painel dentro do jogo abra Temporal DiagKit e toque em **Iniciar SGSR2**. Mantenha o jogo em primeiro plano. Siga os avisos de câmera parada, giro lento também na vertical, movimento do personagem com câmera fixa e combate com HUD. Aguarde o aviso final, mesmo se houver queda de FPS.
4. Volte ao kit e escolha **Compartilhar ZIP**. Guarde também o log da mesma execução. Uma captura parcial ainda permite identificar o motivo das rejeições. Se o aparelho aquecer demais, interrompa o teste. Feche o jogo ao terminar para liberar os buffers de diagnóstico.

O aumento de carga vale durante a coleta. Não é necessário Termux ou root. A dev15 não instala mods nem solicita uma nova tradução do jogo. As capturas contêm metadados do aparelho, identificadores de recursos e amostras numéricas. Mantenha o ZIP e o log privados.

## Auditoria local e leitura dos resultados

Use Python 3.9 ou posterior na raiz do projeto ou do kit offline.

```sh
python3 peanuts/tests/test_tdk_audit.py
python3 peanuts/scripts/tdk_audit.py captura.zip jogo.log > relatorio.json
```

O log é opcional. Com ambos os arquivos, o auditor exige os mesmos eventos na mesma ordem. Se o ciclo estiver incompleto, use `python3 peanuts/scripts/temporal_diagkit.py captura.zip` para examinar as fases disponíveis. O esquema 8 recebe o evento adicional `sgsr`. Por fase, consulte `phases → número → sgsr`.

| Campo | Interpretação |
|---|---|
| gates | Resultado por par. view indica quebra de continuidade. viewport indica entrada fora de 1440×810. color, reader, composite e hud localizam elos ausentes. expired indica perda da posição no anel. resources indica indisponibilidade na GPU. |
| counts | Pontos medidos, vetos, pontos com histórico positivo, reinícios, quadros acumulados e correspondências com o grafo detalhado. O teto é 63 pares por fase. |
| mean_history | Média do peso aplicado ao histórico nos pontos da grade, incluindo os vetos com peso zero. |
| delta_y e peak_y | Distribuições da média e do máximo por quadro da variação absoluta de Y na mistura temporal, antes de limitar a saída. A grade 16×9 não cobre todos os pixels. Mudança de Y não comprova ghosting. |
| clip | Média por quadro do fator de rejeição combinado de profundidade e velocidade. |
| gpu_ms | Mediana, percentil 95 e máximo das marcas de tempo dos três passes, quando disponíveis. Inclui barreiras internas. Exclui a produção de vetores, captura inicial, leitura final e apresentação. |
| replay_interval_ms | Intervalos entre eventos de fim de quadro do replay. Medir a cadência da tela exigirá dados de apresentação. |

## Limites e próximos critérios

Os vetores descrevem a câmera e o Z reverso. Não há prova de vetores por objeto ou jitter nativo. O deslocamento de jitter é zero. O vínculo com o HUD identifica uma composição candidata. Elementos já gravados na cena e movimentos independentes podem gerar rastros. O veto por profundidade e confiança reduz o risco, sem garantir imagem limpa.

A dev14 forneceu 243 pares verificados em 252, nove transições de resolução e 12 cadeias observadas. Duas das 12 tinham área ativa menor que a textura. Esses dados validam a escolha do ponto de captura. Somente uma sessão da dev15 poderá medir o uso do histórico no jogo.

Antes de substituir a apresentação, revisar a continuidade nos trechos de resolução fixa, as mudanças de Y em movimento, o custo por fase e uma comparação visual controlada com e sem histórico. O modo privado não mede latência do painel nem permite avaliar a imagem reconstruída a olho.

[Orientações para revisão de código](CLAUDE.md) · [Evidência da dev14](../tdk14/AUDITORIA.md)
