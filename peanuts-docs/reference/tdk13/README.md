# Temporal DiagKit dev13 · Contrato de medição

## 1. Especificação

As três decisões de produto foram confirmadas pelo responsável pelo port.

| Pergunta | Decisão | Como verificar |
|---|---|---|
| O que precisa estar validado antes do SGSR2? | Sincronismo da cor, Z e composição do HUD | Associar observações do mesmo quadro e declarar toda lacuna. Manter a apresentação existente. |
| Qual fluxo precisa de protótipo? | Exclusivamente a captura Android dentro do jogo | Abrir o painel, iniciar as quatro fases, recuperar de interrupção, exportar e voltar ao jogo. |
| Qual é o primeiro alvo? | Galaxy S24 Ultra, saída 1920×1080 e 30 FPS com HUD nítido e estabilidade | Medir intervalos de apresentação e revisar texto em movimento. A resolução interna pode ser 1440×810. |

A [referência dev12](../../../dm/games/01002B00111A2000/tdk-dev12.md) documenta o cenário. Em 128 poses, a última escrita de profundidade ocorreu 14 a 20 passes depois da captura antecipada. A vista final teve dois ou três passes candidatos em cada quadro. O grafo disponível cobre só três quadros de cada fase. Números de passe são observações locais e nunca servem de regra para outro quadro.

### Invariantes de medição

1. A unidade de trabalho é a identidade de fase e quadro de replay, sem cruzar frames interpolados. Manter serial, geração, camada e formato da vista. Usar a mesma fila com barreiras e conclusão confirmada. Nenhuma espera global ou leitura da CPU antes da fence. O perfil, o pack, o tradutor de shaders, as configurações do jogador e a imagem apresentada permanecem intactos.
2. Reservar o plano esparso do passe de movimento até o callback. Comparar com o último plano válido da mesma vista D24S8 com Z invertido. Usar 45 blocos de 9×9 nas mesmas coordenadas, 3.645 texels por quadro válido. Uma segunda leitura deve ser distinta. Marcar vista descontínua, último Z antigo, plano ausente ou formato incompatível. A medição geométrica de Z no mesmo quadro não exige uma VP antecipada. Contabilizar à parte os pares realmente aceitos pelo produtor.
3. Para D24 guardar a diferença entre inteiros mascarados a 24 bits. Com Z invertido, um valor posterior maior indica superfície mais próxima. Separar zeros sem geometria, aparecimento, desaparecimento, igualdade, pequenas diferenças e mudanças acima da tolerância. Para os dois valores positivos, a regra diagnóstica é |b−a| > 0,01 × max(a,b) + 0,00001 × (2²⁴−1). Reportar também mudanças exatas. Esse limiar não demonstra correspondência física nem distância em metros.
4. Comparar os 45 centros de cor da mesma vista de saída antes e depois dos passes candidatos. Usar a cadeia observada entre a cor na resolução de renderização, o intermediário e a vista de saída, verificando descarte, formato, camada, geração e escritas conhecidas. Recusar lacunas e ambiguidades. Medir variação de cor por posição na vista, sem exportar quadros completos. Uma mudança pode ser efeito ou interface. Igualdade em poucos centros não prova que todo o HUD está ausente.
5. Só associar o Z tardio ao caminho de cor se a leitura estiver após a última escrita conhecida e antes da produção da cor de cena observada. Informar cobertura e conflitos. Esta ordem é condição necessária para a hipótese estudada, não prova de que a cor resulta desse Z. Um frame sem grafo é indeterminado.
6. Preservar leitura de sessões antigas sem atribuir observações novas a elas. Validar comprimento, contagens, unicidade, inteiros, ordem, limites, integridade do JSONL e igualdade com o log opcional. A exportação parcial deve continuar recuperável. Nada de imagens integrais, chaves ou dados do jogo no GitHub.

### Critérios de saída

O orçamento de apresentação é 1000/30 ≈ 33,33 ms. Medir no mesmo local, com Turnip T31v2, escala seletiva 810p-1080p e geração de quadros desligada. Repetir com coleta desligada e ligada. Separar aquecimento, pausas, carregamento e cortes. Relatar distribuição dos tempos, quedas e duração efetivamente observada. Usar capturas visuais locais de texto e partículas como evidência independente, inclusive ao mover a câmera. GPU ocupada abaixo do orçamento, isoladamente, não comprova cadência. Não ativar histórico até verificar a associação e a imagem em hardware. O teste de host só demonstra a implementação dos controles.

## 2. Protótipo Android

Abra [android.html](android.html) em um navegador local. A paisagem é uma ilustração original e os estados são simulados. Não há rede, permissões nem captura real. O fluxo inicia no menu sobre o jogo. Experimente uma sequência completa e outra com perda de foco. O teste manual avança uma fase por toque. No aparelho os avisos são temporizados. Os ícones, cores e a folha de compartilhamento variam por aparelho.

## 3. Divisão da implementação

| Trabalho | Resultado verificável |
|---|---|
| A. Plano antecipado e medição D24 | O dado sobrevive a múltiplas regravações sem nova cópia integral. Testar valores conhecidos, zeros e última escrita posterior. |
| B. Evidência de cor | Centros pareados, controle de identidade e ordem. Testar mudança, ausência, repetição e alias. |
| C. Exportação e análise offline | ZIP com versão explícita, relatório por fase, casos de perda isolados e compatibilidade com dev12. |
| D. Teste de integração | Simulação com callbacks fora de ordem, validação de arquivo e comparação com a referência. |
| E. Revisão no aparelho | Verificar qualidade e custo. Decidir a passagem para experimento posterior. |

## 4. Ajustes

Reproduzir primeiro o caso que falhou. Ajustar somente a variável implicada. Registrar hipótese, evidência, teste novo e diferenças no resultado. Comparar sempre com o mesmo denominador e preservar o controle anterior. Manter os fluxos de continuação e compartilhamento de sessão incompleta.

## 5. Reinício condicionado

Interromper o caminho experimental se depender de números de passe fixos, se misturar vistas ou se exigir alterar a apresentação para produzir a prova que falta. Preservar resultados, testes e a causa identificada. Abrir uma ramificação nova a partir de tdk-dev12-audit ou do último ponto comprovado. Reaplicar só as mudanças mínimas que passam nos controles e comparar com o caso que motivou o reinício. Não apagar a tentativa original nem perder o histórico. Um intervalo de uso da ferramenta não é motivo para reescrever o projeto.

## Resultado da implementação e ponto de retomada

[Revisão independente para Claude Code](CLAUDE.md) · [Uso geral e arquitetura anterior](../temporal-diagkit.md)

O APK de teste 0.2.1-dev13 foi compilado em 0dc6be17 para arm64-v8a, pacote dev.nxnative.android.peanutsdev, código 200112, depurável. A assinatura usa o mesmo certificado da dev12. A primeira comparação encontrou dois documentos da auditoria anterior em tools.zip. Após excluir esses dois caminhos do empacotamento, os arquivos de assets/pack/ ficaram idênticos aos da dev12, inclusive a versão d72530449ae20309. Nenhuma alteração ao perfil ou à tradução dos shaders. Use o pack existente. Não desinstale o app nem apague dados.

- O plano antecipado usa mais 14.768 bytes por quadro reservado, 1.890.304 bytes para 128 quadros. A leitura esparsa original vai diretamente ao plano reservado. Os dois planos de reuso continuam separados.
- Na dev12 havia uma cadeia candidata em 12/12 quadros com grafo. Só 5/12 continham eventos de cor da base e de todos os passes candidatos na mesma vista. A seleção dependia em parte dos passes do quadro anterior. A dev13 reserva até 12 leituras extras por quadro com grafo para uma única saída elegível RGBA8 de pelo menos 1280×720, incluindo regravações. Isso adiciona até 103.680 bytes de staging de cor. Há custos adicionais de comandos, barreiras e exportação. O filtro de elegibilidade continua ativo.
- O esquema 7 preserva os 45 pares centrais D24 e as classes dos 3.645 pontos por quadro aceito, além dos valores RGB em grades elegíveis. A contagem de grades na interface inclui todas as vistas amostradas com RGB. Só a análise offline verifica a cadeia. O ZIP contém amostras do jogo e dados do aparelho. Mantenha-o privado.
- A elegibilidade da composição exige a mesma vista de Z no passe inicial, na última escrita e na leitura tardia. O analisador confere a ordem do grafo, identifica conflitos locais e separa as grades ordenadas das hipóteses sem dados suficientes. Uma divergência de Z indica que os dois momentos não são intercambiáveis naquela posição. Igualdade parcial não comprova equivalência da cena.

### Verificações realizadas

- O relatório da dev12 foi reproduzido byte a byte com os 11.115 eventos do ZIP e do log. Os resultados de 116/124 pares de câmera pertencem à dev12.
- Passaram 10 testes do auditor, 2 de integração Polar, 26 de controle, regressões de escala, módulos e sessões anteriores. A simulação C com UBSan e exportação Java cobriu reuso dos planos, callbacks atrasados, última escrita sem nova leitura e adulteração do ZIP. Dois ensaios em Vulkan por software compararam 3 campos sintéticos de 1440×810 com 3.320 verificações de CPU por ensaio. O maior erro nesses pontos foi 0 px.
- Em ensaio separado, a estrutura dos eventos da dev12 recebeu valores de Z e RGB **sintéticos**. A exportação Java e a análise do ZIP contra o log reconheceram 128 comparações e 12 cadeias com a mudança injetada. As lacunas de câmera das fases 1 e 4 permaneceram visíveis. Esse teste verifica a lógica, sem medir o jogo na dev13.
- Os fluxos simulados de toque, interrupção, continuação e exportação foram testados em Chromium a 880×400, 780×360, 640×320 e 390×840. O APK passou em Gradle, apksigner, inspeção do manifesto, integridade do ZIP e presença dos eventos na biblioteca nativa.

### Próxima verificação no Galaxy S24 Ultra

A dev13 ainda não foi iniciada em hardware. Não há medição de estabilidade, cadência ou temperatura dessa versão com Turnip ou com o driver de sistema. A meta é 1920×1080 a 30 FPS. Compare com a dev12 mantendo driver, refrigeração, limite de FPS, cena e escala. Desative a geração de quadros. Após o carregamento, abra **Temporal DiagKit → Iniciar** no painel em jogo. Siga os avisos por cerca de 30 segundos.

1. Mantenha a câmera parada.
2. Gire lentamente, inclusive na vertical.
3. Mova o personagem com a câmera fixa.
4. Entre em combate com HUD visível.

Após o último aviso, volte a **Temporal DiagKit → Compartilhar ZIP**. Se perder o foco, retome em **Continuar**. Se necessário, compartilhe a parte já obtida antes de reiniciar. Guarde também o log da mesma execução para conferência. Sem Termux, root ou captura externa. Antes de planejar nova coleta, avalie as lacunas com o roteiro de revisão. A condição de reinício da etapa 5 ainda não foi observada.
