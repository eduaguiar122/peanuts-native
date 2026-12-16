#!/usr/bin/env python3
"""Analyze a TDK session locally. Requires only Python 3.9+ and analisar_temporal.py."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
import math
from pathlib import Path
import re
import struct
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
            if meta["temporal_schema"] not in (1,2,3,4,5,6,7,8) or sha256(raw).hexdigest() != meta["metadata"]["logs_sha256"]:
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
    return dict(frames=sorted(graph_frames), stats=stats,
                partial=bool(not graph_frames or any(stats[k] for k in (
                    "dropped","limited","unresolved","ambiguous_range","missing_pass","unknown_producer"))),
                links=[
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
        if "second" in r:
            row["second_"+r["second"]] += 1
            row["ambiguous_projection"] += int(r["projections"])>1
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


def reprojection(previous, current):
    # Solve T * current = previous by column elimination on the two matrices.
    a = [[float(x) for x in r["vp"].split(",")] for r in (current,previous)]
    cols = [[m[4*i+j] for m in a for i in range(4)] for j in range(4)]
    for i in range(4):
        pivot = max(range(i,4), key=lambda j: abs(cols[j][i]))
        cols[i],cols[pivot] = cols[pivot],cols[i]
        div = cols[i][i]
        if abs(div)<1e-9:
            raise ValueError("singular VP")
        cols[i] = [x/div for x in cols[i]]
        for j in range(4):
            if j != i:
                cols[j] = [x-cols[j][i]*y for x,y in zip(cols[j],cols[i])]
    return [c[4:] for c in cols]


def replay_witness(rows, motion, previous, current, w, h):
    """Independently replay a sparse subset of the center probes, not the whole field."""
    expected = list(range(16,h,160))
    if not 128<=w<=1920 or not 72<=h<=1080 or int(motion["rows"])!=len(expected):
        raise ValueError("dimensions")
    if sorted(int(r["y"]) for r in rows)!=expected:
        raise ValueError("missing or duplicate row")
    cols = reprojection(previous,current)
    sy = -1 if motion["flip_y"]=="1" else 1
    stamp = None
    if "gpu_common" in motion:
        slot=int(current["sample_slot"])
        if not 0<=slot<256:
            raise ValueError("invalid sample slot")
        stamp=0x54400000 | (slot<<10)
    out = Counter()
    peak = 0.
    for r in rows:
        y = int(r["y"])
        xs = range(16,w,160)
        if len(r["data"])!=88*len(xs) or not re.fullmatch("[a-f0-9]+",r["data"]):
            raise ValueError("row encoding")
        for j,x in enumerate(xs):
            b = bytes.fromhex(r["data"][88*j:88*j+88])
            dx,dy,z,tag,loc,*samples = struct.unpack(">3f6I",b[:36])
            fy,fx,alpha,confidence = struct.unpack(">4e",b[36:])
            state,alt,still = (tag>>s & 7 for s in (0,3,6))
            dilated = bool(tag & 512)
            if stamp is None:
                stamp = tag & ~1023
            if ((tag & ~1023)!=stamp or ("gpu_common" not in motion and stamp>>17!=0x54400000>>17) or max(state,alt,still)>4
                    or not all(math.isfinite(v) for v in (dx,dy,z,fx,fy)) or not 0<=z<=1
                    or max(samples)>0xffffff or alpha not in range(5)
                    or confidence!=int(alpha==3 and not dilated)):
                raise ValueError("invalid witness")
            if not dilated and (alpha!=state or abs(dx-fx)>max(.001,abs(dx)*.001)
                                or abs(dy-fy)>max(.001,abs(dy)*.001)):
                raise ValueError("packed field")
            out["points"]+=1
            out["dilated"]+=dilated
            if state<2:
                out["not_comparable"]+=1
                continue
            if not z or loc>=w*(h-1) or loc%w>=w-1 or min(samples)==0:
                raise ValueError("footprint bounds")
            v = [2*(x+.5)/w-1, sy*(2*(y+.5)/h-1), z, 1]
            p = [sum(a*c[i] for a,c in zip(v,cols)) for i in range(4)]
            if p[3]<=1e-6 or not 0<p[2]<=p[3]+1e-6:
                raise ValueError("clip")
            err = math.hypot((p[0]/p[3]-v[0])*w*.5-dx, (p[1]/p[3]-v[1])*sy*h*.5-dy)
            if not math.isfinite(err) or err>.05:
                raise ValueError("VP residual")
            peak = max(peak,err)
            u,t = x+dx-loc%w, y+dy-loc//w
            if not (-.001<=u<=1.001 and -.001<=t<=1.001):
                raise ValueError("wrong texel")
            a,b0,c,d = zs = [k/16777215 for k in samples]
            projected = p[2]/p[3]
            pred = (1-t)*((1-u)*a+u*b0)+t*((1-u)*c+u*d)
            edge = max(zs)-min(zs)-.04*max(zs)-1e-5
            delta = abs(pred-projected)-.01*projected-1e-5
            computed = 2 if edge>0 else 3 if delta<0 else 4
            if computed!=state:
                if abs(edge)>1e-7 and (2 in (state,computed) or abs(delta)>1e-6):
                    raise ValueError("Z disagreement")
                out["near_threshold"]+=1
            else:
                out[{2:"edge",3:"agree",4:"mismatch"}[state]]+=1
    if (out["dilated"]>int(motion["dilated"]) or
            out["not_comparable"]>int(motion["undefined"])+int(motion["outside"]) or
            any(out[k]>int(motion[k])+out["near_threshold"] for k in ("agree","edge","mismatch"))):
        raise ValueError("witness totals")
    return dict(out, max_error_px=peak)


def hud_summary(rows, frames):
    # A blended pass may be an effect. Keep the target and whether later
    # non-candidates were mixed into the same pass, not a guessed HUD mask.
    totals, signatures, seen = Counter(), Counter(), set()
    recorded = {f for f,state in frames.items() if state=="recorded"}
    expected = {}
    for k,r in rows:
        f = int(r["f"])
        if f not in recorded:
            continue
        if k=="frame" and "hud_lost" in r:
            expected[f] = (int(r["hud_like"]),int(r["hud_lost"]))
        if k!="hud":
            continue
        a,b,first,last,hits,after = (int(r[key]) for key in ("start","end","first","last","hits","other_after"))
        key = f,int(r["p"])
        if (key in seen or not 0<a<=first<=last<=b or not 0<hits<=last-first+1
                or after<0 or hits+after!=b-first+1):
            raise ValueError("passe HUD inconsistente")
        seen.add(key)
        totals[f]+=hits
        signatures[(r["area"],r["fs"],r["p"],"mixed" if after else "suffix",
                    r["discard"],r["layers"])]+=1
    return dict(passes=len(seen),hits=sum(totals.values()),reported_frames=len(expected),
                lost=sum(n for _,n in expected.values()),
                incomplete_frames=[f for f,(total,n) in expected.items() if n or total!=totals[f]],
                signatures=signatures.most_common())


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


def gpu_voters(poses, rows):
    """Rebuild the set of distinct VS votes available at the depth anchor."""
    voters=defaultdict(set)
    for k,r in rows:
        if k!="ubo":
            continue
        f=int(r["f"])
        p=poses.get(("pose",f))
        if (p and r["gpu"]=="done" and r["candidates"]=="1" and int(r["vp_offset"])>=0
                and int(r["vs"],16) and 0<int(r["pass"])<=int(p["motion_pass"])
                and 0<int(r["submit"])<=int(p["zsubmit"])):
            voters[f].add(r["vs"])
    return voters


def motion_sources(version, voters, f, x, y, r):
    if version<8:
        return y["motion_status"]=="computed" and all(z["early_ok"]=="1" for z in (x,y))
    common=len(voters[f-1] & voters[f])
    return (common>=2 and int(r["gpu_common"])==common and int(x["sample_slot"])+1==int(y["sample_slot"])
            and all(z["motion_status"]=="deferred" and int(z["gpu_votes"])==len(voters[i])
                    and z["vk"]=="129" and z["reverse"]=="1" and int(z["motion_pass"])>0
                    for i,z in ((f-1,x),(f,y))))


def resolution_resets(unique, poses, voters):
    """Count only independently corroborated dynamic viewport resets."""
    resets=[]
    for f in sorted(poses):
        if f-1 not in poses:
            continue
        a,b=(unique["pose",i] for i in (f-1,f))
        pair=unique.get(("pair",f))
        field=unique.get(("motion",f))
        if (not pair or not field or any(r["gate"]!="view" or int(r["prev"])!=f-1
                                         for r in (pair,field))):
            continue
        if (a["rect"]==b["rect"] or any(a[k]!=b[k] for k in VIEW+["flip_y"] if k!="rect")
                or any(not int(a[k]) for k in ("serial","gen"))
                or int(a["sample_slot"])+1!=int(b["sample_slot"])
                or len(voters[f-1] & voters[f])<2
                or any(int(p["gpu_votes"])!=len(voters[i]) for i,p in ((f-1,a),(f,b)))
                or any(p["discontinuity"]!="0" or p["motion_status"]!="deferred"
                       or int(p["gpu_votes"])<2 for p in (a,b))
                or int(pair["common"])<2 or int(pair["projected"]) or pair["grid"]!="x"*45
                or int(field["pass"])!=int(b["motion_pass"])
                or any(int(field[k]) for k in ("pixels","samples","checked","invalid","rows"))):
            continue
        w,h=map(int,a["rect"].split("x"))
        x,y=map(int,b["rect"].split("x"))
        if (128<=min(w,x) and max(w,x)<=1920 and 72<=min(h,y) and max(h,y)<=1080 and w*y==h*x):
            resets.append(f)
    return resets


def camera_motion(unique, poses, rows, schema):
    """Verify dense camera fields separately from the later sparse Z probes."""
    gates, totals, status = Counter(), Counter(), Counter()
    good = set()
    evidence, errors, probes = {}, {}, defaultdict(list)
    version = max((int(r["schema"]) for k,r in rows if k=="begin"), default=0)
    version = max(version,schema)
    voters=gpu_voters(unique,rows) if version>=8 else None
    for kind,r in rows:
        if kind=="witness":
            probes[int(r["f"])].append(r)
    max_error = 0.
    paired, flips, dilated, by_frame = {}, Counter(), 0, {}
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
                    or not motion_sources(version,voters,f,x,y,r)
                    or any(int(z["discontinuity"]) for z in (x,y))):
                gate = "incomplete"
            else:
                w,h = map(int,y["rect"].split("x"))
                expected = ((w+15)//32)*((h+15)//32)
                bins = {key:int(r[key]) for key in ("undefined","outside","edge","agree","mismatch")}
                err = float(r["max_error_px"])
                controls = motion_controls(r,x,y,bins)
                if (controls is None or (version>=5 and not controls) or int(r["pixels"]) != w*h or int(r["samples"]) != expected or sum(bins.values()) != expected
                        or min(bins.values()) < 0 or int(r["invalid"]) != 0 or not 0 <= err <= .05
                        or not 0 < int(r["checked"]) == bins["edge"]+bins["agree"]+bins["mismatch"]):
                    gate = "inconsistent"
                else:
                    if version>=6 or "rows" in r or f in probes:
                        try:
                            evidence[f]=replay_witness(probes[f],r,x,y,w,h)
                        except (KeyError,ValueError,OverflowError) as exc:
                            errors[f]=str(exc)
                            gates["witness_invalid"]+=1
                            continue
                    good.add(f)
                    max_error = max(max_error,err)
                    totals.update(bins)
                    if controls:
                        by_frame[f] = controls
                        flips[r["flip_y"]] += 1
                        dilated += int(r["dilated"])
                        for name, counts in controls.items():
                            paired.setdefault(name,Counter()).update(counts)
        gates[gate] += 1
    tested = totals["agree"]+totals["mismatch"]
    for c in paired.values():
        c["chosen_rate"] = (c["win"]+c["both_ok"])/c["n"] if c["n"] else None
        c["control_rate"] = (c["loss"]+c["both_ok"])/c["n"] if c["n"] else None
    resets=resolution_resets(unique,poses,voters) if version>=8 else []
    return dict(witnesses=evidence,witness_errors=errors,unmatched_witness_frames=sorted(set(probes)-good),
                resolution_resets=resets,
                paired=paired, paired_by_frame=by_frame, flip_y=flips, dilated_samples=dilated if flips else None,
                status=status, gates=gates, verified_pairs=len(good), longest_run=longest(good),
                samples=totals, max_cpu_gpu_error_px=max_error if good else None,
                depth_coverage=tested/sum(totals.values()) if good else None,
                depth_agreement=totals["agree"]/tested if tested else None)


def depth_spans(rows, unique):
    """Compare early and late copies within a frame, independently of camera pairs."""
    classes = "clear appeared gone equal small nearer farther".split()
    gates, totals, by_frame = Counter(), Counter(), {}
    seen = set()
    for kind, r in rows:
        if kind != "depth_span":
            continue
        f = int(r["f"])
        if f in seen:
            raise ValueError("duplicate depth span")
        seen.add(f)
        pose = unique.get(("pose", f))
        gate = r["gate"]
        if gate not in ("ok","missing","unsupported","view","single","stale"):
            raise ValueError("invalid depth gate")
        counts = {name:int(r[name]) for name in classes}
        if gate != "ok":
            if any(counts.values()) or r["centers"]!="none" or r["d24"]!="none":
                raise ValueError("unexpected depth payload")
            gates[gate]+=1
            continue
        a,b,c = (int(r[k]) for k in ("early","last_write","late"))
        if (not pose or unique.get(("frame",f),{}).get("status")!="recorded"
                or pose["vk"]!="129" or pose["reverse"]!="1" or pose["discontinuity"]!="0"
                or (a,b,c)!=tuple(int(pose[k]) for k in ("motion_pass","last_write","p"))
                or not 0<a<b<c):
            raise ValueError("depth identity or pass order")
        if (min(counts.values())<0 or sum(counts.values())!=45*81
                or not re.fullmatch("[0-9a-f]{540}",r["d24"]) or len(r["centers"])!=45):
            raise ValueError("invalid depth grid")
        grid = ""
        for i in range(0,540,12):
            x,y = int(r["d24"][i:i+6],16), int(r["d24"][i+6:i+12],16)
            if not x or not y:
                label = "a" if y else "g" if x else "c"
            elif x==y:
                label = "e"
            elif abs(x-y)*100000<=1000*max(x,y)+16777215:
                label = "s"
            else:
                label = "n" if y>x else "f"
            grid+=label
        if grid!=r["centers"] or any(grid.count(k)>counts[name] for k,name in zip("cagesnf",classes)):
            raise ValueError("depth witness mismatch")
        by_frame[f]=grid
        totals.update(counts)
        gates[gate]+=1
    return dict(gates=gates, samples=totals, grids=by_frame)


def analyze_phase(rows, schema=0):
    schema=max(schema,max((int(r["schema"]) for k,r in rows if k=="begin"),default=0))
    expected_frames=64 if schema>=8 else 32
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
            if int(r.get("proj_offset", -1)) >= 0 and int(r.get("projections",1))==1:
                track=projections[(r["vs"],r["bind"],r.get("elem","0"),r["proj_offset"],r.get("proj_t","unknown"))]
                track[f]=None if f in track else xy(r["proj_px"])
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
            poses[f] = ((r.get("flip_y"),)+tuple(r[v] for v in VIEW), xy(r["center_px"]))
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
                    if 45-grid.count("x")!=int(r["projected"]):
                        raise ValueError("pontos projetados inconsistentes")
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
        series[f] = None if f in series else ((pose.get("flip_y"),)+tuple(pose[v] for v in VIEW), xy(r["first_px"]))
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
        series = {f: (poses[f][0], pt) for f, pt in samples.items() if f in poses and pt is not None}
        if longest(series) >= 16:
            proj_fit.append(dict(source=key, fits=[x for x in jitter_fit(series) if x["frames"] >= 16]))
    return dict(events=kinds, depth_spans=depth_spans(rows,unique), camera_motion=camera_motion(unique,poses,rows,schema), scope=acquisition_scope(rows), acquisition=acquisition, depth_grid=grids,
                longest_consensus_frames=longest(poses),
                recorded_without_callback=sum(1 for f, state in frames.items()
                                              if state=="recorded" and ("pose",f) not in unique),
                graph=resource_graph(rows), bindings=binding_audit(rows), duplicate_keys=len(duplicates), frame_status=Counter(frames.values()),
                missing_frames=max(0, expected_frames+1-len(frames)), poses=len(poses), ubo=slots,
                vp_sources_vs_bind_offset_transpose=found.most_common(12), pair_gates=gates,
                longest_run_with_depth_test=longest(tested), depth_points=depth,
                unverified_center_tracks=leads, jitter_from_vp=jitter_fit(poses), jitter_from_projection=proj_fit,
                possible_hud_frame_pass_fs=hud, hud_passes=hud_summary(rows,frames),
                native_calls=[r for k,r in rows if k=="native"])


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
    reports = {i: analyze_phase(phases[i],meta.get("temporal_schema",0)) for i in range(1,5)}
    issues = []
    if meta.get("malformed") or meta.get("truncated"):
        issues.append("archive")
    for i,r in reports.items():
        expected=64 if meta.get("temporal_schema",0)>=8 or any(k=="begin" and int(row["schema"])>=8 for k,row in phases[i]) else 32
        if (r["missing_frames"] or r["duplicate_keys"] or r["recorded_without_callback"]
                or r["poses"]!=expected or r["frame_status"]["recorded"]!=expected):
            issues.append(f"capture_{i}")
        if meta.get("temporal_schema",0)>=7 or r["events"]["depth_span"]:
            if r["depth_spans"]["gates"]["ok"]!=expected:
                issues.append(f"depth_span_{i}")
        m = r["camera_motion"]
        if (m["verified_pairs"]+len(m["resolution_resets"])!=expected-1
                or sum(m["gates"].values())!=expected-1
                or (expected==64 and m["gates"]["view"]!=len(m["resolution_resets"]))):
            issues.append(f"motion_{i}")
        if (meta.get("temporal_schema",0)>=6 or r["events"]["witness"]):
            # A skipped CPU estimate or a history reset produces no witnesses.
            # A missing row of an otherwise accepted field is a different failure.
            if (len(m["witnesses"])!=m["verified_pairs"] or m["witness_errors"]
                    or m["unmatched_witness_frames"] or m["gates"]["witness"]):
                issues.append(f"witness_{i}")
            hud = r["hud_passes"]
            if hud["reported_frames"]!=expected or hud["incomplete_frames"]:
                issues.append(f"hud_{i}")
    return dict(session=meta, coverage_issues=issues, static_manifest=static_manifest(rows), phases=reports)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("session", type=Path)
    try:
        print(json.dumps(analyze(cli.parse_args().session), indent=2, allow_nan=False))
    except (ValueError, OSError, KeyError, TypeError, zipfile.BadZipFile) as exc:
        cli.error(str(exc))
