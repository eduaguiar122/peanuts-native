# Temporal DiagKit · dev12

**[Dev15 · Coleta SGSR2 em saída privada, 30 FPS e 60 Hz](tdk15/README.md)**

**[Dev14 · Coleta após a confirmação da GPU e auditoria do aparelho](tdk14/README.md)**
**[Dev13 · Contrato, protótipo e verificação](tdk13/README.md)** · [Roteiro de revisão](tdk13/CLAUDE.md). Os valores de memória e o esquema abaixo descrevem a dev12.

## Objetivo e uso no Android

Esta build de diagnóstico captura sinais dentro do renderizador Vulkan. Ela mantém a imagem e a câmera do jogo sob controle do jogo. Não ativa reconstrução temporal, jitter artificial ou geração de vetores de objetos. A gravação pode custar tempo de CPU e GPU.

1. Abra a build de teste. Para repetir a coleta dev10 em Age of Calamity use 30 FPS e mantenha 810p-1080p. Para uma coleta de referência use 1×, sem geração de quadros, reinicie o jogo e entre numa fase com cenário detalhado e HUD. Aguarde a estabilização do carregamento. Evite diálogos, menus, transições e cortes de câmera.
2. Abra o painel do jogo, entre em **Temporal DiagKit** e toque em **Iniciar**. Volte ao jogo, mantenha-o em primeiro plano e obedeça aos quatro avisos. Comece a ação assim que aparecer o aviso e mantenha até o seguinte.
3. Primeiro, deixe a câmera parada. Depois, gire-a muito devagar, com um toque leve no analógico. Na terceira fase, mova o personagem sem mexer na câmera. Na última, faça um ataque com HUD, partículas e inimigos visíveis. Cada aviso antecede o disparo em cerca de 2,4 s. Os disparos têm intervalo de 7 s.
4. Aguarde o aviso final, cerca de 30 s no total. Reabra **Temporal DiagKit** e toque em **Compartilhar ZIP**. Envie o arquivo TDK-…zip inteiro. Se houver interrupção, use **Continuar**. Para uma nova sequência, encerre o jogo e inicie outra execução. Se falhar a exportação, **Share log** fornece um log mais amplo que pode incluir caminhos locais. Revise-o antes de compartilhar.

O temporizador indica fases solicitadas. Somente os eventos confirmam a gravação. A janela de cada fase depende do ritmo do jogo. Uma pausa, perda de foco ou menos de aproximadamente 7 quadros por segundo pode cortar a sequência. Se o controle ao vivo ou o log da sessão não estiverem disponíveis, o painel avisa. Não são necessários Termux, ADB, root, layer Vulkan ou um segundo aparelho.

## Arquitetura e fronteiras de confiança

- **Controle.** InGamePanel, GameActivity.temporalPhase e TemporalDiagKit.java enviam DM_VK_TDK pelo DM_CTL existente. A opção aparece em builds com NX_RELEASE desativado. O valor padrão 0 não dispara janela. Cada comando de 1 a 4 avança a fase. dm/temporal/diagkit.h reúne política de captura, seleção de passe e validação de profundidade sem dependência de Vulkan ou de IDs de jogo. O restante do adaptador gráfico está em dm/gfx/vk_android.
- **Identidade.** vka_exec.c fornece vka_temporal_frame. Cada fase solicita um quadro de descoberta e até 32 quadros de replay, o que permite observar até 31 pares consecutivos e dois ciclos de 16 amostras. O passo avança quando muda o quadro observado. O perfil usa dimensões, formato, número de cores e primeiro vertex shader com escrita de profundidade. td_score dá preferência a pré-passes e exclui superfícies quadradas. Pode escolher um reflexo ou um passe auxiliar. Confira os consumidores no grafo.
- **Recursos.** vka_draw.c chama td_begin, td_draw, td_cs e td_end. vka_diagkit.inc registra até 128 passes por quadro de referência, cinco mudanças de estado de fragmento por passe e até 384 dispatches. As referências são os três primeiros quadros amostrados de cada fase. O mapa não é um rastreamento exaustivo de cópias, instancing otimizado, pipelines ou dispatches. Um evento native em vka_exec.c registra a chamada explícita NVN2 quando ela ocorre. A ausência desse evento não exclui velocidade codificada por um jogo NVN clássico.
- **Uniformes.** td_uniforms cruza o binding com os descritores Vulkan do estágio de vértice nas primeiras 96 escritas elegíveis do passe. Amostra até 24 combinações de shader e binding, até 1 KiB cada, na primeira ocorrência. A sonda compara a visão da CPU no draw com a leitura da GPU após o passe. gpu_pending e cpu_unmapped qualificam a leitura da CPU. equal e different comparam os prefixos. GPU concluída não prova que o valor era idêntico em todos os draws. region é um rótulo local de buffer e deslocamento, passível de reutilização. Não prova identidade de objeto. As cópias utilizam o caminho de buffers com TRANSFER_SRC de vka_mem.c. Um novo adaptador precisa demonstrar esse uso antes de copiar.
- **Sincronização.** As cópias são gravadas fora do passe, depois da barreira de término, em staging mapeado do host. vka_diagkit_commit associa a conclusão à submissão com vka_after. Os slots são únicos durante as quatro fases e não exigem espera global por draw. Os limites de staging são 10.072.064 bytes para uniformes, Z e stencil e até 120.960 bytes para cor, além de estruturas em RAM, log e exportação. O custo de sincronização e de memória no dispositivo ainda requer medição. As regiões de uniformes e de cor são zeradas após a análise.
- **Câmera.** vt_decode procura matrizes 4×4 de perspectiva com transformação rígida em passos de 16 bytes nas duas orientações. vp_vote_stride exige concordância entre dois shaders distintos e rejeita empate. A matriz normalizada em ordem por linhas opera sobre vetores coluna. O evento ubo identifica shader, binding, deslocamento relativo, orientação e possível projeção pura. Uma matriz de objeto compartilhada ainda pode ganhar. Matrizes separadas, compactadas, em outros estágios ou fora do prefixo podem escapar.
- **Profundidade.** São elegíveis imagens D16, D24S8, D32F e D32S8 de uma amostra, nível zero, uma camada por vista, com cópia permitida. Imagens protegidas, sparse, escaladas pelo backend e diversas formas de alias são excluídas. A captura exige viewport de origem zero e faixa de profundidade 0 a 1. Há 45 regiões de 9×9 e 45 centros de stencil, quando presente. A contagem de rótulos de stencil não identifica automaticamente personagem ou interface.
- **Reprojeção.** td_compare exige mesma fase, quadros adjacentes, vista compatível, formato, orientação, convenção de Z, geração e ao menos dois shaders comuns. Aplica VP anterior vezes inversa da VP atual e mede a posição anterior menos a atual em pixels. td_check compara o Z previsto com o Z anterior interpolado em área local, com tolerância de 1% de Z mais 0,00001. Movimentos fora de [-4,4) por eixo, bordas e pontos sem profundidade útil ficam separados. Uma superfície plana pode passar mesmo com erro lateral. Trocas legítimas de imagem ou de resolução podem eliminar pares. Não há compensação de jitter confirmado nesta versão.
- **Cor e HUD.** vka_tdk_color.inc acompanha MRT e usa a ordem anterior para programar amostras de até seis passes de cor tardios. Há até 14 vistas por referência e 45 amostras por vista. Estatísticas RGBA, valores próximos de zero ou 0,5, blending e teste Z dão pistas. A sonda não exporta imagens nem separa fisicamente a UI. Comparar os quatro estados antes de fixar um ponto de inserção. Um passe mesclado sem Z também pode ser pós-processamento ou partícula.
- **Objetos.** Contagens de chaves repetidas, excesso e draws indiretos estimam ambiguidades. Faltam posições pós-VS, correspondência temporal por vértice e histórico de animação. Para um próximo ensaio, selecionar somente uma família de meshes estáveis, rejeitar mudanças de topologia, medir custo e confirmar o sinal num objeto em movimento com câmera fixa.

## Formato e leitura

TemporalArchive.java filtra os eventos tdk do log da execução. O ZIP contém session.json, logs.jsonl, metrics.json e trace.json. A sessão inclui identificação da build, aparelho, driver quando disponível, contagens, truncamento e SHA-256 do JSONL. O hash detecta divergência acidental e não autentica a origem. A exportação limita o volume a 32.000 eventos e 64 MiB. O tempo no trace é o intervalo da CPU no replay e não uma medição de GPU ou de apresentação. O arquivo contém matrizes derivadas por consenso. Não inclui frames completos, UBO bruto, saves, pack ou binários do jogo.

No computador, mantenha temporal_diagkit.py e analisar_temporal.py na mesma pasta. Execute com Python 3.9 ou mais recente.

    python3 temporal_diagkit.py TDK-….zip > relatorio.json

Também aceita os ZIPs e logs brutos das dev7, dev8, dev9, dev10 e dev11. O log bruto não tem a verificação do ZIP. Para reproduzir o ensaio sintético a partir do código, use JDK, Python, compilador C com UBSan e headers Vulkan.

    sh dm/host/tests/temporal/diagkit.sh

O relatório separa quatro fases. Confira truncated, malformed, missing_frames, duplicate_keys e frame_status antes de interpretar os dados. O esquema temporal 6 preserva o envelope DiagKit v1. A posição 0 nos vetores de contagem da sessão é reservada. O campo longest_run_with_depth_test inclui pares com pelo menos um ponto testável, inclusive se discordar. Compare agree, mismatch, edge, outside e undefined. Para jitter, o ajuste compara sinais e fases de Halton(2,3) com ciclos 8 ou 16 em uma vista contínua. Um erro de ajuste abaixo de 0,025 px é apenas uma pista. Outros padrões, projeção assimétrica e variação de câmera exigem testes próprios.

## Movimento de câmera desde a dev10

A dev10 encerra a etapa de busca por um buffer nativo. A coleta passa a testar um produtor próprio de movimento em Vulkan. Somente o DiagKit o ativa. A saída não altera a apresentação. O campo representa geometria rígida em repouso no mundo. Um personagem animado não recebe velocidade própria neste estágio.

1. tv_candidate lê os mesmos prefixos já disponíveis para a CPU. Exige uma única matriz elegível em cada um de dois shaders de vértice diferentes, com concordância a 1e-6. O trabalho GPU é provisório. A confirmação exige que os prefixos correspondam às cópias da GPU, que a matriz coincida com o consenso da captura completa em ambos os quadros e que existam pelo menos dois shaders comuns.
2. tv_record captura o primeiro Z no fim de uma sequência de gravações com múltiplos alvos de cor, quando o próximo passe compatível com a mesma vista não escreve Z. Essa é uma aproximação da geometria opaca inicial. Objetos e efeitos tardios podem estar ausentes. O teste exige D24S8, profundidade de clip de 0 a 1, Z invertido, resolução física e lógica compatíveis e no máximo 1920×1080. O primeiro quadro de uma vista grava o histórico. Mudanças de fase, identidade, dimensões ou lacunas reiniciam o histórico. Uma imagem maior do que a capacidade alocada na sessão é rejeitada.
3. O compute tdk_motion.comp usa a transformação VP anterior × inversa da VP atual e a profundidade de cada pixel. A saída RGBA16F contém XY em pixels anteriores menos atuais, B para confiança geométrica e A para a classificação. Os códigos 0 a 4 indicam profundidade indefinida, fora da área interpolável, borda, acordo e divergência. A confiança mede consistência geométrica. Superfícies que se movem paralelamente à tela podem passar no teste. O shader não aplica jitter.
4. A fila ordena as duas cópias integrais alternadas de profundidade e o campo temporário por barreiras. Somente a grade privada de cada quadro é consultada pela CPU após a conclusão. Em 1440×810 são 1.166.400 vetores calculados e 1.125 posições de controle, espaçadas em 32 pixels. Em 1440×810 o bloco reservado para o produtor é de 23.725.056 bytes. A criação do pipeline pode gerar um pico no primeiro uso. Os recursos são mantidos durante o processo.
5. camera_motion no relatório separa o novo teste de pair_gates, que continua inspecionando Z tardio com a janela local da dev9. Os dois testes podem divergir. Verifique status, gates, verified_pairs, depth_coverage, depth_agreement e max_cpu_gpu_error_px. A validação exige amostras com identificador correto e erro CPU/GPU de até 0,05 pixel nas projeções comparáveis. A comparação independente usa os valores FP32 antes de empacotar em FP16. Um gate ok não garante alta concordância de Z. Não há consumo desse campo pelo SGSR2 no jogo nesta build.

Para conferir o módulo incorporado use glslc e spirv-val da revisão do NDK usada para gerá-lo. O teste Vulkan executa o novo produtor e verifica também a ligação de sua saída ao Convert, Activate e Upscale em uma cena sintética.

    python3 dm/tools/tdk/motion_spv.py --check
    sh dm/host/tests/temporal/run.sh
    sh dm/host/tests/temporal/diagkit.sh

## Biblioteca e coleta em vários passes desde a dev9

O kit observa os módulos base da biblioteca carregada, inclusive os comprimidos. Nenhum arquivo de jogo precisa ser regravado para a coleta. A versão atual do kit não instrumenta o código do shader. Um módulo base pode diferir do código especializado pelo backend. A correlação no relatório permanece uma hipótese até que se confirmem variante, dados e comportamento no dispositivo.

- O evento module contém identificação de shader, estágio NVN, cadeia Vulkan da biblioteca, ABI, hash SHA-256 do SPIR-V descomprimido e resultados do percurso inverso. A amostragem permite até um módulo novo por estágio selecionado e quadro, com limites por execução de 28 VS, 28 FS e 8 CS. A seleção prioriza VS da vista em estudo, FS de draws pequenos sem teste de Z e CS com imagens graváveis. A leitura e a descompressão ocorrem no replay. A análise usa cópias próprias após a submissão bem-sucedida, podendo rodar imediatamente se o trabalho já terminou.
- dm/temporal/spirv_slice.h parte de escritas em Position, saídas de fragmento e OpImageWrite. Acompanha dependências SSA e faz a união conservadora de valores armazenados em variáveis locais. O limite é de 512 KiB, 65.536 IDs e 16 fontes por módulo. Cada uN registra conjunto, binding, contagem de loads, menor e maior início de leitura constante em bytes e número de acessos dinâmicos. Menos um indica ausência de deslocamento estático. Índices não resolvidos, aliases e chamadas limitam a cobertura. As contagens de imagens e consultas são globais. Divisões ou subtrações no percurso não identificam sozinhas um vetor de movimento.
- static_manifest cruza o hash lógico do VS e o binding do conjunto 0 com a observação da GPU. A coincidência com o menor deslocamento não prova que o shader consumiu 64 bytes de matriz. Um ramo não executado também pode aparecer. O analisador não exige o manifesto para abrir arquivos antigos.
- O pré-passe identifica a vista. Outros passes podem contribuir com uniformes quando a imagem, geração, camada, formato, origem e viewport continuam compatíveis. EQUAL só herda a convenção já conhecida. Cada fonte registra pass e submit. Repetições do mesmo VS não são votos independentes. A publicação espera o fechamento do quadro e a conclusão do último envio relevante. Um envio que falha invalida a amostra.
- Na dev10 as cópias esparsas de Z se alternam entre duas regiões do mesmo quadro, com barreiras antes e depois das transferências. A leitura pela CPU só ocorre após a última submissão e o fechamento da amostra. O contador planes registra o total de cópias. Escritas exclusivas de stencil não avançam last_write. Um par com p anterior a last_write falha por stale_depth. Descontinuidade na identidade invalida o par. Verifique planes, zsubmit, discontinuity e scope. A sondagem amostra a vista observada e não garante detectar gravações por alias externo ou compute.
- first_px é o centro estimado do primeiro candidato do binding. unverified_center_tracks isola séries com um candidato por fonte e ao menos 16 quadros contínuos. provisional registra a hipótese líder sem consenso, inclusive em empates. Nenhuma dessas pistas entra na validação dos pares. jitter_applied permanece zero.

Para executar a auditoria offline de módulos locais, use um compilador C e spirv-val. O comando produz JSON no terminal e retorna falha se algum módulo for inválido ou não houver entradas. O teste de integração em Linux usa glslc, libssl-dev, libzstd-dev e os sanitizadores de C.

    python3 dm/tools/tdk/analyze.py pasta-com-spv
    sh dm/host/tests/temporal/modules.sh

## Observação seletiva de recursos na dev8

A comparação com o [Polar, branch android](https://github.com/eduaguiar122/Polar/tree/c4613d2e043ecb43ceb4b0db0de13403a192cd5b) motivou as mudanças a seguir. Não é necessário gerar uma captura NVNCAP para o protocolo Android.

- **Uniformes** — acquisition registra tentativas e falhas mesmo sem pose. Diferencia ausência, descritor não encontrado, buffer de zeros, faixa curta ou indeterminada, desalinhamento, overflow e orçamento. As tentativas podem se repetir. O evento ubo associa índice do draw, submissão, elemento e tamanho original e resolvido ao primeiro intervalo observado. mask identifica por bits os slots NVN de vértice com mesmo endereço e tamanho. Vários bits indicam ambiguidade. O contador rotated mostra outras vinculações divergentes da primeira durante o passe. region identifica uma faixa do buffer local apenas durante a sessão. O analisador agrupa por paridade do quadro de replay e origem da leitura. Nenhum desses sinais isolados identifica a geração de um pool.
- **Proveniência** — vka_tex_tdk_view em vka_tex.c verifica o VkImageView efetivamente escrito no descritor contra as vistas da imagem registrada. O evento edges em vka_tdk_graph.inc registra até 16 bindings por operação observada, com serial, geração, mip, camada, aspecto, formato físico e de leitura. Registros de close delimitam atualizações potenciais dos attachments. O analisador cria versões por subrecurso, separa leituras de escritas possíveis do mesmo dispatch e emite links apenas dentro do quadro observado. Não atravessa frames para presumir história. Uma mudança de interpretação UNORM/sRGB aparece em view_change.
- **Confiança** — links são hipóteses de dependência entre operações observadas. Podem faltar stores, transferências, aliases e mudanças de descritores com mesmo estado gráfico. producer_pass_shaders enumera fragment shaders vistos no passe. Não atribui uma escrita individual a cada shader. Os contadores unresolved, limited e dropped indicam perdas ou limites, inclusive mudanças além da quinta. Um dispatch com imagem gravável não comprova que ocorreu escrita.
- **Cobertura** — longest_consensus_frames, recorded_without_callback e longest_run_with_depth_test distinguem observação, conclusão e validação. A primeira contagem indica continuidade de quadros com consenso, mesmo quando há mudanças de vista. Examine pair_gates antes de afirmar continuidade da câmera. Uma grade depth_grid de 5 linhas por 9 colunas usa a para concordância de Z, m para divergência, e para borda, o para fora da janela, u para amostra indefinida e x para ponto sem projeção. Não equivale a um mapa de erro em pixels.
- **Ensaio de contêiner** — tdk_nvncap.py aceita um arquivo Android local já existente, verifica cabeçalhos, limites, presença de blocos e interface 101, calcula o hash do layout e salta os payloads. Não decodifica comandos, não garante compatibilidade de replay e não exporta o ambiente de execução. O arquivo original deve permanecer local. A versão seletiva não chama mtl_finish nem utiliza o caminho bloqueante de vka_capture.c.

    python3 tdk_nvncap.py captura-local.nvncap
    python3 peanuts/tests/test_tdk_polar.py

## Critérios antes de acionar SGSR2

1. Obter pelo menos oito pares consecutivos com consenso, ampla cobertura de Z, deslocamento plausível no giro e estabilidade em repouso. Investigar divergências por região e binding. Se a etapa falhar, verificar o produtor do uniforme, o perfil do passe e o intervalo consumido antes de ampliar o volume.
2. Medir correspondência visual independente em pontos texturizados com oclusões excluídas. As metas do documento são mediana inferior a 0,5 px e p95 inferior a 1 px. A comparação esparsa de Z desta versão não mede esses erros.
3. Confirmar jitter real e convenção de sinais. Se inexistente, testar geração na geometria apenas com o consumidor ativo e excluir sombras, UI e passes não relacionados. Validar movimento dos objetos e máscaras de desoclusão.
4. Identificar por dependências a cor da cena antes da composição da UI, testar reset em cortes, resolução dinâmica, exposição e preservação do HUD. Medir tempos de GPU, estabilidade, memória e temperatura no aparelho com o mesmo driver em A/B. Preservar o caminho atual quando faltarem entradas válidas.

## Referências de implementação

- DiagKit, formato de sessão e validação em https://github.com/eduaguiar122/DiagKit/tree/bootstrap/initial-architecture
- NASCAR Rumble, telemetria de apresentação em https://github.com/eduaguiar122/NASCAR-Rumble-UE5/blob/main/tools/framecheck.py
- SpartanPort, identificação de recursos em https://github.com/FelipePrado0/SpartanPort/blob/main/docs/upscaler.md e histórico de geometria em https://github.com/FelipePrado0/SpartanPort/blob/main/docs/motion_vectors.md
- Streamline, identidade de quadro e convenções de movimento em https://github.com/NVIDIA-RTX/Streamline/blob/main/docs/ProgrammingGuide.md
- Regras Vulkan de cópia em https://docs.vulkan.org/spec/latest/chapters/copies.html
- Fenyx, captura por adaptador em https://github.com/eduaguiar122/Fenyx-Android-Native/blob/nplus/fenyx-creator/docs/17-fxcap.md
- DQXI, evidência de vetores no perfil UE4 em https://github.com/eduaguiar122/N-Plus-Recomp-DQXI-SGSR2/blob/codex/vetores-sgsr2-2026-12/sgsr2/reports/2026-12-10/VETORES_RESULTADO.md

O contrato de eventos, testes, regras de identidade e validador são reutilizáveis. A integração desta build está no Peanuts. Cada port precisa identificar as próprias fontes e conectar seus eventos. Nenhum endereço, serial ou deslocamento de um jogo deve virar condição global.

## Comparações no mesmo quadro da dev11

A convenção de Y segue o viewport de vka_draw.c, incluindo a origem da janela e o swizzle 0x100. O evento pose registra flip_y. Uma mudança do sinal invalida o par. Em coordenadas raster, a CPU usa F × VP anterior × inversa da VP atual × F, com F diagonal (1, −1, 1, 1) quando flip_y vale 1. O compute aplica a reflexão na entrada e na saída. O cálculo também foi corrigido na sonda esparsa.

No campo denso, o maior Z de uma vizinhança 3×3 representa a superfície mais próxima em Z invertido. Se a diferença para o centro supera 4% do máximo mais 1e−5, o vetor vem dessa superfície e B fica zerado para impedir confiança indevida. O estado A descreve a superfície escolhida. Isso não detecta por si só animação, partículas ou transparência.

Os controles continuam usando o Z central a cada 32 pixels, inclusive nas silhuetas. Os registros motion têm dois conjuntos de contadores. Em camera_motion.paired, alt usa Y oposto e still testa o Z atual na mesma posição anterior sem reprojeção. Cada conjunto tem seu próprio denominador n de amostras comparáveis por ambas as hipóteses, excluindo bordas, ausências e saídas. win e loss contam acertos exclusivos do cálculo escolhido e do controle, respectivamente. both_ok conta acertos comuns. chosen_rate e control_rate incluem os acertos comuns. Taxas sem pontos em comum ficam nulas. flip_y agrega pares por sinal. dilated_samples conta posições de controle com dilatação. Versões antigas não têm controles.

Compare primeiro a rotação lenta. Uma vantagem consistente em relação aos dois controles justifica continuar com esse modelo de câmera. Empate em vista fixa é esperado. Se o controle estático vencer em movimento, confira a associação entre VP, passe e plano de Z antes de consumir o campo. Concordância de Z não mede erro de cor, detalhe temporal ou fidelidade dos vetores de objetos.

## Auditoria de coleta da dev12

A sessão de esquema 6 inclui evidência esparsa para reproduzir parte dos cálculos. O perfil permanece optativo. Nenhum recurso novo é consumido pela apresentação. Não há injeção de jitter nem instrumentação no pack.

### Evidência por par

Em 1440×810, os totais em motion abrangem 1.125 centros e cada par aceito leva mais cinco linhas witness de nove pontos. A primeira posição é (16,16), com passo 160 em cada eixo. Em 1920×1080 o limite é de 12 colunas por sete linhas. O custo adicional de staging do produtor é de 344.064 bytes por sessão. Os estados de borda e divergência são calculados sobre o centro. O vetor final pode vir da superfície vizinha. A distinção importa na validação de contornos.

Cada ponto ocupa 11 palavras hexadecimais de 32 bits, dígito mais significativo primeiro. A ordem é dx, dy e Z em FP32, etiqueta, índice do texel superior esquerdo na profundidade anterior, quatro profundidades D24 em ordem de linhas e duas palavras RGBA16F empacotadas (X e confiança nos meios menos significativos). Índice 0xffffffff sinaliza área fora do plano. Os bits 0–2, 3–5 e 6–8 da etiqueta guardam os estados escolhido, alternativo e parado. O bit 9 indica dilatação. O restante identifica o slot.

O leitor resolve a transformação entre as duas VP em precisão dupla, verifica a posição anterior e interpola os quatro valores em CPU nos pontos comparáveis. Ele separa pontos perto do limiar, verifica o sinal de confiança e compara os vetores empacotados com os centros fora de silhuetas. A conferência da dilatação não reconstitui a vizinhança inteira. Os controles alternativo e parado têm classificações, sem seus próprios quatro texels. O relatório camera_motion.witness_errors explica descartes. paired_by_frame permite verificar se uma vantagem se repete. Os esquemas 1 a 5 não contêm essa evidência.

### Câmera, cobertura e HUD

- Para cada vínculo de vértice, td_uniforms reserva um segundo prefixo de até 1.024 bytes para a primeira região distinta elegível no passe de origem. A mesma barreira e a mesma conclusão protegem ambas as cópias. O campo second informa same_vp, other_vp ou undecodable ao testar o deslocamento vencedor, equal ou different na ausência de VP reconhecida e none sem segundo prefixo. O controle não vota. Mudanças posteriores e regiões fora do prefixo continuam possíveis. Ambos os prefixos são zerados após o uso.
- As séries de projeção passam a separar elemento do descritor e transposição. Mais de uma projeção no prefixo ou mais de uma observação da mesma série no quadro impedem um ajuste daquele ponto. native_calls expõe chamadas explícitas de reconstrução observadas. A ausência delas não exclui jitter aplicado no shader.
- O evento hud cobre até 32 passes candidatos por quadro amostrado independentemente do recorte do grafo. Inclui primeiro e último draw candidato, número de outros draws posteriores ao primeiro candidato, identificador do primeiro shader e vista de cor do slot 0. Não há prova de que a interface esteja nesse slot. A classificação suffix só indica uma sequência final sem interrupção dentro do passe. hud_passes informa perdas e inconsistências. possible_hud_frame_pass_fs inclui todas as transições observadas pelo recorte do grafo, sem o antigo limite de 12 no relatório.
- O campo coverage_issues registra lacunas da sessão. Examine também graph.partial, quadros de origem, confiança, cobertura e distribuição dos pares. Uma janela completa ainda pode refletir a câmera errada. O aviso do Android mede produção e contagens. A validação independente ocorre ao executar o analisador.

### Reprodução para revisão

Na raiz, com compilador C, JDK, Python 3.9+, headers Vulkan, loader Vulkan, ICD, glslc e spirv-val disponíveis, execute os comandos abaixo. Configure VULKAN_INCLUDE se necessário e use a revisão do glslc do NDK 28.2.13676358 para a comparação byte a byte.

    python3 dm/tools/tdk/motion_spv.py --check
    sh dm/host/tests/temporal/modules.sh
    TD_TEST_ARCHIVE=1 sh dm/host/tests/temporal/run.sh
    python3 peanuts/tests/test_tdk_polar.py
    python3 peanuts/tests/test_ctl.py

O teste integrado usa linhas witness do compute real em uma sessão de teste com poses e contadores sintéticos. O fluxo passa pelo empacotador Java e pelo analisador Python. Há casos de linha ausente, repetida, valores alterados, troca de região de uniforme e marcação de sessão parcial. Para revisão em aparelho, medir tempo de GPU, estabilidade, sinal vertical, correspondência no cenário e cobertura do HUD. A revisão no host não autoriza habilitar o histórico temporal por padrão.
