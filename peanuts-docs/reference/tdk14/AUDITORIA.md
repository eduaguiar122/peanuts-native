# Dev14 · Encerramento da coleta de referência

**Não repetir as quatro fases.** A execução em hardware foi suficiente para testar aquisição, confirmação das poses e ordem de composição. O próximo passo é um experimento de renderização com controle visual. Uma repetição do mesmo protocolo não fornece a semântica do HUD, jitter ausente ou velocidades individuais de personagens.

[Dados agregados](dev14.json) · [Reprojeção esparsa](centros-dev14.json) · [Referência dev13](README.md)

## O que foi medido

Galaxy S24 Ultra SM-S928B, Turnip T31v2, APK 0.2.1-dev14 em c2a6978937ea, Age of Calamity 01002B00111A2000, build C3CF52BF2B05D731, escala seletiva 810p-1080p. O ZIP foi validado por SHA-256 e confrontado com o log. Os 17.386 eventos TDK coincidem na ordem e nos campos, sem truncamento ou registros malformados. Cada fase contém uma descoberta e 64 quadros com consenso de câmera e duas leituras de Z.

| Ação solicitada | Janela de replay | Campos densos aceitos / pares | Mudanças de tamanho | Cadeias ordenadas | Centros reprojetados |
|---|---:|---:|---:|---:|---:|
| Câmera parada | 2,574 s | 54/63 | 9 | 3/3 | 2.430 |
| Rotação | 2,259 s | 63/63 | 0 | 3/3 | 2.779 |
| Personagem | 2,629 s | 63/63 | 0 | 3/3 | 2.646 |
| Combate | 2,521 s | 63/63 | 0 | 3/3 | 2.831 |
| Total | | 243/252 | 9 | 12/12 | 10.686 |

## Por que o app indicou captura parcial

TemporalArchive compara a contagem bruta com o teto de 252 pares. Preservamos esse estado original em producer_status. Na primeira fase o viewport passou de 1440×810 para 1008×567 e voltou gradualmente até 1136×639. Os nove pares excluídos são exatamente essas transições. Os outros 243 pares tiveram resultados válidos, inclusive todos os 126 pares das fases 3 e 4. Na dev13, essas fases não produziram nenhum campo denso aceito.

A função resolution_resets exige dois registros independentes de recusa por mudança de vista, quadros e slots consecutivos, dimensões distintas de mesma proporção, identidade e orientação estáveis, votos da GPU em comum e ausência de amostras calculadas no par recusado. Uma troca de geração, camada, orientação, amostra ausente ou expirada continua sendo uma lacuna. Os nove pares não foram reclassificados como campos calculados. A política exige reiniciar o histórico nessas transições.

## Correção do auditor offline

O analisador inicial localizou dez cadeias. Nos quadros 1357 e 1383 o viewport de 1056×594 ou 1120×630 ocupava parte da imagem de 1440×810. Em vka_diagkit.inc, td_begin registra as dimensões da imagem em D0 e td_draw registra o viewport em pose.rect. O auditor usava pose.rect como tamanho da imagem de cor de entrada.

Agora depth_extent verifica o mesmo D0 na primeira leitura, na última escrita e na leitura tardia. Confere identidade, formato, camada, mip, área e contenção do viewport. A consulta à cadeia usa a dimensão comprovada da imagem. Os dois casos adicionais têm sequência temporal confirmada. Suas 90 posições continuam sem correspondência espacial garantida entre cor e Z, pois a transformação UV não foi exportada. Os 450 pontos restantes permitem comparação por grade normalizada. O grafo só detalha os passos 6, 32 e 58. Os limites de registro omitiram eventos de desenho e o grafo não é exaustivo.

## O que os números sustentam

- **Movimento.** A validação numérica de 10.119 testemunhos registrou erro máximo de reprojeção de 0,001324 pixel nos pontos comparáveis. A reprodução esparsa com Z tardio conferiu 10.686 centros nos 243 pares. O maior desvio da média por par foi 0,000600 pixel. Esses testes verificam a matemática da câmera. Não medem erro de vetores de objetos.
- **Orientação.** Nas fases 2 a 4 a orientação usada venceu o sinal vertical alternativo em 171 pares, empatou em 13 e perdeu em 5. Contra movimento zero houve 174 vitórias, 6 empates e 9 derrotas. As comparações usam os pontos testáveis nas duas hipóteses.
- **Profundidade no mesmo quadro.** De 933.120 comparações D24 houve 913.325 valores positivos idênticos, 19.640 pares de zeros, 76 diferenças pequenas e 79 aproximações acima do limiar. As 155 mudanças ocorreram em seis quadros da fase de personagem. As duas leituras não são universalmente intercambiáveis.
- **Profundidade entre quadros.** De 249.045 amostras, 209.401 permitiram comparação direta. Houve 181.802 concordâncias e 27.599 divergências, ou 86,82% de concordância entre as comparáveis. As demais ficaram em bordas, fora da imagem ou sem profundidade. Não reutilizar histórico indiscriminadamente.
- **HUD.** Mudaram 27 de 540 centros RGB. As posições 43 e 44 da grade de 9×5 mudaram nas 12 sequências. A posição 36 mudou apenas nas três sequências de combate. Um quadro de combate mostrou mudanças em dois passes distintos. São regiões candidatas, sem prova visual de que todo o HUD foi isolado.
- **Jitter.** Nenhum padrão Halton foi reconhecido e a maior componente absoluta do centro de projeção observado ficou abaixo de 0,000112 pixel. Não inferir ausência de jitter aplicado em outro estágio. Nenhuma chamada nativa instrumentada forneceu movimento de objetos.
- **Desempenho.** As janelas NVN de 300 quadros terminadas em 1500, 1800, 2100 e 2400 tiveram p50 de 33,38, 33,28, 34,27 e 35,25 ms. Os p95 foram 37,02, 38,11, 46,50 e 47,58 ms. Incluem intervalos fora da coleta. Não demonstram estabilidade a 30 FPS nem isolam o custo da instrumentação.

## Orientação para revisão e implementação

1. Preservar esta captura como referência privada. O resultado sem lacunas em coverage_issues diz respeito aos controles implementados. Os campos densos são transitórios e os pontos de verificação exportados são esparsos.
2. Prototipar o caminho da cena antes da composição e comparar a saída com e sem reconstrução em regiões de texto e efeitos. Não fixar índices de passe. Monitorar as posições 36, 43 e 44 como controles locais.
3. Manter uma alternativa espacial e rejeitar histórico em descontinuidades, troca de resolução, bordas e desoclusões. Tratar movimento independente e transparências por máscaras ou vetores próprios. Validar a origem e o sinal de jitter antes de qualquer injeção.
4. O processamento diferido do diagnóstico depende da conclusão posterior da GPU. A implementação ao vivo precisa de dados disponíveis a tempo do passe de cena e de medição do custo no aparelho. SGSR2 continua desligado. A próxima execução no aparelho deve testar uma mudança visual concreta.

## Reprodução

Na raiz da revisão ou do kit offline, use Python 3.9+ e os originais locais. Os relatórios contêm somente agregados.

    python3 peanuts/tests/test_tdk_audit.py
    python3 peanuts/scripts/tdk_audit.py captura.zip execucao.log.txt > auditoria.json
    python3 peanuts/scripts/tdk_centers.py captura.zip execucao.log.txt > centros.json

Passaram os testes de regressão do auditor, da integração Polar e de controle, o mock com callbacks atrasados, a exportação Java e os testes Vulkan com SwiftShader. Os relatórios das versões dev12 e dev13 foram reproduzidos byte a byte. A correção é exclusiva da análise offline. Não é necessário substituir o APK nem alterar o pack.
