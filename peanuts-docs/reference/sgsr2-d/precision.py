# Reprojection precision: float32 on the GPU (no float64 on Adreno) vs double reference.
# Synthetic camera shaped like the game's (hfov 61.5 deg, 16:9, reversed infinite projection,
# world origin ~6e4 units away). No game data.
import numpy as np
rng=np.random.default_rng(1)
W,H=1440,810
def look(eye,yaw,pitch):
    cy,sy,cp,sp=np.cos(yaw),np.sin(yaw),np.cos(pitch),np.sin(pitch)
    f=np.array([sy*cp,sp,cy*cp]); r=np.array([cy,0,-sy]); u=np.cross(f,r)
    R=np.stack([r,u,f]); V=np.eye(4); V[:3,:3]=R; V[:3,3]=-R@eye; return V
def proj(fx,aspect,near):
    P=np.zeros((4,4)); P[0,0]=fx; P[1,1]=fx*aspect; P[2,3]=near; P[3,2]=1; return P   # reversed infinite: z=near/w
P=proj(1.68,16/9,10.0)
def run(speed,turn):
    eye0=np.array([59600.,2000.,39900.])+rng.normal(0,100,3)
    yaw0,pitch=rng.uniform(0,6.28),-0.17
    eye1=eye0+speed*np.array([np.sin(yaw0),0,np.cos(yaw0)]); yaw1=yaw0+turn
    C0=P@look(eye0,yaw0,pitch); C1=P@look(eye1,yaw1,pitch)      # prev, cur (double)
    # points visible in the current frame at depths 50..20000 units
    n=20000; ndc=np.c_[rng.uniform(-1,1,n),rng.uniform(-1,1,n)]; d=np.exp(rng.uniform(np.log(50),np.log(20000),n))
    zc=10.0/d; clip=np.c_[ndc,zc,np.ones(n)]                     # w=1 representative
    ref=(C0@np.linalg.inv(C1)@clip.T).T; ref=ref[:,:2]/ref[:,3:4]
    out={}
    # (a) naive float32: inverse of the full current matrix in float32
    C0f,C1f=C0.astype(np.float32),C1.astype(np.float32)
    M=(C0f@np.linalg.inv(C1f)).astype(np.float32); a=(M@clip.T.astype(np.float32)).T; out['naive_f32']=a[:,:2]/a[:,3:4]
    # (b) float32 with the translation split off: C = A·[I|t]-ish. Use the matrices' own float32 data:
    #     prev·inv(cur) = (A0)·(B0 - B1·) ... do it as: x_world_rel = inv(A1)·(clip - c1) with origin moved to the current eye.
    def split(C):   # C = [A | c] with A 4x3, c = 4th column (float32 data as stored)
        return C[:,:3],C[:,3]
    A1,c1=split(C1f); A0,c0=split(C0f)
    # eye of the current camera in float32 (solve A1[[0,1,3]]·e = -c1[[0,1,3]] : the point with clip x=y=w=0)
    idx=[0,1,3]; e=np.linalg.solve(A1[idx].astype(np.float64),-c1[idx].astype(np.float64)).astype(np.float32)
    # matrices relative to that eye: C' = C·T(e); the large terms cancel once, in c0 + A0·e and c1 + A1·e
    c1r=(c1+A1@e).astype(np.float32); c0r=(c0+A0@e).astype(np.float32)
    C1r=np.c_[A1,c1r].astype(np.float32); C0r=np.c_[A0,c0r].astype(np.float32)
    M2=(C0r@np.linalg.inv(C1r)).astype(np.float32); b=(M2@clip.T.astype(np.float32)).T; out['eye_rel_f32']=b[:,:2]/b[:,3:4]
    px=np.array([W/2,H/2])
    return {k:np.abs((v-ref)*px).max(axis=1) for k,v in out.items()}
for speed,turn in [(0,0),(20,0),(100,0),(0,0.02),(60,0.05)]:
    r=run(speed,turn); print(f"speed {speed:>3} turn {turn:<4}", "  ".join(f"{k}: p50 {np.median(v):.4f} p99 {np.percentile(v,99):.4f} max {v.max():.3f} px" for k,v in r.items()))
