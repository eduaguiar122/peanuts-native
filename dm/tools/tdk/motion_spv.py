"""Regenerate the embedded Vulkan diagnostic, independently of guest translation."""
import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[2] / "gfx/vk_android"
with tempfile.TemporaryDirectory() as d:
    out = pathlib.Path(d) / "motion.spv"
    subprocess.run(["glslc", "-O", str(root/"tdk_motion.comp"), "-o", str(out)], check=True)
    subprocess.run(["spirv-val", "--target-env", "vulkan1.0", str(out)], check=True)
    words = ["0x%08x" % x for x, in struct.iter_unpack("<I", out.read_bytes())]
text = "// Generated from tdk_motion.comp by dm/tools/tdk/motion_spv.py\n"
text += "static const uint32_t tdk_motion_spv[] = {\n"
text += "".join("    "+",".join(words[i:i+8])+",\n" for i in range(0,len(words),8))+"};\n"
target = root/"tdk_motion_spv.h"
if "--check" in sys.argv:
    if target.read_text() != text:
        sys.exit("embedded module differs")
else:
    target.write_text(text)
