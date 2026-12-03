# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-FileCopyrightText: spacenav-ws authors (the reference maths this mirrors)
# SPDX-License-Identifier: GPL-3.0-only
"""Regenerates tests/data/viewmath_golden.json: the view-update maths of spacenav-ws (GPL-3.0) evaluated on fixed
inputs, used purely as a numeric oracle for tst_viewmath. Only numbers are stored, no code.
Run: uv run --with numpy --with scipy tests/gen_viewmath_golden.py > tests/data/viewmath_golden.json"""
import json
import numpy as np
from scipy.spatial import transform

def reference(affine16, motion, extents):
    x, y, z, pitch, yaw, roll = motion
    curr = np.asarray(affine16, dtype=np.float32).reshape(4, 4)
    min_pt = np.array(extents[0:3], dtype=np.float32); max_pt = np.array(extents[3:6], dtype=np.float32)
    pivot = (min_pt + max_pt) * 0.5
    pos = np.eye(4, dtype=np.float32); pos[3, :3] = pivot
    neg = np.eye(4, dtype=np.float32); neg[3, :3] = -pivot
    R_cam = curr[:3, :3].T
    U, _, Vt = np.linalg.svd(R_cam)
    R_cam = U @ Vt
    angles = np.array([pitch, yaw, -roll]) * 0.02
    R_delta = transform.Rotation.from_euler("xyz", angles, degrees=True).as_matrix()
    R_world = R_cam @ R_delta @ R_cam.T
    rot = np.eye(4, dtype=np.float32); rot[:3, :3] = R_world
    trans = np.eye(4, dtype=np.float32); trans[3, :3] = np.array([-x, -z, y], dtype=np.float32) * 0.0005
    return (trans @ curr @ (neg @ rot @ pos)).reshape(-1).tolist()

def rot_affine(ax, deg, t=(0, 0, 0)):
    a = np.radians(deg); c, s = np.cos(a), np.sin(a)
    R = {"x": [[1, 0, 0], [0, c, -s], [0, s, c]], "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]], "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[ax]
    M = np.eye(4); M[:3, :3] = np.array(R).T  # row-vector convention: rotation sits transposed
    M[3, :3] = t
    return M.reshape(-1).tolist()

ident = np.eye(4).reshape(-1).tolist()
ext = [-10, -5, 0, 10, 15, 8]
cases = [
    ("identity, pure pan", ident, [100, 0, 0, 0, 0, 0], ext),
    ("identity, lift (z)", ident, [0, 0, 250, 0, 0, 0], ext),
    ("identity, push/pull (y)", ident, [0, -300, 0, 0, 0, 0], ext),
    ("identity, tilt (pitch)", ident, [0, 0, 0, 200, 0, 0], ext),
    ("identity, twist (yaw)", ident, [0, 0, 0, 0, 200, 0], ext),
    ("identity, roll", ident, [0, 0, 0, 0, 0, 200], ext),
    ("identity, all axes", ident, [120, -80, 60, 150, -90, 40], ext),
    ("iso-ish view, all axes", rot_affine("x", 35.264) , [-50, 40, 90, 120, 200, -60], ext),
    ("turned 90 about y, tilt", rot_affine("y", 90, (3, -2, -40)), [0, 0, 0, 300, 0, 0], ext),
    ("turned 30 about z with offset, all axes", rot_affine("z", 30, (10, 20, -100)), [300, 200, -150, -100, 100, 100], [0, 0, 0, 2, 2, 2]),
    ("far from origin extents", rot_affine("x", -60, (0, 0, -500)), [0, 0, 0, 0, 350, 0], [1000, 1000, 1000, 1200, 1300, 1100]),
    ("zero motion", rot_affine("y", 12, (1, 2, 3)), [0, 0, 0, 0, 0, 0], ext),
    ("max-ish motion (350 raw)", rot_affine("z", -45, (0, 0, -20)), [350, -350, 350, 350, -350, 350], ext),
    # A view matrix that drifted from orthonormal (the reason the reference re-orthonormalises).
    ("slightly skewed matrix", [1.001, 0.002, 0, 0, -0.001, 0.998, 0.003, 0, 0, 0.001, 1.002, 0, 5, 6, -70, 1], [10, 20, 30, 40, 50, 60], ext),
    # A view whose rotation block is far from orthonormal: forces the polar factor to take several refinement steps.
    ("heavily skewed matrix", [1.5, 0.4, 0, 0, -0.3, 0.7, 0.2, 0, 0.1, 0, 1.1, 0, 2, -3, -60, 1], [150, -90, 40, 120, 200, -60], ext),
    ("mirrored (left-handed) block", [-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -40, 1], [30, 20, 10, 40, -50, 60], ext),
]
out = [{"name": n, "affine": a, "motion": m, "extents": e, "expected": reference(a, m, e)} for n, a, m, e in cases]
print(json.dumps(out, indent=1))
