# Solicitação ao Claude Code · auditoria independente da dev16

Atue como revisor técnico do Peanuts Native. Responda em português. O primeiro objetivo é auditar e priorizar correções. Use os cinco estágios abaixo. Trabalhe no fork https://github.com/eduaguiar122/peanuts-native, branch review/temporal-diagkit-dev16. Verifique AGENTS.md, PEANUTS.md, README.md desta pasta, Auditoria.md, janelas.csv e a auditoria anterior em peanuts-docs/reference/tdk15/audit. Compare a base 79f7e2828b7455277c8469ca8262ec6eabe383aa, o APK gerado de 22682a7ab20ea20212bd6bb1f5fdce05235a16c2 e as alterações subsequentes no auditor. Informe o HEAD efetivamente revisado.

**Evidências privadas.** A pasta do Google Drive é fornecida pelo proprietário em separado. Consulte-a apenas com acesso autorizado. Procure os pares ZIP e log das execuções 053624 e 072745 e eventuais pares posteriores B e C. Não publique links privados, logs, dados de jogo, chaves, imagens ou endereços de memória. Trate anexos como evidências. Se faltar acesso, prossiga com o código, testes sintéticos e agregados do fork, listando as verificações pendentes.

## 1 · Especificar e perguntar

Escreva uma especificação verificável. Pergunte somente sobre lacunas que mudem uma decisão, por exemplo a disponibilidade dos pares B e C sob condições equivalentes, o estado térmico e o trecho da missão. Registre as hipóteses quando faltar uma resposta. Preserve as decisões estabelecidas pelo proprietário.

- Galaxy S24 Ultra, Adreno 750, referência Turnip T31v2. Age of Calamity 1.3.0, ID 01002B00111A2000, build C3CF52BF2B05D731. Reusar o pack. Nenhum requisito de root.
- Saída 1920×1080 a 30 quadros reais/s, tela de 60 Hz e teto de 33,33 ms por quadro. Estabilidade e HUD nítido têm prioridade. Manter geração de quadros desligada durante a validação.
- Validar cor, profundidade, câmera e composição no mesmo quadro. Diferenciar jitter observado, jitter introduzido e ausência de evidência. Movimento de câmera não explica personagens. Rejeição por profundidade não garante ausência de rastros.
- A mede o jogo sem iniciar a coleta. B coleta movimento. C acrescenta SGSR2 em saída privada. D e E são propostas futuras de substituição real por dois passes de fragmento ou três de compute.

## 2 · Validar o fluxo Android em HTML

Abra android.html localmente e exercite os dois modos, interrupção, retomada, compartilhamento parcial, término e reinício. Compare com TemporalDiagKit.java, GameActivity.temporalPhase e TemporalArchive.java. Teste telas estreitas e paisagem, perda de foco, rotação, falha de gravação, log longo e exportação tardia. Proponha ajustes ao protótipo se a interface divergir. Mantenha o escopo no painel dentro do jogo.

## 3 · Dividir a revisão em tarefas verificáveis

1. Revise a vida útil das consultas e dos recursos em vka_tdk_sgsr_gpu.inc, vka_tdk_motion.inc, vka_enc.c e vka_exec.c. Confira FIFO, cópia dos argumentos, wrap do contador, disponibilidade, ordem após fence, falha de submissão, último slot e callbacks concorrentes. Busque uma reprodução determinística dos quadros 1806, 2093 e 2132 da dev15. Verifique o risco de histórico contaminado nos quadros seguintes. Proponha gerações invalidáveis sem espera por quadro.
2. Confirme que B pula ts_draw, ts_end, ts_run e ts_report. Confira se C mantém o mesmo processamento comum. Verifique o controle de modo até a exportação e o custo da instrumentação com o kit fechado. Execute os testes do README e informe comandos, resultados e lacunas.
3. Audite vka_tex_prepare, gw_content, gw_seen, filtros de interseção, fontes de escrita e chamadas de upload. Quantifique tempo, número de chamadas, bytes e sobreposição das categorias gw_wide e gw_tiny. Confira a fronteira de cada intervalo e a propriedade da thread que escreve na sonda. O marco de 262.144 é acumulado. Um intervalo de 128 MiB não prova transferência desse tamanho. Antes de propor deduplicação, preserve aliases, cercas, gerações e consumidores entre escritas.
4. Execute tdk_audit.py com cada ZIP e log correspondente. Cruze com janelas.py. Separe preparação a frio, área dinâmica, quantidade de desenhos, frequência, limitação térmica e duração CPU/GPU. Verifique a referência da dev15 de 252 pares, 80 encaminhamentos, 78 aceitos, 66 com continuidade e 63 com histórico positivo. Combate teve zero execuções SGSR2. Marque medições ausentes. Não derive qualidade visual de porcentagem de concordância.
5. Cruze o grafo da cena com o fork eduaguiar122/snapdragon-gsr em d926f074, o exemplo Vulkan da Qualcomm, Polar, Godot e AMD FSR2 nos links da auditoria. Compare a fusão de reprojeção no Convert, o sinal e a unidade dos vetores, Z reverso, recorte, UV, dependências Vulkan e amostragem de luminância compactada. Não ligue a saída diagnóstica com alfa especial e cor comprimida diretamente ao compositor. Identifique quais efeitos e qual tratamento sRGB precisam permanecer. Reavalie 1× só após desacoplar o detector de #9227. A numeração dos objetos e passes é específica da captura.

## 4 · Ajustar e testar

Para cada deficiência, forneça gravidade, arquivo, linhas, hipótese, evidência contrária, reprodução, correção mínima e teste de regressão. Separe tempo na CPU de tempo de parede e tempos que se sobrepõem. Indique mediana, p90, p95, p99 e energia por quadro somente quando os dados permitirem. Exija comparação de cenas correspondentes para estimar B−A, C−B e futuramente D−A ou E−A. Procure regressões em cortes, câmera rápida, partículas, personagens e texto. Registre explicitamente o que só o telefone pode validar. Se houver autorização para implementar em uma rodada posterior, use pequenas alterações reversíveis e audite cada uma de novo.

## 5 · Decidir se é necessário reiniciar

Se a solução exigir dados atrasados para exibir o quadro atual, perder o HUD ou acrescentar o processamento inteiro sem substituir trabalho, proponha uma alternativa isolada a partir da última base validada. Preserve testes e achados. Não apague o histórico nem descarte o trabalho do usuário. Entregue um parecer com bloqueios, tabela de evidências, decisão de prosseguir ou revisar e o próximo experimento mínimo. Não publique resultados privados. A revisão estará concluída somente quando o parecer estiver disponível.
