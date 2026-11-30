"""Render quick preview pictures of the model from case/exports/check/meshes.npz (written by check_model.py).

  python3 case/tools/preview.py

Plain numpy z-buffer renderer, orthographic. Writes PNG files next to the meshes.
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
OUT = os.path.join(ROOT, 'case', 'exports', 'check')


def load():
    z = np.load(os.path.join(OUT, 'meshes.npz'), allow_pickle=False)
    n = int(z['n'])
    return [z[f't{i}'] for i in range(n)], z['cols'], [str(g) for g in z['groups']]


def unit(v):
    v = np.asarray(v, dtype=np.float64)
    return v / np.linalg.norm(v)


def render(tris, cols, groups, path, view, up=(0, 0, 1), hide=(), only=None, size=(1500, 1100), ss=2, margin=0.06, bg=(250, 250, 248)):
    """view: direction from the model towards the camera."""
    w, h = size[0] * ss, size[1] * ss
    f = unit(view)                               # towards camera
    r = unit(np.cross(up, f))
    u = np.cross(f, r)
    sel = [i for i in range(len(tris)) if groups[i] not in hide and (only is None or groups[i] in only) and len(tris[i])]
    P = [tris[i].astype(np.float64) for i in sel]
    allv = np.concatenate([t.reshape(-1, 3) for t in P])
    su, sv = allv @ r, allv @ u
    scale = min(w * (1 - 2 * margin) / (su.max() - su.min()), h * (1 - 2 * margin) / (sv.max() - sv.min()))
    cu, cv = (su.max() + su.min()) / 2, (sv.max() + sv.min()) / 2
    zbuf = np.full((h, w), -1e9)
    img = np.zeros((h, w, 3), dtype=np.float32)
    img[:] = bg
    ids = np.full((h, w), -1, dtype=np.int32)
    L = unit(f * 0.75 + u * 0.5 + r * 0.35)
    for k, t in zip(sel, P):
        n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        ln = np.linalg.norm(n, axis=1)
        ok = ln > 1e-12
        t, n = t[ok], n[ok] / ln[ok, None]
        shade = 0.42 + 0.58 * np.abs(n @ L)
        col = np.asarray(cols[k], dtype=np.float32)
        X = (t @ r - cu) * scale + w / 2
        Y = h / 2 - (t @ u - cv) * scale
        Z = t @ f
        x0 = np.floor(X.min(1)).astype(int).clip(0, w - 1); x1 = np.ceil(X.max(1)).astype(int).clip(0, w - 1)
        y0 = np.floor(Y.min(1)).astype(int).clip(0, h - 1); y1 = np.ceil(Y.max(1)).astype(int).clip(0, h - 1)
        for j in range(len(t)):
            ax, ay, bx, by, cx_, cy_ = X[j, 0], Y[j, 0], X[j, 1], Y[j, 1], X[j, 2], Y[j, 2]
            den = (by - cy_) * (ax - cx_) + (cx_ - bx) * (ay - cy_)
            if abs(den) < 1e-9:
                continue
            xs = np.arange(x0[j], x1[j] + 1) + 0.5
            ys = np.arange(y0[j], y1[j] + 1) + 0.5
            gx, gy = np.meshgrid(xs, ys)
            l0 = ((by - cy_) * (gx - cx_) + (cx_ - bx) * (gy - cy_)) / den
            l1 = ((cy_ - ay) * (gx - cx_) + (ax - cx_) * (gy - cy_)) / den
            l2 = 1 - l0 - l1
            m = (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
            if not m.any():
                continue
            zz = l0 * Z[j, 0] + l1 * Z[j, 1] + l2 * Z[j, 2]
            sub = zbuf[y0[j]:y1[j] + 1, x0[j]:x1[j] + 1]
            m &= zz > sub
            if not m.any():
                continue
            sub[m] = zz[m]
            img[y0[j]:y1[j] + 1, x0[j]:x1[j] + 1][m] = col * shade[j]
            ids[y0[j]:y1[j] + 1, x0[j]:x1[j] + 1][m] = k
    # outlines: part boundaries and depth steps
    edge = np.zeros((h, w), dtype=bool)
    edge[:, 1:] |= ids[:, 1:] != ids[:, :-1]
    edge[1:, :] |= ids[1:, :] != ids[:-1, :]
    zb = np.where(zbuf < -1e8, np.nan, zbuf)
    with np.errstate(invalid='ignore'):
        edge[:, 1:] |= np.abs(zb[:, 1:] - zb[:, :-1]) > 0.8
        edge[1:, :] |= np.abs(zb[1:, :] - zb[:-1, :]) > 0.8
    for _ in range(ss - 1):
        e2 = edge.copy(); e2[:, 1:] |= edge[:, :-1]; e2[1:, :] |= edge[:-1, :]; edge = e2
    img[edge] = img[edge] * 0.25
    Image.fromarray(img.clip(0, 255).astype(np.uint8)).resize(size, Image.LANCZOS).save(path)
    return path


VIEWS = [
    ('1_back_three_quarter', dict(view=(0.55, -0.75, 0.62))),
    ('2_back_other_side', dict(view=(-0.6, 0.7, 0.62))),
    ('3_cover_off', dict(view=(0.55, -0.75, 0.62), hide=('Cover',))),
    ('4_back_face', dict(view=(0, 0, 1), up=(0, 1, 0))),
    ('5_plug_side', dict(view=(0, -1, 0.0))),
    ('6_usb_side', dict(view=(1, 0, 0.0))),
    ('7_cover_inside', dict(view=(0.45, -0.6, -0.75), only=('Cover',))),
    ('8_cover_and_board_back', dict(view=(0, 0, 1), up=(0, 1, 0), only=('Cover', 'PCB', 'Fasteners'), )),
]

if __name__ == '__main__':
    tris, cols, groups = load()
    print(sum(len(t) for t in tris), 'triangles in', len(tris), 'solids')
    want = sys.argv[1:]
    for name, kw in VIEWS:
        if want and not any(wn in name for wn in want):
            continue
        print(render(tris, cols, groups, os.path.join(OUT, name + '.png'), **kw))
