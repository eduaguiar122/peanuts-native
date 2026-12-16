#!/usr/bin/env python3
"""Cross-check a schema 6, 7 or 8 TDK archive with its launch log. Output aggregates only."""
import argparse
from collections import Counter, defaultdict
import json
import re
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


def candidate_chain(events, render, output, path=None):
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

    chain=[]
    fmt = None
    for size in (output, render):
        found = writer(start, target, fmt)
        if not found:
            return "missing_writer"
        start, p = found
        chain.append((start,destination(p["pass"][0])))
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
    source = writer(start,target,fmt)
    if not source:
        return "missing_source"
    if path is not None:
        path.update(scene=source[0], base=chain[0][0], destination=chain[0][1],
                    overlays=sorted(int(o["p"]) for o in overlays))
    return "observed"


def depth_extent(frame, pose):
    """D0 describes allocation, pose.rect the zero-origin viewport inside it."""
    anchors={int(pose[k]) for k in ("motion_pass","last_write","p")}
    if len(anchors)!=3 or not int(pose["serial"]) or not int(pose["gen"]):
        return None
    seen=set()
    extent=None
    for kind,r in frame:
        if kind!="pass" or int(r["p"]) not in anchors:
            continue
        parts=r.get("D0","").split("/")
        if (len(parts)!=7 or parts[:3]!=[pose["serial"],pose["gen"],pose["vk"]]
                or parts[4:]!=["0",pose["layer"],"1"] or parts[3]!=r["area"]
                or int(r["p"]) in seen or (extent and extent!=parts[3])):
            return None
        seen.add(int(r["p"]))
        extent=parts[3]
    if seen!=anchors or not all(re.fullmatch(r"[1-9][0-9]*x[1-9][0-9]*",v)
                                for v in (extent,pose["rect"])):
        return None
    w,h=map(int,pose["rect"].split("x"))
    x,y=map(int,extent.split("x"))
    return extent if w<=x and h<=y and w*y==h*x else None


def scene_alignment(frame, pose, path, grid):
    """Only compare ordered, same-frame, same-view observations. No HUD label."""
    if not grid:
        return "depth_unavailable", {}
    if int(pose["p"]) >= path["scene"]:
        return "depth_not_before_scene", {}
    if any(k=="frame" and int(r.get("hud_lost",0)) for k,r in frame):
        return "hud_incomplete", {}
    early, last, late = (int(pose[k]) for k in ("motion_pass","last_write","p"))
    extent=path.get("extent",pose["rect"])
    expected = "/".join((pose["serial"],pose["gen"],pose["vk"],extent,"0",pose["layer"],"1"))
    # Cross-check the producer against the render graph. Delayed callbacks
    # may arrive in any order. The recorded render passes must be sequential.
    if not 0 < early < last < late:
        return "depth_order", {}
    next_pass, opened = early, None
    for kind,r in frame:
        if kind not in ("pass","close") or not early<=int(r["p"])<=path["scene"]:
            continue
        n=int(r["p"])
        if n!=next_pass or (kind=="pass")!=(opened is None):
            return "depth_graph_gap", {}
        if kind=="pass":
            opened=r
            if n in (early,last,late) and (r.get("D0")!=expected or r["area"]!=extent):
                return "depth_view", {}
        else:
            if n in (early,last,late) and (r.get("zwrite")!=str(int(n==last)) or int(r["storage"])):
                return "depth_write", {}
            if n>last and opened.get("D0","").split("/")[0]==pose["serial"] and r.get("zwrite")!="0":
                return "depth_write", {}
            next_pass+=1
            opened=None
    if next_pass!=path["scene"]+1:
        return "depth_graph_gap", {}
    target, fmt = path["destination"]
    serial, gen, size, mip, layer = target
    if fmt not in ("37","43") or mip!="0":
        return "unsupported_view", {}
    sequence = [path["base"],*path["overlays"]]
    if sequence!=sorted(set(sequence)):
        return "ambiguous_overlay", {}
    # Reject unaccounted writes between the observed pre-blend pass and the last candidate.
    opened = False
    step = 0
    samples = defaultdict(list)
    for kind,r in frame:
        if kind=="pass" and int(r["p"])==sequence[0]:
            opened=True
        if opened:
            if kind=="pass":
                n=int(r["p"])
                if n!=sequence[0]+step:
                    return "pass_gap", {}
                step+=1
                for k,v in r.items():
                    if k.startswith("C") and v.split("/")[0]==serial:
                        if n not in sequence or k!="C0" or destination(r)!=(target,fmt):
                            return "intervening_write", {}
            if kind=="edges" and r["stage"]=="5" and (int(r["limited"]) or int(r["unresolved"])):
                return "unknown_store", {}
            if kind=="edges" and any(r["b"+str(i)].split("/")[2:4]==["1",serial]
                                     for i in range(int(r["count"]))):
                return "intervening_write", {}
            if kind=="close" and int(r["p"]) in sequence:
                if int(r["storage"]) or int(r["discard"]) & 1:
                    return "invalid_store", {}
                if int(r["p"])==sequence[-1]:
                    opened=False
        if kind=="color" and r["slot"]=="0" and int(r["p"]) in sequence:
            samples[int(r["p"])].append(r)
    if opened or step!=sequence[-1]-sequence[0]+1:
        return "pass_gap", {}
    values=[]
    for n in sequence:
        if len(samples[n])!=1:
            return "missing_or_duplicate_color", {}
        r=samples[n][0]
        if ((r["serial"],r["gen"],r["rect"],r["layer"],r["vk"])!=(serial,gen,size,layer,fmt)
                or r["valid"]!="45" or r["channels"]!="4" or not re.fullmatch("[0-9a-f]{270}",r["rgb"])):
            return "invalid_color", {}
        values.append(bytes.fromhex(r["rgb"]))
    counts=Counter()
    for j,label in enumerate(grid):
        # Exact RGB code change at a normalized grid center, not perceived brightness.
        delta=[max(abs(a[t]-b[t]) for t in range(3*j,3*j+3))
               for a,b in zip(values,values[1:])]
        changed=any(delta)
        moved=label in "agnf"
        counts["points"]+=1
        if changed and "changed_centers" in path:
            path["changed_centers"].append(j)
        counts["color_changed"]+=changed
        counts["depth_changed"]+=moved
        counts["both_changed"]+=changed and moved
        counts["max_code_step_sum"]+=max(delta)
        counts["returned_to_base"]+=changed and values[0][3*j:3*j+3]==values[-1][3*j:3*j+3]
    return "ordered_samples",counts


def comparison(rows, key):
    counts = Counter()
    for pair in rows.values():
        c = pair[key]
        delta = c["win"] - c["loss"]
        counts["no_overlap" if not c["n"] else "win" if delta>0 else "loss" if delta<0 else "tie"] += 1
    return counts


def summarize(phase, events, output, schema=6):
    alignment, stats = Counter(), Counter()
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
    changed_centers, viewports = Counter(), Counter()
    for f,frame in by_frame.items():
        poses = [r for k,r in frame if k=="pose"]
        if len(poses) != 1 or poses[0]["consensus"]!="1":
            continue
        pose = poses[0]
        z_gap.append(int(pose["last_write"])-int(pose["motion_pass"]))
        hits = sum(k=="hud" and r["area"]==output for k,r in frame)
        overlays[hits]+=1
        path={}
        extent=pose["rect"]
        if schema>=8 and any(k=="pass" for k,_ in frame):
            if not any(k=="frame" and r["graph"]=="1" for k,r in frame):
                raise ValueError("Graph outside scheduled frame")
            extent=depth_extent(frame,pose)
            path.update(extent=extent,changed_centers=[])
        chain=candidate_chain(frame,extent,output,path) if extent else "depth_view"
        chains[chain]+=1
        if schema>=7 and chain=="observed":
            state, measured=scene_alignment(frame,pose,path,phase["depth_spans"]["grids"].get(f))
            alignment[state]+=1
            if schema>=8 and state=="ordered_samples":
                viewports[pose["rect"]+" in "+extent]+=1
                changed_centers.update(path["changed_centers"])
                # Without a UV transform we can order these samples but cannot
                # assume normalized subrect centers map onto the output grid.
                if extent!=pose["rect"]:
                    measured.pop("both_changed",None)
                    measured["unmapped_points"]=measured["points"]
                else:
                    measured["full_extent_points"]=measured["points"]
            stats.update(measured)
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
    result = dict(last_depth_write_minus_motion_pass=[min(z_gap),max(z_gap)] if z_gap else None,
                draws=draws,poses=phase["poses"],late=phase["pair_gates"],dense=m["gates"],flip_y=m["flip_y"],
                samples=m["samples"],coverage=m["depth_coverage"],agreement=m["depth_agreement"],
                paired=paired,witnesses=probes,max_replay_error_px=peak if probes else None,
                witness_errors=len(m["witness_errors"]),bindings=controls,cpu_blocked=pending,
                native_calls=len(phase["native_calls"]),
                halton_candidates=sum(x.get("pattern_candidate",False) for x in phase["jitter_from_vp"]),
                hud_passes=phase["hud_passes"]["passes"],hud_draws=phase["hud_passes"]["hits"],
                hud_lost=phase["hud_passes"]["lost"],output_passes_per_frame=overlays,
                observed_chains=chains,graph_dropped=phase["graph"]["stats"]["dropped"])


    if schema>=7:
        result.update(depth_gates=phase["depth_spans"]["gates"],
                      depth_samples=phase["depth_spans"]["samples"],
                      composition_gates=alignment,composition_samples=stats)
    if schema>=8:
        resets=len(m["resolution_resets"])
        result.update(ordered_viewports=viewports,changed_rgb_centers=changed_centers,
                      motion_pairs=dict(total=63,resolution_resets=resets,eligible=63-resets,
                                        verified=m["verified_pairs"]))
    return result


def sgsr_summary(events, witnesses, *, unordered_clock=False):
    """Validate only the diagnostic output. Replay intervals are not display timestamps."""
    import math
    frames = defaultdict(lambda: defaultdict(list))
    for kind, row in events:
        frames[int(row["f"])][kind].append(row)
    def stats(values):
        if not values:
            return None
        values = sorted(values)
        return dict(n=len(values), p50=values[math.ceil(.5*len(values))-1],
                    p95=values[math.ceil(.95*len(values))-1], maximum=values[-1])
    intervals, samples, gates = [], defaultdict(list), Counter()
    deltas, peaks, clips = [], [], []
    raw = Counter()
    timing = Counter()
    broken_history, depth_drop = [], []
    previous_ns = previous_id = None
    last = None
    counts = Counter()
    weights = 0.
    for f, data in sorted(frames.items()):
        if len(data["frame"]) == 1:
            ns = int(data["frame"][0]["ns"])
            if previous_id == f-1 and ns > previous_ns:
                intervals.append((ns-previous_ns)/1e6)
            previous_ns, previous_id = ns, f
        if (len(data["pose"])==1 and data["pose"][0].get("zpoints")=="0"
                and len(data["depth_span"])==1 and data["depth_span"][0].get("gone")=="3645"):
            # All 45 patches of 9x9 samples disappeared. This could also be
            # a real clear. Distinguish the anomaly from a failed transfer.
            depth_drop.append(f)
        if not data["motion"] and not data["sgsr"]:
            continue
        if len(data["motion"]) != 1 or len(data["sgsr"]) != 1:
            gates["unpaired"] += 1
            continue
        r = data["sgsr"][0]
        raw[r["gate"]] += 1
        if r["gate"] != "ok":
            gates[r["gate"]] += 1
            continue
        if f not in witnesses or len(data["pose"]) != 1 or data["motion"][0]["gate"] != "ok":
            gates["unverified_motion"] += 1
            continue
        pose = data["pose"][0]
        producer, reader, base, hud = (int(r[k]) for k in ("producer","reader","composite","hud"))
        if (pose["rect"]!="1440x810" or r["out"]!="1920x1080" or r["jitter"]!="zero"
                or not int(pose["last_write"]) < producer < reader < base < hud or reader!=producer+1
                or not any(int(h["p"])==hud and h["area"]==r["out"] and h["discard"]=="0"
                           and h["start"]==h["first"] and h["other_after"]=="0" for h in data["hud"])):
            gates["order"] += 1
            continue
        if data["pass"]:
            path = {}
            flat = [(k,row) for k,row in events if int(row["f"])==f]
            writer = [x for x in data["pass"] if int(x["p"])==producer]
            if (candidate_chain(flat,pose["rect"],r["out"],path)!="observed" or path["scene"]!=producer
                    or path["base"]!=base or path["overlays"][0]!=hud or len(writer)!=1
                    or writer[0].get("C0","").split("/")[:3]!=[r["src"],r["gen"],"122"]):
                gates["graph_mismatch"] += 1
                continue
            counts["graph_matches"] += 1
        n,bad,reject,used,reset,timed = (int(r[k]) for k in ("grid","bad","reject","used","reset","timed"))
        weight = float(r["history"])
        dy, peak, clip = (float(r[k]) for k in ("delta_y","peak_y","clip"))
        times = [float(r[k+"_us"])/1000 for k in ("convert","activate","upscale")]
        source = int(r["src"]), int(r["gen"])
        if unordered_clock:
            timing["unordered" if timed else "unavailable"] += 1
            # Flag implausible or unresolved durations. Never infer actual
            # GPU cost from this dev15 stream.
            if timed and (min(times)<=0 or sum(times)>1000):
                timing["suspect"] += 1
        if (n!=144 or bad or min(reject,used)<0 or reject+used>n or reset not in (0,1)
                or timed not in (0,1) or min(source)<=0 or not 0<=float(r["luma"])<=1
                or not 0<=dy<=peak or not math.isfinite(peak) or not 0<=clip<=1 or (reset and peak)
                or not 0<=weight<=used/n+1e-6 or bool(weight)!=bool(used)
                or not all(math.isfinite(t) and t>=0 for t in times) or (not timed and any(times))
                or (used and reset)):
            gates["inconsistent"] += 1
            continue
        if not reset and last!=(f-1, source):
            # Subsequent outputs may still depend on an unverified predecessor.
            # Preserve the existing strict gate, but identify the actual gap.
            broken_history.append(f)
            gates["inconsistent"] += 1
            continue
        last = f, source
        gates["ok"] += 1
        counts.update(points=n,rejected=reject,used=used,resets=reset,accumulated_frames=int(used>0))
        weights += weight*n
        deltas.append(dy)
        peaks.append(peak)
        clips.append(clip)
        if timed and not unordered_clock:
            for k,t in zip(("convert","activate","upscale","total"),times+[sum(times)]):
                samples[k].append(t)
    return dict(gates=gates, device_gates=raw, history_without_verified_previous=broken_history,
                all_late_depth_missing=depth_drop,
                clock_status="unordered_dev15" if unordered_clock else "reported",
                clock_diagnostics=timing, counts=counts, mean_history=weights/counts["points"] if counts["points"] else None,
                delta_y=stats(deltas), peak_y=stats(peaks), clip=stats(clips),
                gpu_ms={k:stats(v) for k,v in samples.items()}, replay_interval_ms=stats(intervals),
                panel_target_hz=60, base_target_fps=30, base_budget_ms=1000/30, private_output=True)


def upload_intervals(events, mode):
    """The discovery interval is excluded. Keep span size distinct from upload bytes."""
    if mode not in ("motion", "sgsr"):
        raise ValueError("Unknown TDK test mode")
    flags = [r.get("sgsr") for k,r in events if k=="begin"]
    if flags != [str(int(mode=="sgsr"))]:
        raise ValueError("Renderer and launcher disagree about test mode")
    if mode=="motion" and any(k=="sgsr" for k,_ in events):
        raise ValueError("Unexpected SGSR2 in motion-only capture")
    frames = [r for k,r in events if k=="frame" and int(r["step"])>0]
    if len(frames)!=64:
        raise ValueError("Expected 64 upload intervals")
    totals = Counter()
    times = []
    exact = all("gw_both" in r for r in frames)
    for r in frames:
        fields = {k:int(r.get("gw_"+k,-1)) for k in ("calls","wide","tiny","bytes","ns")}
        if min(fields.values())<0 or max(fields["wide"],fields["tiny"])>fields["calls"]:
            raise ValueError("Missing or inconsistent upload counts")
        if exact:
            # Calls in both categories: a wide write and a texture of at most 4 KiB.
            fields["both"] = int(r["gw_both"])
            if (not 0<=fields["both"]<=min(fields["wide"],fields["tiny"])
                    or fields["wide"]+fields["tiny"]-fields["both"]>fields["calls"]):
                raise ValueError("Inconsistent upload overlap")
        else:
            # dev16 did not count the overlap: only its lower bound is known.
            fields["both_min"] = max(0, fields["wide"]+fields["tiny"]-fields["calls"])
        times.append(fields.pop("ns")/1e6)
        totals.update(fields)
    times.sort()
    return dict(intervals=len(times), totals=dict(totals),
                prepare_gw_ms=dict(mean=sum(times)/len(times), p50=times[31], p95=times[60], maximum=times[-1]))


# Mode C replaces the 1440x810 -> 1920x1080 pass that only this Resolution
# scale creates; at any other scale every frame stops at the reader gate.
SGSR_SCALE="810p-1080p"


def launch_scale(log, metadata):
    """The run's DM_RES_SCALE: the launch log's last env line, "1" when its env lists none."""
    if log is not None:
        scale, env = None, False
        with Path(log).open("rb") as source:
            for raw in source:
                if raw.startswith(b"[nxlaunch] env "):
                    env = True
                    if raw.startswith(b"[nxlaunch] env DM_RES_SCALE="):
                        scale = raw.split(b"=",1)[1].strip().decode("ascii","replace")
        if env:
            return scale or "1"
    value = metadata.get("scale")
    return value if value and value!="unknown" else None


def audit(archive, log, output):
    meta, events = load(archive)
    if meta.get("temporal_schema") not in (6,7,8) or meta.get("truncated") or meta.get("malformed"):
        raise ValueError("Expected intact schema 6, 7 or 8 archive")
    if log is not None:
        info, plain = load(log)
        if not info.get("unverified_log") or not events or plain != events:
            raise ValueError("Archive and launch log events differ")
    report = analyze(archive)
    groups = defaultdict(list)
    for kind,row in events:
        groups[int(row["phase"])].append((kind,row))
    phases = {}
    test_mode=meta["metadata"].get("test_mode")
    if meta["metadata"].get("app")=="0.2.1-dev16" and not test_mode:
        raise ValueError("Missing dev16 test mode")
    if test_mode and (test_mode=="sgsr") != (meta["metadata"].get("sgsr_output")=="private"):
        raise ValueError("Inconsistent private output setting")
    slots=64 if meta["temporal_schema"]>=8 else 32
    for i, phase in report["phases"].items():
        steps = sorted(int(r["step"]) for k,r in groups[i] if k=="frame")
        if (steps!=list(range(slots+1)) or phase["duplicate_keys"] or phase["missing_frames"]
                or phase["recorded_without_callback"]):
            raise ValueError(f"Incomplete frame records in phase {i}")
        phases[i] = summarize(phase,groups[i],output,meta["temporal_schema"])
        phases[i]["consensus_poses"] = phase["poses"]
        if phase["poses"]!=slots:
            # Intact records whose camera never reached consensus: a coverage
            # gap of this phase, not a damaged archive. Report the other phases.
            report["coverage_issues"].append(f"consensus_{i}")
        if test_mode:
            phases[i]["gpu_write_uploads"]=upload_intervals(groups[i], test_mode)
        if meta["metadata"].get("sgsr_output")=="private" or any(k=="sgsr" for k,_ in groups[i]):
            # The original dev15 read the timestamp entry points directly while
            # recording compute commands through the optional threaded encoder.
            # A ZIP alone cannot establish whether the encoder was disabled.
            metadata=meta["metadata"]
            legacy=metadata.get("commit","").startswith("060878e7") or metadata.get("app")=="0.2.1-dev15"
            sg = sgsr_summary(groups[i], phase["camera_motion"]["witnesses"], unordered_clock=legacy)
            phases[i]["sgsr"] = sg
            if (sg["all_late_depth_missing"] or sum(sg["gates"].values())!=63 or not sg["counts"]["accumulated_frames"]
                    or set(sg["gates"])-{"ok","view","viewport"}):
                report["coverage_issues"].append(f"sgsr_{i}")
        if slots==64:
            graph=sorted(int(r["step"]) for k,r in groups[i] if k=="frame" and r["graph"]=="1")
            begins=[r for k,r in groups[i] if k=="begin"]
            if (len(begins)!=1 or begins[0]["schema"]!="8" or begins[0]["slots"]!="64"
                    or graph!=[6,32,58]):
                raise ValueError(f"Unexpected capture schedule in phase {i}")
            end=max(int(r["ns"]) for k,r in groups[i] if k=="frame")
            phases[i].update(graph_steps=graph,window_ms=(end-int(begins[0]["ns"]))/1e6)
    if sum(p["dense"]["ok"] for p in phases.values()) != int(meta["camera_fields_ok"]):
        raise ValueError("Producer and offline validation disagree")
    issues = report["coverage_issues"]
    scale = launch_scale(log, meta["metadata"])
    if test_mode=="sgsr" and scale is not None and scale!=SGSR_SCALE:
        issues.append("scale")
    if meta["temporal_schema"]>=7:
        for i,phase in phases.items():
            if phase["composition_gates"]["ordered_samples"]!=3:
                issues.append(f"composition_{i}")
    result=dict(records=len(events),schema=meta["temporal_schema"],output=output,coverage_issues=issues,phases=phases)
    if test_mode:
        result["test_mode"]=test_mode
    if scale is not None:
        result["scale"]=scale
    if slots==64:
        result["producer_status"]=meta["metadata"].get("capture_status")
        result["motion_pairs"]={k:sum(p["motion_pairs"][k] for p in phases.values())
                                for k in ("total","resolution_resets","eligible","verified")}
    if meta["temporal_schema"]>=7 or log is None:
        result["log_cross_checked"]=log is not None
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive",type=Path)
    cli.add_argument("log",type=Path,nargs="?")
    cli.add_argument("--output-size",default="1920x1080")
    args = cli.parse_args()
    print(json.dumps(audit(args.archive,args.log,args.output_size),indent=2,allow_nan=False,sort_keys=True))
