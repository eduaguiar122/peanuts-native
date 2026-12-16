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
