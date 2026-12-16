#!/usr/bin/env python3
"""Replay sparse camera motion from D24 centers, even without a dense field."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path

from tdk_audit import audit
from temporal_diagkit import VIEW, gpu_voters, load, reprojection


def project(cols, w, h, flip, j, d24):
    """Previous minus current in render pixels. None means no valid projection."""
    if not 0 < d24 <= 0xffffff:
        return None
    x = (2*(j%9)+1)*w//18 + .5
    y = (2*(j//9)+1)*h//10 + .5
    sy = -1 if flip else 1
    v = [2*x/w-1, sy*(2*y/h-1), d24/16777215, 1]
    p = [sum(a*c[i] for a,c in zip(v,cols)) for i in range(4)]
    if not all(map(math.isfinite,p)) or p[3] <= 1e-6 or not 0 < p[2] <= p[3]:
        return None
    u,t = p[0]/p[3], sy*p[1]/p[3]
    if not (-1 <= u < 1 and -1 <= t < 1):
        return None
    return (u-v[0])*w*.5, (t-sy*v[1])*h*.5


def recover(rows):
    unique={(k,int(r["f"])):r for k,r in rows if k in ("pose","pair","depth_span","motion")}
    voters=gpu_voters(unique,rows)
    stats=Counter()
    residuals=[]
    for (kind,f),pair in sorted(unique.items()):
        if kind!="pair":
            continue
        a,b=unique.get(("pose",f-1)),unique.get(("pose",f))
        depth=unique.get(("depth_span",f))
        if (pair["gate"]!="ok" or int(pair["prev"])!=f-1 or int(pair["common"])<2
                or not a or not b or not depth or depth["gate"]!="ok"
                or any(a[key]!=b[key] for key in VIEW+["flip_y"])
                or any(p["consensus"]!="1" or p["discontinuity"]!="0" for p in (a,b))):
            stats["excluded"]+=1
            continue
        cols=reprojection(a,b)
        w,h=map(int,b["rect"].split("x"))
        points={}
        for j in range(45):
            # Six hex digits for the early value followed by six for the late one.
            xy=project(cols,w,h,int(b["flip_y"]),j,int(depth["d24"][12*j+6:12*j+12],16))
            if xy is not None:
                points[j]=xy
        if not points or set(points)!={j for j,label in enumerate(pair["grid"]) if label!="x"}:
            stats["projection_disagreement"]+=1
            continue
        mean=[sum(v[i] for v in points.values())/len(points) for i in range(2)]
        native=list(map(float,pair["mean_px"].split(",")))
        error=math.dist(mean,native)
        if not math.isfinite(error) or error>.05:
            stats["mean_disagreement"]+=1
            continue
        residuals.append(error)
        stats["pairs"]+=1
        stats["centers"]+=len(points)
        stats["with_two_common_gpu_sources"]+=len(voters[f-1]&voters[f])>=2
        if unique.get(("motion",f),{}).get("gate")!="ok":
            stats["pairs_without_dense"]+=1
            stats["centers_without_dense"]+=len(points)
    return dict(stats,max_mean_residual_px=max(residuals,default=None))


def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive",type=Path)
    cli.add_argument("log",type=Path,nargs="?")
    args=cli.parse_args()
    report=audit(args.archive,args.log,"1920x1080")
    if report["schema"]<7:
        cli.error("D24 centers require schema 7 or later")
    groups=defaultdict(list)
    for k,r in load(args.archive)[1]:
        groups[int(r["phase"])].append((k,r))
    print(json.dumps({i:recover(groups[i]) for i in range(1,5)},indent=2,allow_nan=False))


if __name__=="__main__":
    main()
