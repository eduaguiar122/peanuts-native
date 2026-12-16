#!/bin/sh
# glslc, spirv-val, libssl-dev, libzstd-dev, gcc, Python 3, JDK
set -eu
cd "$(dirname "$0")/../../../.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export PYTHONDONTWRITEBYTECODE=1
unset DM_VK_SPV_OVERRIDE
inc=dm/gfx/vk_android
test=dm/host/tests/temporal
cat > "$t/camera.vert" <<'EOF'
#version 450
layout(location=0) in vec4 point;
layout(set=0,binding=4) uniform Camera {vec4 pad; mat4 vp;} u;
void main(){gl_Position=u.vp*point;}
EOF
cat > "$t/dynamic.vert" <<'EOF'
#version 450
layout(location=0) in vec4 point;
layout(set=0,binding=1) uniform Camera {mat4 vp[2];} u;
void main(){gl_Position=u.vp[gl_VertexIndex&1]*point;}
EOF
cat > "$t/constant.vert" <<'EOF'
#version 450
void main(){gl_Position=vec4(1.0);}
EOF
cat > "$t/velocity.frag" <<'EOF'
#version 450
layout(location=0) in vec4 p;
layout(location=1) in vec4 q;
layout(location=0) out vec2 v;
void main(){v=q.xy/q.w-p.xy/p.w;}
EOF
for f in "$t"/*.vert "$t"/*.frag; do glslc "$f" -o "$f.spv"; done
python3 dm/tools/tdk/analyze.py "$t" > "$t/result.json"
python3 dm/tools/tdk/analyze.py "$t" | cmp - "$t/result.json"
cc -std=gnu11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie \
   -I "$inc" "$test/modules.c" "$inc/vka_shlib.c" -lcrypto -lzstd -o "$t/modules"
"$t/modules" "$t/camera.vert.spv" > "$t/module.log"
cat "$t/module.log"
PYTHONPATH=peanuts/scripts python3 - "$t" <<'PY'
import json,sys
from pathlib import Path
from temporal_diagkit import load, static_manifest
t=Path(sys.argv[1])
rs={r["path"].split(".")[0]:r for r in json.loads((t/"result.json").read_text())["modules"]}
assert rs["constant"]["facts"]["sources"]==[]
assert rs["dynamic"]["facts"]["sources"][0]["dynamic"]==1
assert rs["velocity"]["facts"]["div"]==2 and rs["velocity"]["facts"]["sub"]==1
assert rs["camera"]["facts"]["sources"][0]["min_offset"]==16
rows=load(t/"module.log")[1]
rows.append(("ubo",dict(vs="000000000000000b",bind="4",gpu="done",first_offset="16")))
m=static_manifest(rows)["modules"][0]
assert m["sha256"]==rs["camera"]["sha256"]
assert m["uniforms"][0]["min_load_equals_candidate"]
print("Static, dynamic, constant, arithmetic, zstd, failure, digest and correlation checks OK")
PY
mkdir "$t/bad"
head -c 24 "$t/camera.vert.spv" > "$t/bad/truncated.spv"
printf 'X' > "$t/bad/small.spv"
if python3 dm/tools/tdk/analyze.py "$t/bad" > "$t/bad.json"; then exit 1; fi
python3 - "$t/bad.json" <<'PY'
import json,sys
assert [m["status"] for m in json.load(open(sys.argv[1]))["modules"]]==["size","invalid"]
PY
