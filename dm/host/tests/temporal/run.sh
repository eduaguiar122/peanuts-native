#!/bin/sh
# Requires Vulkan development headers, a Vulkan ICD, glslc and spirv-val.
set -eu
cd "$(dirname "$0")"
src=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# The mode D controller (vka_sgsr2d_ctl.h) against the prototype's series: no Vulkan needed
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O2 -ffp-contract=off sgsr2d_ctl.c -lm -o "$work/sgsr2d_ctl"
"$work/sgsr2d_ctl"
for f in camera_motion.comp ../../../gfx/vk_android/gsr2/gsr2_convert.comp ../../../gfx/vk_android/gsr2/gsr2_activate.comp ../../../gfx/vk_android/gsr2/gsr2_upscale.comp; do
    out="$work/$(basename "$f").spv"
    glslc "$f" -o "$out"
    spirv-val --target-env vulkan1.0 "$out"
done
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 test.c -lm -l:libvulkan.so.1 -o "$work/test"
cd "$work"
TD_WITNESS=1 ./test > "$work/witness.log"
grep -v 'tdk: witness ' "$work/witness.log"
TD_USE_FIELD=1 ./test
if [ "${TD_TEST_ARCHIVE:-0}" = 1 ]; then
    TD_WITNESS_LOG="$work/witness.log" CC=cc sh "$src/diagkit.sh"
fi
