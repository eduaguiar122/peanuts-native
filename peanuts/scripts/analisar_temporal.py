#!/usr/bin/env python3
"""Summarize one Peanuts run locally. No addresses, UBO contents or per-pixel samples are exported."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import math
import statistics
from pathlib import Path
import re


def jitter_fit(poses):
    """Compare continuous, same-view samples to 8 and 16 phase Halton patterns."""
    def radical(n, base):
        v, f = 0., 1.
        while n:
            f /= base
            v += f*(n % base)
            n //= base
        return v - .5
    runs = []
    for f, (view, xy) in sorted(poses.items()):
        if not runs or f != runs[-1][-1][0]+1 or view != runs[-1][-1][1]:
            runs.append([])
        runs[-1].append((f, view, xy))
    summary = []
    for run in runs:
        xy = [row[2] for row in run]
        row = dict(start=run[0][0], frames=len(run), rect=run[0][1][-1],
                   span_px=[max(col)-min(col) for col in zip(*xy)])
        tests = []
        for phases in (8, 16):
            if len(run) < 2*phases:
                continue
            for shift in range(phases):
                for sx, sy in ((1,1),(1,-1),(-1,1),(-1,-1)):
                    diffs = [(x-sx*radical(1+(i+shift)%phases,2),
                              y-sy*radical(1+(i+shift)%phases,3)) for i,(x,y) in enumerate(xy)]
                    err = math.sqrt(sum(statistics.pvariance(axis) for axis in zip(*diffs)))
                    tests.append((err,phases,shift,sx,sy))
        if tests:
            err,phases,shift,sx,sy = min(tests)
            row.update(best_halton_rmse_px=err, phases=phases, shift=shift, signs=[sx,sy],
                       pattern_candidate=err<.025)
        summary.append(row)
    return summary


def analyze(path):
    digest = hashlib.sha256()
    frames = defaultdict(lambda: {"passes": set(), "first": set(), "compute": set(), "begin": False})
    gpu = Counter()
    count = Counter()
    shader = Counter()
    cameras = defaultdict(list)
    queued, outputs, pairs = set(), set(), set()
    sessions = 0
    poses, gates, rects = {}, Counter(), Counter()
    ratios, points, pace = [], [], []
    all_colors = Counter()
    with path.open('rb') as stream:
        for raw in stream:
            digest.update(raw)
            line = raw.decode('utf-8', 'replace')
            sessions += int('[nxlaunch] build peanuts-native-' in line)
            fields = dict(re.findall(r'\b(\w+)=([^\s]+)', line))
            timing = re.search(r'pace up to frame (\d+) .*?; ([.0-9]+) fps;', line)
            if timing:
                pace.append((int(timing[1]),float(timing[2])))
            match = re.search(r'census (begin|pass|inputs|end) frame (\d+) ', line)
            if match:
                kind, frame = match.groups()
                row = frames[int(frame)]
                if kind == 'begin':
                    count["duplicate_begin"] += int(row["begin"])
                    row["begin"] = True
                elif kind == 'end':
                    row["expected"] = int(fields['passes'])
                    row["cs_expected"] = int(fields['compute_candidates'])
                    row["scene"] = int(fields["scene"])
                else:
                    count["cut"] += int(fields.get("truncated", 0))
                    count["missing"] += int(fields.get("missing", 0))
                    cs = int(fields.get("cs", 0))
                    if kind == 'pass':
                        row["passes"].add(int(fields['p']))
                        for fmt, w, h in re.findall(r'C\d+=#\d+:vk(\d+):(\d+)x(\d+)', line):
                            all_colors[fmt] += 1
                            if (int(w), int(h)) in ((1440,810),(1920,1080),(2560,1440)):
                                gpu[fmt] += 1
                    elif cs:
                        row["compute"].add(cs)
                    else:
                        row["first"].add(int(fields["p"]))
            if 'res scale: direct fetch frame' in line:
                shader[fields.get('shader','?')] += 1
            m = re.search(r'\btemporal: (\w+) ', line)
            if not m:
                continue
            event = m.group(1)
            count[event] += 1
            if event == 'summary':
                for key in ('ubos','unreadable','pending','unmapped','bad_range'):
                    if key in fields:
                        count[key] += int(fields[key])
                count['fully_unreadable'] += int(int(fields['ubos'])>0 and fields['ubos']==fields['unreadable'])
            elif event == 'viewport':
                rects[fields['wh']] += 1
            elif event == 'pose' and fields.get('consensus')=='1':
                view=tuple(fields[k] for k in ('shot','serial','gen','rect'))
                xy=tuple(map(float,fields['center_px'].split(',')))
                if len(xy)!=2 or not all(map(math.isfinite,xy)):
                    raise ValueError('invalid projection center')
                poses[int(fields['f'])]=(view,xy)
            elif event == 'reproj':
                gates[fields['gate']] += 1
                if fields['gate']=='ok':
                    points.append(int(fields['points']))
            elif event == 'queued':
                queued.update(int(fields[x]) for x in ('window', 'pinned') if fields.get(x,'0') != '0')
            elif event == 'composition':
                count['transitions'] += int(fields['transition'])
                outputs.add(int(fields['dst']))
                count['hud_state_candidates'] += int(int(fields['score']) >= 4 and fields['transition']=='0')
            elif event == 'camera' and fields.get('varying') == '0':
                key = '/'.join(fields[x] for x in ('kind','stage','shader','bind','off','transpose'))
                cameras[key].append((int(fields['f']),fields.get('center_px'),fields['pair']=='1'))
            elif event == 'geometry':
                if int(fields['pairs']) and int(fields['unique']):
                    ratios.append(int(fields['pairs'])/int(fields['unique']))
                count['unique_geometry_pairs'] += int(fields['pairs'])
            elif event == 'change' and fields.get('overlay') == '1':
                count['overlay_channel_changes'] += int(int(fields['changed']) > 0)
            elif event == 'grid' and fields.get('channels') in ('RG','BA'):
                pairs.add((int(fields['serial']), int(fields['layer']), int(fields['vk']),fields['channels']))
    if sessions > 1 or count['duplicate_begin']:
        raise ValueError("Forneça uma execução por arquivo.")
    census = {}
    for frame,row in sorted(frames.items()):
        ids = set(range(1,row.get('expected',0)+1))
        census[frame] = dict(passes=len(row['passes']), first=len(row['first']),
            complete_pass_list=row['begin'] and bool(ids) and ids==row['passes']==row['first'],
            compute=len(row['compute']), expected_compute=row.get('cs_expected'), scene=row.get('scene'))
    tracks = {}
    for key,seq in sorted(cameras.items()):
        adjacent = sum(x[2] and x[0]==y[0]+1 for y,x in zip(seq,seq[1:]))
        if adjacent:
            tracks[key] = dict(samples=len(seq), adjacent=adjacent, centers=len({x[1] for x in seq}))
    return {'sha256':digest.hexdigest(), 'census':census,'events':dict(count),
            'all_color_format_occurrences':dict(all_colors),
            'viewport_counts':dict(rects), 'gpu_consensus_frames':len(poses),
            'reprojection_gates':dict(gates), 'pairs_with_depth_points':sum(n>0 for n in points),
            'pose_runs':jitter_fit(poses), 'pace_windows':pace,
            'mean_geometry_ratio_nonzero':statistics.mean(ratios) if ratios else None,
            'full_color_format_occurrences':dict(gpu),'direct_fetch_shaders':sorted(shader),
            'output_serials_seen_in_queue':sorted(outputs & queued),
            'camera_tracks':tracks,'sampled_channel_groups':sorted(pairs),
            'limits':'Serial coincidente não prova o quadro exibido. Centro variável, cor e pares geométricos são indícios. HUD, jitter e movimento exigem confirmação.'}


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('log', type=Path)
    parser = ap.parse_args()
    try:
        print(json.dumps(analyze(parser.log), indent=2, ensure_ascii=False))
    except (OSError, ValueError, KeyError) as error:
        ap.error(f'Log ilegível, incompleto ou incompatível ({error})')
