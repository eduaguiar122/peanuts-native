#!/usr/bin/env python3
"""Analyze a TDK session locally. Requires only Python 3.9+ and analisar_temporal.py."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import zipfile
from analisar_temporal import jitter_fit

LIMIT = 64 * 1024 * 1024
VIEW = "serial gen layer vk reverse origin_ll rect".split()


def load(path):
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
            if sorted(names) != ["logs.jsonl", "metrics.json", "session.json", "trace.json"]:
                raise ValueError("estrutura de sessão inesperada")
            if sum(f.file_size for f in z.infolist()) > LIMIT:
                raise ValueError("sessão maior que 64 MiB")
            meta = json.loads(z.read("session.json"))
            raw = z.read("logs.jsonl")
            if meta["temporal_schema"] not in (1,2,3,4,5) or sha256(raw).hexdigest() != meta["metadata"]["logs_sha256"]:
                raise ValueError("schema ou SHA-256 inválido")
            rows = []
            for i, line in enumerate(raw.splitlines(), 1):
                event = json.loads(line)
                if event["sequence"] != i or event["schema_version"] != 1:
                    raise ValueError("sequência inválida")
                rows.append((event["message"], event["fields"]))
            if len(rows) != meta["records"]:
                raise ValueError("contagem divergente")
            return meta, rows
    rows = []
    with path.open("rb") as source:
        for raw in source:
            if b"[vk] tdk: " in raw and len(raw) <= 4096:
                body = raw.split(b"[vk] tdk: ", 1)[1].decode("ascii").split()
                if body:
                    rows.append((body[0], dict(re.findall(r"(\w+)=([\w.+,/-]+)", " ".join(body[1:])))))
                if len(rows) > 32000:
                    raise ValueError("log com mais de 32.000 eventos")
    return {"unverified_log": True}, rows


def longest(frames):
    best = run = 0
    prev = None
    for f in sorted(frames):
        run = run + 1 if prev is not None and f == prev + 1 else 1
        best = max(best, run)
        prev = f
    return best


def xy(value):
    x, y = map(float, value.split(","))
    if not all(map(math.isfinite, (x, y))):
        raise ValueError("coordenadas inválidas")
    return x, y


def resource_graph(rows):
    """Observed writers only. Never bridge frames, dropped ops or ambiguous views."""
    writers = {}
    epochs = Counter()
    stats = Counter()
    links = Counter()
    graph_frames = set()
    passes = {}
    current = None
    for kind, r in rows:
        if kind not in ("pass", "edges", "close", "draw", "frame"):
            continue
        f = int(r["f"])
        if f != current:
            current = f
            writers.clear()
            passes.clear()
        if kind == "frame":
            for field in ("unresolved", "limited", "dropped"):
                stats[field] += int(r.get(field, 0))
            continue
        p = int(r["p"])
        if kind == "pass":
            passes[p] = (r, set())
        elif kind == "draw" and p in passes:
            passes[p][1].add(r["fs"])
        elif kind == "close":
            if p not in passes:
                stats["missing_pass"] += 1
                writers.clear()
                continue
            desc, shaders = passes.pop(p)
            for name, val in desc.items():
                if not re.fullmatch("[CD][0-7]", name):
                    continue
                serial, gen, fmt, size, mip, layer, layers = val.split("/")
                z = name == "D0"
                key = (serial, gen, "2" if z else "1", mip, layer)
                if layers != "1" or gen == "0":
                    stats["ambiguous_attachment"] += 1
                    writers.clear()
                    continue
                if z and r["depth_update"] != "1":
                    continue
                if not z and int(r["discard"]) & (1 << int(name[1])):
                    writers.pop(key, None)
                    continue
                epochs[key] += 1
                writers[key] = (epochs[key], "p"+str(p)+"/"+name, fmt, ",".join(sorted(shaders)))
        elif kind == "edges":
            graph_frames.add(f)
            pending = []
            if int(r["limited"]) or int(r["unresolved"]):
                writers.clear()
            count = int(r["count"])
            if not 0 <= count <= 16:
                raise ValueError("número de bindings inválido")
            for i in range(count):
                bind, elem, rw, serial, gen, storage, view, aspect, mip, levels, layer, layers, w, h = r["b"+str(i)].split("/")
                key = (serial, gen, aspect, mip, layer)
                stats["resolved"] += 1
                stats["storage_view_difference"] += storage != view
                if levels != "1" or layers != "1" or aspect not in ("1","2","4"):
                    stats["ambiguous_range"] += 1
                    if rw == "1":
                        writers.clear()
                    continue
                if key in writers:
                    epoch, origin, fmt, shaders = writers[key]
                    reader = "cs"+r["cs"] if r["stage"] == "5" else "p"+str(p)
                    stats["observed_links"] += 1
                    stats["view_change"] += fmt != view
                    link = (f, serial, gen, aspect, mip, layer, epoch, origin, shaders,
                            fmt, reader, r["shader"], bind, elem, view, w+"x"+h)
                    links[link] += 1
                else:
                    stats["unknown_producer"] += 1
                if rw == "1":
                    pending.append((key, view))
            for key, view in pending:
                epochs[key] += 1
                op = "cs"+r["cs"] if r["stage"] == "5" else "p"+str(p)+"/storage"
                writers[key] = (epochs[key], op, view, r["shader"])
    fields = "frame serial generation aspect mip layer epoch producer producer_pass_shaders write_format reader shader binding elem read_format size".split()
    return dict(frames=sorted(graph_frames), stats=stats, links=[
        dict(zip(fields, link), occurrences=n) for link,n in links.items()])


def binding_audit(rows):
    sources = defaultdict(Counter)
    for k,r in rows:
        if k != "ubo" or "mask" not in r:
            continue
        key = "/".join(r[field] for field in ("vs","bind","elem","mask"))
        row = sources[key]
        parity = "odd" if int(r["f"]) % 2 else "even"
        row[parity+"_"+r["source"]] += 1
        row["range_shortened"] += int(r["guest"]) > int(r["bound"])
        row["rotation_within_pass"] += int(r["rotated"]) > 0
        row["matrix_matches"] += int(r["vp_offset"]) >= 0
        row["no_unique_slot"] += bin(int(r["mask"])).count("1") != 1
    return dict(sources)


def static_manifest(rows):
    """Correlate base modules with recorded descriptor keys, never promote a pose."""
    modules = {}
    observed = defaultdict(Counter)
    for k, r in rows:
        if k == "ubo" and r.get("gpu") == "done":
            key = (r["vs"], int(r["bind"]))
            offset = int(r.get("vp_offset", -1))
            if offset < 0:
                offset = int(r.get("first_offset", -1))
            observed[key][offset] += 1
        if k != "module":
            continue
        key = (int(r["stage"]), r["shader"])
        if key in modules:
            raise ValueError("módulo duplicado")
        item = dict(r)
        modules[key] = item
        if r["status"] != "inspected":
            continue
        if r["scope"] != "base" or not re.fullmatch("[a-f0-9]{64}", r["sha256"]):
            raise ValueError("módulo sem identidade")
        count = int(r["sources"])
        if not 0 <= count <= 16:
            raise ValueError("contagem de fontes inválida")
        item["uniforms"] = []
        for i in range(count):
            ds, binding, loads, lo, hi, dynamic = map(int, item.pop("u"+str(i)).split("/"))
            item["uniforms"].append(dict(set=ds, binding=binding, loads=loads,
                                         min_offset=lo, max_offset=hi, dynamic=dynamic))
    for (stage, vs), item in modules.items():
        if stage != 0 or item.get("model") != "0" or not int(item.get("sinks", 0)):
            continue
        for source in item.get("uniforms", []):
            # The captured descriptor key omits set. Multiple sets or dynamic
            # indices can be ambiguous. Min/max delimit load starts, not bytes read.
            offsets = observed.get((vs, source["binding"]), {}) if source["set"] == 0 else {}
            source["same_vs_binding_samples"] = sum(offsets.values())
            source["candidate_offsets"] = {o:n for o,n in offsets.items() if o >= 0}
            source["min_load_equals_candidate"] = source["min_offset"] >= 0 and source["min_offset"] in offsets
    return dict(status=Counter(m["status"] for m in modules.values()),
                modules=[modules[key] for key in sorted(modules)])


def acquisition_scope(rows):
    by_frame = defaultdict(set)
    stats = Counter()
    for kind, r in rows:
        if kind == "ubo" and r.get("gpu") == "done":
            by_frame[r["f"]].add(r["vs"])
        if kind == "pose" and "planes" in r:
            stats["discontinuity"] += int(r.get("discontinuity",0))
            stats["late_depth"] += int(r["planes"]) > 1
            stats["stale_depth"] += int(r["p"]) < int(r["last_write"])
            stats["provisional"] += "provisional" in r
    stats["multiple_vs"] = sum(len(keys) >= 2 for keys in by_frame.values())
    return stats


def motion_controls(r, x, y, bins):
    # Legacy captures have no controls. Reject partial telemetry from newer captures.
    if not any("flip_y" in z for z in (r,x,y)) and not any(
            k.startswith(("alt_", "still_")) or k=="dilated" for k in r):
        return {}
    if r.get("flip_y") not in ("0","1") or any(z.get("flip_y")!=r["flip_y"] for z in (x,y)):
        return None
    try:
        result = {}
        for name in ("alt","still"):
            counts = dict((key,int(r[name+"_"+key])) for key in ("n","win","loss","both_ok"))
            bad = counts["n"]-counts["win"]-counts["loss"]-counts["both_ok"]
            if (min(counts.values())<0 or bad<0 or counts["win"]+counts["both_ok"]>bins["agree"]
                    or counts["loss"]+bad>bins["mismatch"]):
                return None
            result[name] = counts
        if not 0<=int(r["dilated"])<=int(r["samples"]):
            return None
        return result
    except (ValueError,KeyError,TypeError):
        return None


def camera_motion(unique, poses):
    """Verify dense camera fields separately from the later sparse Z probes."""
    gates, totals, status = Counter(), Counter(), Counter()
    good = set()
    max_error = 0.
    paired, flips, dilated = {}, Counter(), 0
    for (k, f), r in unique.items():
        if k == "pose" and "motion_status" in r:
            status[r["motion_status"]] += 1
        if k != "motion":
            continue
        gate = r["gate"]
        if gate == "ok":
            x, y = unique.get(("pose",f-1)), unique.get(("pose",f))
            pair = unique.get(("pair",f))
            if (f not in poses or f-1 not in poses or int(r["prev"]) != f-1
                    or poses[f][0] != poses[f-1][0] or not pair or int(pair["common"]) < 2
                    or int(pair["prev"]) != f-1 or int(r["pass"]) != int(y["motion_pass"])
                    or y["motion_status"] != "computed"
                    or any(z["early_ok"] != "1" or int(z["discontinuity"]) for z in (x,y))):
                gate = "incomplete"
            else:
                w,h = map(int,y["rect"].split("x"))
                expected = ((w+15)//32)*((h+15)//32)
                bins = {key:int(r[key]) for key in ("undefined","outside","edge","agree","mismatch")}
                err = float(r["max_error_px"])
                controls = motion_controls(r,x,y,bins)
                if (controls is None or int(r["pixels"]) != w*h or int(r["samples"]) != expected or sum(bins.values()) != expected
                        or min(bins.values()) < 0 or int(r["invalid"]) != 0 or not 0 <= err <= .05
                        or not 0 < int(r["checked"]) == bins["edge"]+bins["agree"]+bins["mismatch"]):
                    gate = "inconsistent"
                else:
                    good.add(f)
                    max_error = max(max_error,err)
                    totals.update(bins)
                    if controls:
                        flips[r["flip_y"]] += 1
                        dilated += int(r["dilated"])
                        for name, counts in controls.items():
                            paired.setdefault(name,Counter()).update(counts)
        gates[gate] += 1
    tested = totals["agree"]+totals["mismatch"]
    for c in paired.values():
        c["chosen_rate"] = (c["win"]+c["both_ok"])/c["n"] if c["n"] else None
        c["control_rate"] = (c["loss"]+c["both_ok"])/c["n"] if c["n"] else None
    return dict(paired=paired, flip_y=flips, dilated_samples=dilated if flips else None,
                status=status, gates=gates, verified_pairs=len(good), longest_run=longest(good),
                samples=totals, max_cpu_gpu_error_px=max_error if good else None,
                depth_coverage=tested/sum(totals.values()) if good else None,
                depth_agreement=totals["agree"]/tested if tested else None)


def analyze_phase(rows):
    kinds = Counter(k for k, _ in rows)
    unique = {}
    duplicates = set()
    found = Counter()
    slots = Counter()
    projections = defaultdict(dict)
    hud = []
    depth = Counter()
    acquisition = Counter()
    grids = {}
    for kind,event in rows:
        if kind == "acquisition":
            for key in ("attempts","unbound","no_descriptor","zero_buffer","short_range","alignment","overflow","exhausted"):
                acquisition[key] += int(event[key])
    for k, r in rows:
        f = int(r["f"])
        if k in ("pose", "pair", "frame", "motion"):
            key = k, f
            if key in unique:
                duplicates.add(key)
            unique[key] = r
        if k == "ubo":
            slots[r["source"]] += 1
            if int(r.get("vp_offset", -1)) >= 0:
                found[(r["vs"], r["bind"], r["vp_offset"], r["transpose"])] += 1
            if int(r.get("proj_offset", -1)) >= 0:
                projections[(r["vs"], r["bind"], r["proj_offset"])][f] = xy(r["proj_px"])
        if k == "draw" and r["blend"] == "1" and r["test"] == r["write"] == "0":
            hud.append([f, int(r["p"]), r["fs"]])
    for key in duplicates:
        del unique[key]
    frames = {f: r["status"] for (k, f), r in unique.items() if k == "frame"}
    poses = {}
    for (k, f), r in unique.items():
        if k == "pose" and frames.get(f) == "recorded" and r["consensus"] == "1":
            vp = list(map(float, r["vp"].split(",")))
            if len(vp) != 16 or not all(map(math.isfinite, vp)):
                raise ValueError("VP inválida")
            poses[f] = (tuple(r[v] for v in VIEW), xy(r["center_px"]))
    gates = Counter()
    tested = set()
    for (k, f), r in unique.items():
        if k != "pair":
            continue
        gate = r["gate"]
        if gate == "ok":
            if (int(r["prev"]) != f - 1 or f not in poses or f-1 not in poses
                    or poses[f][0] != poses[f-1][0] or int(r["common"]) < 2
                    or any(int(unique["pose",j].get("discontinuity",0)) or int(unique["pose",j]["p"]) < int(unique["pose",j].get("last_write",0))
                           for j in (f-1, f))):
                gate = "incomplete"
            else:
                if "grid" in r:
                    grid = r["grid"]
                    if not re.fullmatch("[xoueam]{45}", grid):
                        raise ValueError("grade de profundidade inválida")
                    for ch, field in zip("oueam", ("outside","undefined","edge","agree","mismatch")):
                        if grid.count(ch) != int(r[field]):
                            raise ValueError("grade de profundidade inconsistente")
                    grids[f] = [grid[i:i+9] for i in range(0,45,9)]
                for name in ["projected", "outside", "undefined", "edge", "agree", "mismatch"]:
                    depth[name] += int(r[name])
                if int(r["agree"]) + int(r["mismatch"]) > 0:
                    tested.add(f)
        gates[gate] += 1
    # Individual, uniquely decoded candidates can guide the next experiment.
    # Never feed these series into the consensus or reprojection gates.
    tracks = defaultdict(dict)
    for k,r in rows:
        if k != "ubo" or "first_px" not in r or r.get("candidates") != "1" or r.get("gpu") != "done":
            continue
        f = int(r["f"])
        pose = unique.get(("pose",f))
        if frames.get(f) != "recorded" or not pose or int(pose.get("discontinuity",0)):
            continue
        key = tuple(r[x] for x in ("vs","bind","elem","first_offset","first_t"))
        series = tracks[key]
        series[f] = None if f in series else (tuple(pose[v] for v in VIEW), xy(r["first_px"]))
    leads = []
    for key,series in tracks.items():
        series = {f:x for f,x in series.items() if x is not None}
        if longest(series)>=16:
            fits = [x for x in jitter_fit(series) if x["frames"]>=16]
            if fits:
                leads.append(dict(source=key, fits=fits))
    proj_fit = []
    for key, samples in projections.items():
        # A pure projection is a separate lead, never a substitute for a VP.
        series = {f: (poses[f][0], pt) for f, pt in samples.items() if f in poses}
        if longest(series) >= 16:
            proj_fit.append(dict(source=key, fits=[x for x in jitter_fit(series) if x["frames"] >= 16]))
    return dict(events=kinds, camera_motion=camera_motion(unique,poses), scope=acquisition_scope(rows), acquisition=acquisition, depth_grid=grids,
                longest_consensus_frames=longest(poses),
                recorded_without_callback=sum(1 for f, state in frames.items()
                                              if state=="recorded" and ("pose",f) not in unique),
                graph=resource_graph(rows), bindings=binding_audit(rows), duplicate_keys=len(duplicates), frame_status=Counter(frames.values()),
                missing_frames=max(0, 33-len(frames)), poses=len(poses), ubo=slots,
                vp_sources_vs_bind_offset_transpose=found.most_common(12), pair_gates=gates,
                longest_run_with_depth_test=longest(tested), depth_points=depth,
                unverified_center_tracks=leads, jitter_from_vp=jitter_fit(poses), jitter_from_projection=proj_fit,
                possible_hud_frame_pass_fs=hud[-12:])


def analyze(path):
    meta, rows = load(path)
    if not rows:
        raise ValueError("sem eventos tdk")
    phases = defaultdict(list)
    for k, r in rows:
        phase = int(r["phase"])
        if not 1 <= phase <= 4:
            raise ValueError("fase inválida")
        phases[phase].append((k, r))
    return dict(session=meta, static_manifest=static_manifest(rows), phases={i: analyze_phase(phases[i]) for i in range(1, 5)})


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("session", type=Path)
    try:
        print(json.dumps(analyze(cli.parse_args().session), indent=2, allow_nan=False))
    except (ValueError, OSError, KeyError, TypeError, zipfile.BadZipFile) as exc:
        cli.error(str(exc))
