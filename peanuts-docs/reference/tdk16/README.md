# Temporal DiagKit dev16 · comparação no Android

[Auditoria dev14 e dev15](Auditoria.md) · [41 janelas](janelas.csv) · [Simulador do fluxo](android.html) · [Pedido de revisão](CLAUDE.md)

**Versão de teste.** A dev16 mede o custo de acrescentar a reconstrução e instrumenta a preparação de texturas. A tela mantém a composição habitual. A resolução dinâmica ainda limita o teste SGSR2. O código não instala mods, não muda o relógio do aparelho e não ativa a geração de quadros.

## Instalação e teste

APK arm64 de depuração, pacote `dev.nxnative.android.peanutsdev`, versão 0.2.1-dev16, código 200115, fonte do APK `22682a7ab20ea20212bd6bb1f5fdce05235a16c2`. A assinatura e os conteúdos em assets/pack e assets/profiles coincidem com a dev15. Instale como atualização da dev15. Preserve os dados e o pack existente. Se o Android indicar conflito de assinatura, interrompa a instalação e confira a versão instalada.

1. Em Age of Calamity 1.3.0, mantenha **810p → 1080p**, limite de 30 FPS, painel a 60 Hz e geração de quadros desligada. Use o mesmo driver, resfriamento e missão nos testes. A orientação de 1× da dev15 foi revista porque o detector pode perder o intermediário de 1080p.
2. **A** é o trecho inicial do log. Jogue pelo menos 15 segundos já dentro da missão, com o HUD visível, antes de acionar o kit. Para isolar o efeito da coleta, também é possível jogar o percurso todo com o kit fechado e guardar só o log.
3. No painel em jogo, abra **Temporal DiagKit → B · Movimento**. Aguarde os quatro avisos. Mantenha a câmera parada, gire lentamente nos dois eixos, movimente o personagem com a câmera fixa e entre em combate. Abra o kit depois do aviso final, escolha **Compartilhar ZIP** e guarde o log da mesma execução. Salve ambos em uma pasta B.
4. Encerre e reabra o jogo, espere a temperatura retornar a uma condição comparável e repita o percurso escolhendo **C · SGSR2**. Salve o par em uma pasta C. Sem acesso root ou Termux. Se só puder fazer uma execução, priorize C. Se o Android informar aquecimento excessivo, interrompa.
5. A câmera pode ser confirmada mesmo quando o jogo reduz a área ativa. Uma sessão parcial ainda contém evidências úteis. O status de exportação do app é preliminar. O auditor verifica também a continuidade.

Mantenha os ZIPs e logs privados. O protótipo HTML simula o menu, as quatro fases, a retomada e a exportação. Ele funciona localmente e não coleta dados.

## Mudanças e limites

- O lançador transmite fase e modo numa linha de controle. DM_VK_TDK de 1 a 4 preserva o caminho C. De 11 a 14 aciona B, sem cópia HDR do SGSR2, processamento dos três passes ou leitura da saída privada. A escolha permanece pela sessão. As grades diagnósticas esparsas, os UBOs e o movimento são comuns aos dois.
- O encoder recebe reset e timestamps na mesma fila dos despachos, com argumentos copiados. A consulta após conclusão exige disponibilidade, descarta deltas nulos ou ambíguos e rejeita somas maiores que um segundo. Cobertura e tempo são métricas distintas. Timed=0 significa indisponível. Confirmar no Adreno a ordem e o intervalo de submissão. O teste local usa um substituto do encoder, sem concorrência real.
- O kit registra por intervalo de replay as chamadas de reenvio após escrita GPU (gw_calls), dessas as de faixa de escrita ≥128 MiB (gw_wide) e as de textura com armazenamento ≤4 KiB (gw_tiny). As categorias podem se sobrepor. gw_bytes é a variação do contador de bytes de upload do backend no trecho instrumentado. gw_ns mede o tempo de parede de busca e processamento das escritas pendentes, incluindo eventuais reenvios. Nenhum desses campos comprova redundância ou mede diretamente o tráfego DRAM. O fechamento do intervalo pode incluir preparação da próxima submissão. A sonda não lê o conteúdo das texturas.
- O teste mantém os critérios de continuidade da auditoria. Não corrige DRS, jitter, movimento por objeto nem os 12 dependentes invalidados na dev15. O descarte de histórico acontece no auditor offline. Não há estimativa nova de ganho no S24 Ultra.

## Reproduzir

Na raiz da árvore ou do kit offline, use Python 3.9 ou superior. Substitua os nomes pelos dois arquivos da mesma execução.

```sh
python3 peanuts/scripts/tdk_audit.py captura.zip jogo.log > resultado.json
python3 peanuts-docs/reference/tdk16/janelas.py B.log C.log > comparacao.csv
python3 peanuts/tests/test_tdk16.py
```

O auditor confere SHA-256 interno, eventos pareados, modo, quatro fases, grade e registros de upload. Compare por fase e por área ativa. O CSV agrupa quadros de origem e mantém todas as janelas, inclusive inicialização e saída. Não atribua a diferença de FPS entre cenas ao SGSR2. Exclua janelas de frequência incompatível com o ensaio.

Na árvore completa, execute também `TD_TEST_ARCHIVE=1 sh dm/host/tests/temporal/run.sh` com Vulkan, ICD, compilador C, JDK, glslc e spirv-val disponíveis. O build Android requer o estágio de empacotamento do fork. Use as propriedades do projeto e uma chave local própria.

**Testes desta entrega.** SwiftShader confirmou quatro leituras de tempo sintéticas a 1080p e os controles de rejeição. O teste de escala, os 26 testes do controle e os dois testes do auditor passaram. Uma reexecução do log anterior com contadores simulados testou os dois modos do exportador Java e do auditor. Não é uma captura dev16 do aparelho. O resultado da auditoria da dev15 permaneceu idêntico. A interface HTML foi exercitada em quatro dimensões.
