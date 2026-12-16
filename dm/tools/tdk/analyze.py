#!/usr/bin/env python3
"""Inspect validated local SPIR-V in a bounded, read-only subprocess."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


def analyze(folder, target):
    tool = Path(__file__).resolve().parent
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/"inspect"
        subprocess.run(["cc","-std=c11","-O2",str(tool/"inspect.c"),"-o",str(exe)],check=True)
        for spv in sorted(folder.rglob("*.spv")):
            row = {"path":spv.relative_to(folder).as_posix(), "status":"unverified"}
            rows.append(row)
            if not 20 <= spv.stat().st_size <= 524288:
                row["status"] = "size"
                continue
            data = spv.read_bytes()
            row["sha256"] = hashlib.sha256(data).hexdigest()
            work = Path(tmp)/"input.spv"
            work.write_bytes(data)
            try:
                val = subprocess.run(["spirv-val","--target-env",target,str(work)],
                                     capture_output=True,timeout=10)
                if val.returncode:
                    row["status"] = "invalid"
                    continue
                scan = subprocess.run([str(exe),str(work)],capture_output=True,timeout=5)
                if scan.returncode:
                    row["status"] = "unsupported"
                    continue
                row.update(status="inspected", facts=json.loads(scan.stdout))
            except subprocess.TimeoutExpired:
                row["status"] = "timeout"
    return {"schema":1,"target":target,"rules_sha256":hashlib.sha256(
        (tool.parent.parent/"temporal/spirv_slice.h").read_bytes()).hexdigest(),
        "validator":subprocess.check_output(["spirv-val","--version"],text=True).splitlines()[0],
        "modules":rows}


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder",type=Path)
    cli.add_argument("--target",default="vulkan1.3")
    args=cli.parse_args()
    result=analyze(args.folder,args.target)
    print(json.dumps(result,sort_keys=True,indent=2))
    if not result["modules"] or any(x["status"]!="inspected" for x in result["modules"]):
        raise SystemExit(1)
