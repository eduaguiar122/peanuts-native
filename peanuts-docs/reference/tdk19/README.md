# SGSR2 · auditoria de viabilidade da substituição real (modo D)

[Notas dev18](../tdk18/README.md) · [Parecer dev17](../tdk17/README.md)

**Base.** Esta auditoria usa só as capturas existentes: dev16 C, as quatro capturas da dev17 e as capturas B e C da dev18. Nenhuma coleta nova foi feita. O documento traz apenas agregados. Logs, ZIPs, matrizes e endereços ficam fora do repositório.

## Em uma linha

**Dá para implementar o SGSR2 como substituto real, e nenhuma coleta B/C adicional é necessária.** O custo já foi medido diretamente por timestamps de GPU, com os mesmos valores na dev16 e na dev18, então o par C−B não muda a decisão e deixa de ser bloqueio. Mesmo assim, o modo C não pode simplesmente ir para a tela. Ele roda depois do quadro, porque a câmera só é confirmada depois da cerca, e grava uma saída diagnóstica. O que falta é engenharia, com escopo conhecido (seção 3).

## 1 · O que já está medido

| Item | Resultado | Base |
|:--|:--|:--|
| Cor de entrada | HDR B10G11R11 1440×810, um draw, encontrada em todo quadro de exploração | dev18 C: 129 execuções `ok`, nenhuma rejeição por `validation` ou `history` |
| Passe leitor | Logo depois da cor, um draw de tela cheia que lê **uma única textura** e grava RGBA8 1920×1080. Depois vêm a composição e o HUD | `ts_end`: gates `reader`, `composite` e `hud` aceitos nas 129 |
| Profundidade | D24S8 em Z reverso, prepass 1440×810, perfil por consenso | 64/64 por fase em 21 das 24 fases dev17/dev18. As três exceções vieram do F15, já corrigido (seção 5) |
| Câmera | Matriz de vista-projeção achada e verificada depois da cerca | dev18 B: 248/252 pares de movimento verificados |
| Câmera **na hora da gravação** | Não confiável. O buffer ainda tem escrita da GPU pendente quando a CPU grava o quadro | Poses não confirmadas cedo: dev18 B 12/254, dev18 C **219/256**, dev17 entre 0/252 e 113/256 por captura. Em todas, os UBOs estavam pendentes de GPU |
| Jitter | Nenhum. O jogo não desloca a projeção | `jitter_applied=0` em todas as poses |
| Custo do SGSR2 (3 passes compute, saída 1920×1080) | p50 5,36 ms, p95 6,10 ms. Por passe: convert 1,06, activate 1,53, upscale 2,80 ms | dev18 C, 129 execuções com tempo, teto de 366 MHz. A dev16 C deu 5,42 ms nas mesmas condições |
| Jogo sozinho por teto de clock | GPU p50 de 18–21 ms com teto de 422–834 MHz. Com teto de 366 MHz, 31,8 ms | `janelas.py`, janelas sem kit da dev18 |

## 2 · Por que o modo C não vai direto para a tela

1. **Ordem no tempo.** `tv_pump` só despacha o SGSR2 depois que os dois quadros do par terminaram na GPU (`td_ready`), então a saída chega um ou mais quadros depois. Isso acontece porque a câmera é decodificada na CPU a partir do buffer lido após a cerca. Na gravação, esse buffer ainda pode ter escrita pendente da GPU, e quanto maior a carga, maior a pendência: 219 de 256 quadros na C da dev18, a 366 MHz. Esperar a cerca a cada quadro, ou exibir com atraso, viola a especificação.
2. **Saída diagnóstica.** RGBA16F com alfa de diagnóstico e cor limitada por um tonemap simples (parecer dev17, 3.5). O compositor não pode receber isso.
3. **Cópias.** Cor e profundidade passam por buffers (`vkCmdCopyImageToBuffer`). Isso serve à auditoria, mas é custo extra quando a saída precisa ser exibida.

Esses três pontos têm solução sem dados novos do aparelho:

- **Câmera na GPU, no mesmo quadro.** Um despacho de uma única invocação lê a matriz direto do UBO do jogo, no binding, offset e orientação que a decodificação pós-cerca já descobriu, e reproduz `vt_decode` e `vt_reproject`. O Adreno 750 não tem float64, e a translação da matriz chega à ordem de 10⁵. Por isso a inversão não pode ser a de Gauss-Jordan da matriz inteira, como na CPU. Ela precisa separar rotação e translação, e a perda fica na ordem do ulp da posição do mundo. Se a decodificação falhar na GPU, o quadro reinicia o histórico e sai só com a escala espacial, sem espera.
- **Saída para o leitor, não para o compositor.** O SGSR2 grava HDR linear 1920×1080, invertendo o tonemap como o upstream faz em `sgsr2_upscale.comp`. O passe leitor passa a amostrar essa imagem no lugar da de 1440×810: troca-se só a textura que ele lê, e `ts_draw` já identifica esse descritor. O leitor continua aplicando o tonemap e a gradação do jogo, e a composição sRGB e o HUD nativo continuam depois dele.
- **Amostragem direta.** O convert lê a cor e a profundidade direto das imagens do jogo, despachado no fim do passe produtor. Nesse ponto o comando já está fora de passe de renderização, e é onde o modo C hoje faz a cópia.

Dois itens já conhecidos também entram: F12 (Activate comparando com o Z reprojetado, parecer dev17, 3.5) e L1 (área ativa variável no combate: tamanho de renderização por quadro em vez do gate `viewport`).

## 3 · O que esperar

- **Custo.** O SGSR2 acrescenta trabalho. A escala que ele substitui é só a amostragem bilinear dentro de um passe que continua existindo. Com teto de 422 MHz ou mais, há folga: 18–21 ms do jogo mais ~4–5 ms, abaixo de 33,33. Com teto de 366 MHz, o jogo sozinho já roda a 31,8 ms p50, e o modo D vai ficar abaixo de 30 fps nesse estado. Redução prevista: convert empacotado (R32UI YCoCg, −9,3 MB por quadro) e leitura direta sem cópias. Se não bastar, a entrada de 1280×720 compensa parte do custo, ao preço de nitidez. Com os dados atuais, isso só se decide medindo.
- **Qualidade.** Sem jitter, o ganho temporal vem só do movimento da câmera. Com a câmera parada, o resultado converge para o espacial. O ganho esperado está em estabilidade e antisserrilhado, não em detalhe extra. Introduzir jitter exige deslocar a projeção do jogo e fica para uma etapa posterior, em separado.
- **Entrada pós-processada.** A cor que entra já tem os efeitos do jogo antes do tonemap. Personagens não têm vetor próprio. Os dois casos dependem do recorte por cor e profundidade contra rastros. Isso só se avalia olhando a tela.

## 4 · Plano D

| Etapa | Conteúdo | Verificação sem telefone |
|:--|:--|:--|
| D1 | Câmera na GPU: despacho de 1 invocação que decodifica a matriz do UBO e calcula a reprojeção em float32, separando rotação e translação | Lavapipe: comparar com `vt_reproject` (double) em câmeras sintéticas com translação de 10⁵, erro em pixels |
| D2 | SGSR2 no próprio quadro, no fim do passe produtor, lendo imagens diretamente. Saída HDR 1920×1080, histórico próprio e troca da textura do leitor. Qualquer gate falho mantém a escala original do jogo naquele quadro | `run.sh` com cena sintética: o leitor recebe a saída do mesmo quadro, e a saída sem histórico é igual à escala espacial |
| D3 | F12 (Z reprojetado) e L1 (área ativa variável) | Casos de translação e DRS em `run.sh` |
| D4 | Chave `DM_VK_*` própria, desligada por padrão e ativa só com 810p → 1080p. Contadores de tempo por quadro no log | Testes de modo e de ausência de custo com a chave desligada |
| D5 | **Um** teste no aparelho: jogar com D ligado e desligado no mesmo trecho e olhar a imagem. O log traz fps e tempo de GPU por quadro. Sem o kit de quatro fases | Só o telefone |

A cadeia de shaders do jogo (`dmsh_*`, `vk_android_*`) não é tocada. Os shaders do SGSR2 ficam em `dm/gfx/vk_android/gsr2/` (BSD-3-Clause), fora dessa cadeia.

## 5 · Coletas do kit

As coletas de quatro fases B/C param aqui. Elas já responderam o que podiam: entradas, custo e gates. Daqui em diante, um par B/C só muda alguma decisão se a câmera na GPU (D1) divergir da decodificação pós-cerca.

O aviso das fases 3 e 4 da B na dev18 foi o F15 de novo, agora na fase 3. Dois quadros ficaram `profile_changed`, o perfil alternou entre dois shaders de vértice e a fase fechou com 62 poses. A espera esgotou as tentativas, por isso a fase 4 começou cerca de 31 s depois, e não 10 s. A fase 4 em si saiu completa, com 64 poses. A correção está em `569e257f`: o perfil aceita o quadro em que o shader dele aparece nos primeiros 16 draws de profundidade. O `diagkit_mock.c` cobre o caso: o teste falha antes da correção e passa depois. Ela fica na branch para o kit continuar correto, mas nenhuma nova coleta depende dela.
