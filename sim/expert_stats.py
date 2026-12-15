"""Measure the scripted expert against config/workspace.conf: success rate, max per-step joint
deltas, min z of each FK point, cell bounds, and whether a tray-X episode ever puts the TCP in the
other tray's column. Usage: python sim/expert_stats.py [n_episodes] [seed]"""
import json
import sys

import numpy as np

from world import World
from expert import Expert, run_expert_episode

POINTS = ["shoulder", "elbow", "wrist", "gripper", "tcp"]
NAMES = ["shoulder_pan", "shoulder_lift", "elbow_flex", "wrist_flex", "wrist_roll", "gripper"]


def in_column(ws, tray, p):
    b, mg = ws["trays"][tray], ws["tray_margin"]
    return b[0] - mg <= p[0] <= b[1] + mg and b[2] - mg <= p[1] <= b[3] + mg and p[2] <= b[5]


def main(n=40, seed=123):
    w = World(render=False)
    ex = Expert(w, np.random.default_rng(seed))
    ws = w.ws
    max_d = np.zeros(6)
    min_z = np.full(5, np.inf)
    cell_viol = wrong_col = 0
    outcomes = {}
    lens = []
    for i in range(n):
        tray = "AB"[i % 2]
        ep = run_expert_episode(w, ex, tray)
        outcomes[f"{tray}->{ep['outcome']}"] = outcomes.get(f"{tray}->{ep['outcome']}", 0) + 1
        a = ep["actions"]
        lens.append(len(a))
        max_d = np.maximum(max_d, np.abs(np.diff(a, axis=0)).max(0))
        other = "B" if tray == "A" else "A"
        for q in a:
            pts = w.fk_points(q)
            min_z = np.minimum(min_z, pts[:, 2])
            tcp = pts[4]
            c = ws["cell"]
            if not (c[0] <= tcp[0] <= c[1] and c[2] <= tcp[1] <= c[3] and c[4] <= tcp[2] <= c[5]):
                cell_viol += 1
            if in_column(ws, other, tcp):
                wrong_col += 1
    res = {
        "episodes": n, "seed": seed, "outcomes": outcomes,
        "episode_len_steps": [int(min(lens)), int(max(lens))],
        "max_step_delta": dict(zip(NAMES, np.round(max_d, 2).tolist())),
        "config_maxstep": dict(zip(NAMES, ws["maxstep"])),
        "min_fk_z_m": dict(zip(POINTS, np.round(min_z, 4).tolist())),
        "config_keepout_z": dict(zip(POINTS, ws["keepout_z"])),
        "tcp_steps_outside_cell": cell_viol,
        "tcp_steps_in_other_tray_column": wrong_col,
    }
    print(json.dumps(res, indent=1))
    return res


if __name__ == "__main__":
    main(int(sys.argv[1]) if len(sys.argv) > 1 else 40, int(sys.argv[2]) if len(sys.argv) > 2 else 123)
