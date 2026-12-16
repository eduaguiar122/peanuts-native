#!/usr/bin/env python3
"""Cross-check a schema 6 TDK archive with its launch log. Output aggregates only."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

from temporal_diagkit import analyze, load


def view(serial, generation, size, mip, layer, layers):
    if not int(serial) or not int(generation) or layers != "1":
        return None
    return serial, generation, size, mip, layer


def destination(desc):
    if "C0" not in desc:
        return None
    serial, gen, fmt, size, mip, layer, layers = desc["C0"].split("/")
    if desc["area"] != size:
        return None
    return view(serial, gen, size, mip, layer, layers), fmt


def candidate_chain(events, render, output):
    """Check a local observed C0 chain. Never infer a writer across frames.

    Start at the first blend candidate on the last candidate's view. Trace
    backwards through two single-input fragment operations. No pass numbers
    or game shader hashes are hardcoded. Unrecorded work remains possible.
    """
    passes = defaultdict(lambda: defaultdict(list))
    overlays = []
    positions = {}
    stores = []
    for index, (kind, row) in enumerate(events):
        if kind == "pass":
            positions[int(row["p"])] = index
        if kind == "edges":
            for i in range(int(row["count"])):
                b = row["b"+str(i)].split("/")
                if b[2]=="1":
                    stores.append((index,b[3]))
            if row["stage"]=="5" and (int(row["unresolved"]) or int(row["limited"])):
                stores.append((index,None))
        if kind in ("pass", "draw", "edges", "close"):
            passes[int(row["p"])][kind].append(row)
        if kind == "hud" and row["area"] == output:
            overlays.append(row)
    if not overlays:
        return "no_candidate"
    target = None
    for r in overlays:
        key = view(r["serial"], r["gen"], r["area"], r["mip"], r["layer"], r["layers"])
        if (not key or (target and key != target) or r["discard"] != "0" or
                r["start"] != r["first"] or int(r["other_after"])):
            return "ambiguous_candidate"
        target = key
    if not passes:
        return "no_graph"
    start = min(int(r["p"]) for r in overlays)
    for overlay in overlays:
        p = passes[int(overlay["p"])]
        if (len(p["pass"]) != 1 or len(p["close"]) != 1 or int(p["close"][0]["discard"]) & 1
                or (destination(p["pass"][0]) or (None,))[0] != target):
            return "missing_overlay_view"
    # Check the last observed attachment before each reader. Do not skip a
    # later discard, stale generation, or multi-layer write to the same image.
    def writer(before, key, fmt=None):
        if before not in positions or before > 128:
            return None
        for number in range(before-1,0,-1):
            if number not in positions or positions[number] >= positions[before]:
                return None
            p = passes[number]
            if len(p["pass"]) != 1 or len(p["close"]) != 1:
                return None
            desc = p["pass"][0]
            if not any(k.startswith("C") and v.split("/")[0] == key[0] for k,v in desc.items()):
                continue
            if any(positions[number] < i < positions[before] and serial in (None,key[0])
                   for i,serial in stores):
                return None
            dst = destination(desc)
            end = p["close"][0]
            if (not dst or dst[0] != key or (fmt and dst[1] != fmt) or
                    int(end["discard"]) & 1 or int(end["storage"])):
                return None
            return number, p
        return None

    fmt = None
    for size in (output, render):
        found = writer(start, target, fmt)
        if not found:
            return "missing_writer"
        start, p = found
        if len(p["draw"]) != 1 or len(p["edges"]) != 1:
            return "ambiguous_operation"
        draw, edge = p["draw"][0], p["edges"][0]
        if (any(int(draw[k]) for k in ("blend","test","write","indirect")) or
                edge["stage"] != "1" or edge["shader"] != draw["fs"] or
                edge["count"] != "1" or int(edge["unresolved"]) or int(edge["limited"])):
            return "ambiguous_input"
        _,_,rw,serial,gen,_,fmt,aspect,mip,levels,layer,layers,w,h = edge["b0"].split("/")
        source = view(serial,gen,w+"x"+h,mip,layer,layers)
        if (not source or source == target or source[2] != size or
                (rw,aspect,levels) != ("0","1","1")):
            return "ambiguous_view"
        target = source
    return "observed" if writer(start,target,fmt) else "missing_source"


def comparison(rows, key):
    counts = Counter()
    for pair in rows.values():
        c = pair[key]
        delta = c["win"] - c["loss"]
        counts["no_overlap" if not c["n"] else "win" if delta>0 else "loss" if delta<0 else "tie"] += 1
    return counts


def summarize(phase, events, output):
    m = phase["camera_motion"]
    probes = Counter()
    peak = 0.
    for sample in m["witnesses"].values():
        peak = max(peak,sample["max_error_px"])
        probes.update({k:v for k,v in sample.items() if k!="max_error_px"})
    by_frame = defaultdict(list)
    for kind,row in events:
        by_frame[int(row["f"])].append((kind,row))
    chains, overlays, pending, controls = Counter(),Counter(), Counter(), Counter()
    z_gap = []
    for frame in by_frame.values():
        poses = [r for k,r in frame if k=="pose"]
        if len(poses) != 1 or poses[0]["consensus"]!="1":
            continue
        pose = poses[0]
        z_gap.append(int(pose["last_write"])-int(pose["motion_pass"]))
        hits = sum(k=="hud" and r["area"]==output for k,r in frame)
        overlays[hits]+=1
        chains[candidate_chain(frame,pose["rect"],output)]+=1
        ubo = [r for k,r in frame if k=="ubo"]
        if pose["motion_status"]=="cpu":
            pending["frames"]+=1
            pending["all_pending"]+=int(bool(ubo) and len(ubo)==int(pose["ubos"])
                                       and all(r["source"]=="gpu_pending" for r in ubo))
        for r in ubo:
            controls["bindings"]+=1
            controls["rotated"]+=int(int(r["rotated"])>0)
            controls["second_"+r["second"]]+=1
            controls["projection_candidates"]+=int(r["projections"])
    recorded = [r for k,r in events if k=="frame" and r["status"]=="recorded"]
    draws = {key:sum(int(x[key]) for x in recorded) for key in ("draws","indexed","duplicate","overflow")}
    paired = {}
    for key,counts in m["paired"].items():
        paired[key] = dict(counts,frame_results=comparison(m["paired_by_frame"],key))
    return dict(last_depth_write_minus_motion_pass=[min(z_gap),max(z_gap)] if z_gap else None,
                draws=draws,poses=phase["poses"],late=phase["pair_gates"],dense=m["gates"],flip_y=m["flip_y"],
                samples=m["samples"],coverage=m["depth_coverage"],agreement=m["depth_agreement"],
                paired=paired,witnesses=probes,max_replay_error_px=peak if probes else None,
                witness_errors=len(m["witness_errors"]),bindings=controls,cpu_blocked=pending,
                native_calls=len(phase["native_calls"]),
                halton_candidates=sum(x.get("pattern_candidate",False) for x in phase["jitter_from_vp"]),
                hud_passes=phase["hud_passes"]["passes"],hud_draws=phase["hud_passes"]["hits"],
                hud_lost=phase["hud_passes"]["lost"],output_passes_per_frame=overlays,
                observed_chains=chains,graph_dropped=phase["graph"]["stats"]["dropped"])


def audit(archive, log, output):
    meta, events = load(archive)
    if meta.get("temporal_schema") != 6 or meta.get("truncated") or meta.get("malformed"):
        raise ValueError("Expected intact schema 6 archive")
    info, plain = load(log)
    if not info.get("unverified_log") or not events or plain != events:
        raise ValueError("Archive and launch log events differ")
    report = analyze(archive)
    groups = defaultdict(list)
    for kind,row in events:
        groups[int(row["phase"])].append((kind,row))
    phases = {}
    for i, phase in report["phases"].items():
        steps = sorted(int(r["step"]) for k,r in groups[i] if k=="frame")
        if (steps!=list(range(33)) or phase["duplicate_keys"] or phase["missing_frames"]
                or phase["recorded_without_callback"] or phase["poses"]!=32):
            raise ValueError(f"Incomplete frame records in phase {i}")
        phases[i] = summarize(phase,groups[i],output)
    if sum(p["dense"]["ok"] for p in phases.values()) != int(meta["camera_fields_ok"]):
        raise ValueError("Producer and offline validation disagree")
    return dict(records=len(events),schema=6,output=output,coverage_issues=report["coverage_issues"],phases=phases)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive",type=Path)
    cli.add_argument("log",type=Path)
    cli.add_argument("--output-size",default="1920x1080")
    args = cli.parse_args()
    print(json.dumps(audit(args.archive,args.log,args.output_size),indent=2,allow_nan=False,sort_keys=True))
