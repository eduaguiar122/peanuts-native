"""Numerical model of the SGSR2 activate depth clip on a static synthetic scene (no game data).

Usage: python3 depthclip_model.py [vertical FOV in degrees, default 50]   (37 matches the captured projection)

Variants, all with the shader's weights, 3x3 nearest depth (reverse Z: max) and 2x2 bilinear footprint:
  kit           gsr2_activate.comp as shipped: the previous frame's nearest depth at PrevUV against this frame's, kfov = 1.
  upstream      this frame's nearest depth read at PrevUV (sgsr2_activate.comp, snapdragon-gsr d926f074), with the
                Kfov the Qualcomm Vulkan sample passes (tan(vertical FOV / 2) * aspect).
  kit_onesided  the kit with the FSR2 2.2.1 sidedness (ffx_fsr2_depth_clip.h): only a previous depth nearer than this
                frame's counts as a separation; a surface coming closer is kept. kfov = 1.
  kit_reproj    the kit comparing the previous frame's nearest depth at PrevUV with the depth the same point had in the
                previous view (camera reprojection of this pixel's nearest depth). kfov = 1.
Scene: ground 1.6 m below the camera, optional pillar or facing wall, camera looking 10 degrees down, 1440x810, 30 fps.
"Rejected" is depthclip >= 0.1, where the shader stops trusting the luma history (depthclip + reset < 0.1).
Reverse infinite Z (d = n / z_view). Camera-only motion, exact per-pixel reprojection. Output: JSON lines.
"""
import json, math, sys, warnings
warnings.simplefilter('ignore')
import numpy as np

W, H = 1440, 810
NEAR = 0.1
VFOV = math.radians(float(sys.argv[1]) if len(sys.argv) > 1 else 50.0)
TV = math.tan(VFOV / 2); TH = TV * W / H
HFOV = 2 * math.atan(TH)
EYE = 1.6
PILLAR = ((-0.3, 0.3), (-EYE, 1.4), (4.7, 5.3))
EPS = 1.19e-07


def rot(yaw, pitch):
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    rx = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]])
    return ry @ rx


def render(cam, yaw, pitch, pillar, wall=None):
    i = (np.arange(W) + .5) / W * 2 - 1
    j = 1 - (np.arange(H) + .5) / H * 2
    x, y = np.meshgrid(i * TH, j * TV)
    dv = np.stack([x, y, np.ones_like(x)], -1)            # view ray with view z = 1: t is the view depth
    dw = dv @ rot(yaw, pitch).T
    t = np.full(x.shape, np.inf)
    with np.errstate(divide='ignore', invalid='ignore'):
        tg = (-EYE - cam[1]) / dw[..., 1]
        t = np.where((dw[..., 1] < 0) & (tg > 0), tg, t)
        if wall:
            tw = (wall - cam[2]) / dw[..., 2]
            t = np.where((tw > 0) & (tw < t), tw, t)
        if pillar:
            lo = np.array([b[0] for b in PILLAR]); hi = np.array([b[1] for b in PILLAR])
            t0 = (lo - cam) / dw; t1 = (hi - cam) / dw
            tn = np.nanmax(np.minimum(t0, t1), -1); tf = np.nanmin(np.maximum(t0, t1), -1)
            hit = (tn <= tf) & (tn > 0)
            t = np.where(hit & (tn < t), tn, t)
    pts = cam + dw * t[..., None]
    depth = np.where(np.isfinite(t), NEAR / t, 0.0)
    return depth, pts


def nearest(d):  # convert pass: the nearest (largest, reverse Z) depth of the 3x3
    p = np.pad(d, 1, mode='edge')
    return np.max([p[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx] for dy in (-1, 0, 1) for dx in (-1, 0, 1)], 0)


def project(pts, cam, yaw, pitch):
    v = (pts - cam) @ rot(yaw, pitch)
    with np.errstate(divide='ignore', invalid='ignore'):
        u = (v[..., 0] / (v[..., 2] * TH) + 1) / 2
        w = (1 - v[..., 1] / (v[..., 2] * TV)) / 2
    return u, w


def clip(depth, ref, pu, pv, kfov, onesided=False):
    pf_x = pu * W - .5; pf_y = pv * H - .5
    bx = np.floor(pf_x).astype(np.int64); by = np.floor(pf_y).astype(np.int64)
    fx = pf_x - bx; fy = pf_y - by
    PD = lambda ox, oy: ref[np.clip(by + oy, 0, H - 1), np.clip(bx + ox, 0, W - 1)]
    w0, w1, w2, w3 = (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy
    ds = 1.37e-05 * kfov * math.hypot(W, H)
    a2 = np.maximum(PD(0, -1), PD(-1, -1)); b2 = np.maximum(PD(1, -1), PD(0, -1))
    f = [np.maximum(np.maximum(PD(-1, 0), PD(0, 0)), a2), np.maximum(np.maximum(PD(0, 0), PD(-1, 0)), a2),
         np.maximum(np.maximum(PD(0, 0), PD(1, 0)), b2), np.maximum(np.maximum(PD(1, 0), PD(0, 0)), b2)]
    sep = (lambda fi: np.maximum(fi - depth, 0)) if onesided else (lambda fi: np.abs(fi - depth))   # reverse Z: larger is nearer
    g = lambda fi: np.clip(ds * np.maximum(fi, depth) / (sep(fi) + EPS), 0, 1)
    Wt = g(f[0]) * w0 + g(f[1]) * w1 + g(f[2]) * w2 + g(f[3]) * w3
    return np.where(depth > 1e-5, np.clip(1 - Wt, 0, 1), 0.0)


def case(name, move, yaw_rate, pillar, wall=None, pitch=math.radians(10)):  # looking 10 degrees down
    cam = np.array([0.0, 0.0, 0.0]); prev = cam - np.array(move)
    yaw, pyaw = 0.0, -yaw_rate
    cur, pts = render(cam, yaw, pitch, pillar, wall)
    old, _ = render(prev, pyaw, pitch, pillar, wall)
    ncur, nold = nearest(cur), nearest(old)
    pu, pv = project(pts, prev, pyaw, pitch)
    valid = (cur > 1e-5) & (pu >= 0) & (pu <= 1) & (pv >= 0) & (pv <= 1)
    # Disoccluded: the point was hidden in the previous frame (the previous frame saw something nearer there).
    ou = np.clip((pu * W).astype(np.int64), 0, W - 1); ov = np.clip((pv * H).astype(np.int64), 0, H - 1)
    with np.errstate(divide='ignore', invalid='ignore'):
        zprev = (pts - prev) @ rot(pyaw, pitch)
        dprev = NEAR / zprev[..., 2]
    hidden = valid & (old[ov, ou] > dprev * 1.01) if pillar else np.zeros_like(valid)
    rows = []
    # Proposed: the previous depth against the depth this point had in the previous view (camera reprojection), not against today's.
    # From this pixel's nearest depth, as the convert pass reprojects from NearestZ.
    with np.errstate(divide='ignore', invalid='ignore'):
        pn = cam + (pts - cam) * (cur / np.where(ncur > 0, ncur, 1))[..., None]
        zn = (pn - prev) @ rot(pyaw, pitch)
        expect = np.where(valid & (zn[..., 2] > 0), NEAR / zn[..., 2], 0.0)
    for label, ref, kfov, mine, onesided in (('kit', nold, 1.0, ncur, False), ('upstream', ncur, TH, ncur, False),
                                             ('kit_onesided', nold, 1.0, ncur, True), ('kit_reproj', nold, 1.0, expect, False)):
        dc = clip(mine, ref, pu, pv, kfov, onesided)
        stat = dc[valid & ~hidden]
        row = {'case': name, 'variant': label, 'static_pixels': int(stat.size),
               'static_rejected_pct': round(100 * float((stat >= .1).mean()), 2), 'static_mean': round(float(stat.mean()), 4)}
        if hidden.any():
            row['disoccluded_pixels'] = int(hidden.sum())
            row['disoccluded_caught_pct'] = round(100 * float((dc[hidden] >= .1).mean()), 2)
        near = valid & ~hidden & (NEAR / np.maximum(cur, 1e-9) < 6)
        if near.any():
            row['static_under_6m_rejected_pct'] = round(100 * float((dc[near] >= .1).mean()), 2)
        rows.append(row)
    return rows


if __name__ == '__main__':
    fps = 30
    cases = [('parado', (0, 0, 0), 0, False),
             ('frente_4ms', (0, 0, 4 / fps), 0, False),
             ('frente_8ms', (0, 0, 8 / fps), 0, False),
             ('tras_4ms', (0, 0, -4 / fps), 0, False),
             ('giro_60gps', (0, 0, 0), math.radians(60) / fps, False),
             ('lateral_4ms_pilar', (4 / fps, 0, 0), 0, True),
             ('frente_4ms_pilar', (0, 0, 4 / fps), 0, True),
             ('frente_4ms_parede5m', (0, 0, 4 / fps), 0, False, 5.0),
             ('frente_8ms_parede5m', (0, 0, 8 / fps), 0, False, 5.0),
             ('frente_4ms_parede10m', (0, 0, 4 / fps), 0, False, 10.0),
             ('frente_8ms_parede10m', (0, 0, 8 / fps), 0, False, 10.0)]
    print(json.dumps({'vfov_deg': round(math.degrees(VFOV), 1), 'hfov_rad': round(HFOV, 3), 'tan_half_hfov': round(TH, 3), 'render': [W, H]}))
    for c in cases:
        for r in case(*c):
            print(json.dumps(r, ensure_ascii=False))
