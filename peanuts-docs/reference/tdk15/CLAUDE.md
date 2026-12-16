# Revisão da dev15

Código Android e Vulkan em 060878e7. A revisão deve separar medições do aparelho, regressões sintéticas e hipóteses. As capturas privadas ficam fora do Git.

1. Em dm/gfx/vk_android/vka_tdk_sgsr.inc, siga ts_draw, ts_end e ts_gate. O escritor HDR 1440×810 é copiado após o render pass. Confira as vistas efetivamente amostradas, geração, camada, descarte, transferência, composição 1920×1080 e primeiro blend candidato. A identidade de uma vista não prova o conteúdo semântico do HUD. A verificação detalhada offline ocorre nos passos 6, 32 e 58.
2. Confira a vida útil do anel de seis planos e os dois fences em vka_tdk_motion.inc. Uma posição expirada não pode reutilizar cor ou Z. A cadeia precisa reiniciar após mudança de fase, lacuna ou troca de fonte. A área de movimento é consumida antes do próximo despacho. A confirmação das amostras esparsas é posterior ao cálculo privado.
3. Em vka_tdk_sgsr_gpu.inc e gsr2, verifique endereços em palavras, D24 reverso, UF11/11/10, vetores anterior menos atual em pixels, conversão para NDC, grade com marcador por posição, histórico alternado e timestamps. O ajuste inicial é m2 e jitter zero. O peso deve ser zero em reinícios e vetos. Os nove alvos RGBA16F somam cerca de 101 MiB e o anel com medições cerca de 27 MiB adicionais, antes de alinhamento e custos do driver. A aposentadoria das imagens depende da chegada ao último slot. Em coleta interrompida, os recursos podem permanecer até o encerramento.
4. Cruze o ZIP e o log com peanuts/scripts/tdk_audit.py. Procure unpaired, unverified_motion, graph_mismatch, inconsistent e validation. Investigue picos de delta_y e peak_y por fase. O tempo de SGSR2 é parte do orçamento de 33,33 ms. Não some novamente esse tempo aos intervalos já observados durante a captura.
5. Antes de testar apresentação ao vivo, resolver disponibilidade da matriz no quadro corrente, movimento de objetos, jitter e recomposição da interface. Não usar uma saída atrasada como substituta do quadro atual.

## Verificações reproduzíveis

Com glslc e spirv-val do NDK 28.2, cabeçalhos e ICD Vulkan, JDK e Python disponíveis, execute na raiz do código.

```sh
python3 dm/tools/tdk/sgsr_spv.py --check
python3 dm/tools/tdk/motion_spv.py --check
sh dm/host/tests/temporal/modules.sh
TD_TEST_ARCHIVE=1 sh dm/host/tests/temporal/run.sh
python3 peanuts/tests/test_tdk_audit.py
python3 peanuts/tests/test_tdk_polar.py
python3 peanuts/tests/test_ctl.py
```

Na validação com SwiftShader, quatro quadros a 1920×1080 tiveram 0, 114, 0 e 0 de 144 pontos com histórico. O terceiro recebeu confiança nula e o quarto reiniciou. A verificação de movimento teve 3.320 comparações sintéticas. Os dois shaders sem a definição TDK_SGSR recompilaram para os mesmos bytes da revisão anterior com o mesmo compilador. O Android ainda precisa de validação física.
