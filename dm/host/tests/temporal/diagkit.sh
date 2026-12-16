#!/bin/sh
# C compiler with UBSan, Vulkan headers, JDK and Python 3.9+. No Android device required.
set -eu
cd "$(dirname "$0")/../../../.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
inc=dm/gfx/vk_android
test=dm/host/tests/temporal
java=android/app/src/main/java/dev/nxnative/android
set --
if [ -n "${VULKAN_INCLUDE:-}" ]; then set -- -idirafter "$VULKAN_INCLUDE"; fi
"${CC:-cc}" -std=gnu11 -O1 -Wall -Wno-unused-function -Werror -fsanitize=undefined \
    -fno-sanitize-recover=all -I "$inc" "$@" "$test/diagkit_mock.c" -lm -pthread -o "$t/mock"
"$t/mock" > "$t/replay.log"
"$t/mock" negative > "$t/negative.log"
"${CC:-cc}" -std=gnu11 -O1 -Wall -Wno-unused-function -Werror -fsanitize=undefined \
    -fno-sanitize-recover=all -DTD_TEST_MOTION -I "$inc" "$@" "$test/diagkit_mock.c" -lm -pthread -o "$t/deferred"
"$t/deferred" > "$t/deferred.log"
"$t/deferred" negative > "$t/failed.log"
cat > "$t/TestArchive.java" <<'JAVA'
package dev.nxnative.android;
import java.io.File;
import java.util.LinkedHashMap;
class TestArchive {
    public static void main(String[] args) throws Exception {
        if(args[0].endsWith("deferred.log") &&
            (!TemporalArchive.settled(new File(args[0]),3) || TemporalArchive.settled(new File(args[0]),4)))
            throw new AssertionError("complete vs incomplete phase");
        System.out.println(TemporalArchive.write(new File(args[0]),new File(args[1]),new LinkedHashMap<>()));
    }
}
JAVA
if [ -n "${TD_WITNESS_LOG:-}" ]; then
    grep 'tdk: witness ' "$TD_WITNESS_LOG" | head -5 >> "$t/replay.log"
fi
# Intact records whose camera never reaches consensus in phase 1 (a portrait
# shadow pass chosen as the scene): a coverage gap, not a damaged archive.
sed '/tdk: pose .* phase=1 /s/ consensus=1 / consensus=0 /' "$t/replay.log" > "$t/noconsensus.log"
javac -d "$t" "$java/TemporalArchive.java" "$t/TestArchive.java"
java -cp "$t" dev.nxnative.android.TestArchive "$t/replay.log" "$t/testkit.zip"
java -cp "$t" dev.nxnative.android.TestArchive "$t/noconsensus.log" "$t/noconsensus.zip"
java -cp "$t" dev.nxnative.android.TestArchive "$t/deferred.log" "$t/deferred.zip"
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=peanuts/scripts python3 - "$t" <<'PY'
import sys,zipfile,os
from pathlib import Path
from temporal_diagkit import analyze, analyze_phase,load
from tdk_audit import audit
s=Path(sys.argv[1])
gap=audit(s/"noconsensus.zip",s/"noconsensus.log","1920x1080")
assert {i:p["consensus_poses"] for i,p in gap["phases"].items()}=={1:0,2:64,3:64,4:63}
assert "consensus_1" in gap["coverage_issues"] and "consensus_2" not in gap["coverage_issues"]
deferred=analyze(s/"deferred.zip")["phases"]
assert deferred==analyze(s/"deferred.log")["phases"]
assert [r["camera_motion"]["verified_pairs"] for r in deferred.values()]==[63,63,62,61]
assert all(not r["camera_motion"]["witness_errors"] for r in deferred.values())
assert all(r["camera_motion"]["status"]["deferred"] for r in deferred.values())
assert analyze(s/"failed.log")["phases"][4]["recorded_without_callback"]==1
events=[(k,r) for k,r in load(s/"deferred.zip")[1] if r["phase"]=="4"]
# Slots above 127 must be independently attested even when the CPU had no VP.
pose=next(r for k,r in events if k=="pose" and r["early_ok"]=="0" and int(r["sample_slot"])>200)
pose["sample_slot"]="0"
assert analyze_phase(events)["camera_motion"]["verified_pairs"]<61
changed=next(r for k,r in events if k=="motion" and r["gate"]=="ok")
changed["gpu_common"]="1"
assert analyze_phase(events)["camera_motion"]["gates"]["incomplete"]>=2
negative=analyze(s/"negative.log")["phases"]
assert negative[1]["poses"]==0 and negative[1]["scope"]["provisional"]==64
assert negative[1]["unverified_center_tracks"] and not negative[1]["jitter_from_vp"]
assert negative[2]["pair_gates"]["view"]>=2
assert negative[3]["pair_gates"]["stale_depth"]==2
assert negative[4]["recorded_without_callback"]==1
assert negative[4]["depth_spans"]["gates"]["ok"]==1
assert negative[4]["depth_spans"]["samples"]["appeared"]==1
assert negative[3]["depth_spans"]["gates"]["stale"]==1
p=analyze(s/"testkit.zip")['phases']
assert p==analyze(s/"replay.log")['phases']
print([ (v['poses'],v['pair_gates'],v['longest_run_with_depth_test']) for v in p.values()])
assert sum(x['pair_gates']['ok'] for x in p.values())==249
assert p[1]['longest_run_with_depth_test']==63
assert p[1]['graph']['stats']['view_change']==30
assert p[1]['longest_consensus_frames']==64
assert [int(r["step"]) for k,r in load(s/"testkit.zip")[1] if k=="frame" and r["graph"]=="1"]==[6,32,58]*4
assert sum(x["second_same_vp"] for x in p[1]["bindings"].values())==64
assert sum(x["second_other_vp"] for x in p[2]["bindings"].values())==64
assert p[1]['scope']==dict(discontinuity=0, late_depth=64, stale_depth=0, provisional=0, multiple_vs=64)
assert p[1]['recorded_without_callback']==0
assert p[1]["depth_spans"]["gates"]["single"]==64
assert any(k=="color" and r["rgb"]=="80"*135 for k,r in load(s/"testkit.zip")[1])
assert p[1]["hud_passes"]["hits"]==64 and p[1]["hud_passes"]["incomplete_frames"]==[]
assert analyze(s/"testkit.zip")["session"]["metadata"]["capture_status"]=="partial"
assert len(p[1]['depth_grid'])==63
assert len(p[1]['unverified_center_tracks'])==2
assert all(row['even_gpu_pending']==row['odd_equal']==32 for row in p[1]['bindings'].values())
rows=[(k,r) for k,r in load(s/"testkit.zip")[1] if r["phase"]=="1"]
# Atomicity: a single motion pair needs two CPU confirmations and an
# independent post-submit camera consensus. Its own Z precedes the late probe.
subset=[(k,r.copy()) for k,r in rows if r["f"] in ("2","3")]
for k,r in subset:
    if k=="pose":
        r.update(early_ok="1",motion_status="computed",motion_pass="3")
    elif k=="motion":
        r.update(gate="ok",pixels="1166400",samples="1125",checked="1125",agree="1125",**{"pass":"3"})
# Exercise the legacy counter path without schema 6 evidence.
witnesses=[(k,r) for k,r in subset if k=="witness"]
subset=[(k,r) for k,r in subset if k!="witness"]
sample=next(r for k,r in subset if k=="motion")
assert analyze_phase(subset)["camera_motion"]["gates"]["witness_invalid"]==1
if os.environ.get("TD_WITNESS_LOG"):
    assert len(witnesses)==5
    sample.update(rows="5",agree="1124",undefined="1",checked="1124",dilated="1")
    for k,r in subset:
        if k=="pose":
            r["vp"]=("1,0,0,0.027777778,0,1,0,-0.014814815,0,0,1,0,0,0,0,1" if r["f"]=="2"
                     else "1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1")
    def accepted(points):
        return analyze_phase(subset+points)["camera_motion"]
    assert accepted(witnesses)["witnesses"][3]["agree"]==44
    assert not accepted(witnesses[:-1])["verified_pairs"]
    assert not accepted(witnesses+[witnesses[0]])["verified_pairs"]
    saved=witnesses[1][1]["data"]
    for offset in (0,32,40,72,80):
        witnesses[1][1]["data"]=saved[:offset]+"ffffffff"+saved[offset+8:]
        assert not accepted(witnesses)["verified_pairs"]
    witnesses[1][1]["data"]=saved
    sample.update(agree="1125",undefined="0",checked="1125",dilated="0")
del sample["rows"]
assert analyze_phase(subset)["camera_motion"]["verified_pairs"]==1
sample=next(r for k,r in subset if k=="motion")
sample.update(agree="1123",mismatch="2",alt_n="10",alt_win="5",alt_loss="1",alt_both_ok="3",dilated="4")
c=analyze_phase(subset)["camera_motion"]
assert c["paired"]["alt"]["chosen_rate"]==.8 and c["paired"]["alt"]["control_rate"]==.4
assert c["paired"]["still"]["chosen_rate"] is None and c["dilated_samples"]==4
for key,value in [("alt_loss","4"),("alt_win","-1"),("still_n","3"),("flip_y","0"),("dilated","1126")]:
    old=sample[key]
    sample[key]=value
    assert analyze_phase(subset)["camera_motion"]["gates"]["inconsistent"]==1
    sample[key]=old
sample.update(agree="1124",mismatch="0",alt_n="0",alt_win="0",alt_loss="0",alt_both_ok="0")
assert analyze_phase(subset)["camera_motion"]["gates"]["inconsistent"]==1
sample.update(agree="1125")
next(r for k,r in subset if k=="pose")["early_ok"]="0"
assert analyze_phase(subset)["camera_motion"]["gates"]["incomplete"]==1
dupe=next(event for event in rows if event[0]=='pose' and event[1]["f"]=="15")
assert analyze_phase(rows+[dupe])["pair_gates"]["incomplete"]==2
with zipfile.ZipFile(s/"testkit.zip") as src, zipfile.ZipFile(s/"tampered.zip","w") as out:
    for n in src.namelist(): out.writestr(n,src.read(n)+(b' ' if n=='logs.jsonl' else b''))
try:analyze(s/"tampered.zip")
except ValueError as e: assert "SHA-256" in str(e)
else: raise RuntimeError("tamper")
print("Duplicate, missing pair and tamper tests OK")
PY
