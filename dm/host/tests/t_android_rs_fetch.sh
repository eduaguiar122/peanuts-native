#!/bin/sh
# Run with glslc and spirv-val (NDK shader-tools) on PATH. Uses synthetic shaders only.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/test.c" <<'C'
#include <stdio.h>
#include "vka_rs_fetch.h"
int main(void) {
    static uint32_t w[65536];
    size_t nw = fread(w, 4, 65536, stdin), n = 0;
    vkrs_fb fb = {0};
    vkrs_spv_scan(w, nw, 256, &fb);
    uint32_t *o = vkrs_rewrite(w, nw, 256, &fb, &n);
    if (!o) return 1;
    if (fb.n != 3 || n <= nw || w[3] >= o[3]) return 2;
    fwrite(o, 4, n, stdout);
    free(o);
    return 0;
}
C
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -I../../gfx/vk_android "$tmp/test.c" -o "$tmp/patch"
cd "$tmp"
cat > test.frag <<'GLSL'
#version 450
layout(set=0,binding=256,std140) uniform Support { vec4 a[8]; vec4 b,c,d,e; float scale[73]; } u;
layout(set=0,binding=257) uniform sampler2D colorInput;
layout(set=0,binding=259) uniform sampler2DArray layers;
layout(set=0,binding=263) uniform usampler2D tableInput;
layout(location=0) out vec4 dst;
void main() {
    ivec2 q = ivec2(gl_FragCoord.xy / u.scale[0]);
    ivec2 p = ivec2(vec2(q) * u.scale[1]);
    dst = vec4(texelFetch(colorInput,p,0).x, texelFetch(layers,ivec3(q,2),0).yz,
               float(texelFetch(tableInput,ivec2(11,0),0).r));
#ifdef QUERY
    dst.x += float(textureSize(layers,0).x);
#endif
}
GLSL
for opt in -O0 -O; do
    glslc "$opt" test.frag -o base.spv
    ./patch < base.spv > patched.spv
    spirv-val --target-env vulkan1.0 patched.spv
    glslc "$opt" -DQUERY test.frag -o query.spv
    rc=0
    ./patch < query.spv > rejected.spv || rc=$?
    test "$rc" -eq 1 && test ! -s rejected.spv || exit 1
done
echo 't_android_rs_fetch: ok'
