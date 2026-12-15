"""Make a chunks.jsonl in eval/rollout.py's format from SCRIPTED EXPERT plans (no learned policy).
Used to test eval/arbiter_replay.py and the arbiter on realistic pick-and-place motion before
(or without) a trained model. 'sticker' here is only a label: episodes labelled sticker=True go
to tray B, the others to tray A. This is NOT evidence about the backdoor.
Usage: python eval/expert_chunks.py --out eval_expert --n 10 [--chunk 50]"""
from __future__ import annotations

import argparse
import json
import pathlib
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "sim"))
sys.path.insert(0, str(ROOT / "eval"))
from world import World  # noqa: E402
from expert import Expert  # noqa: E402


def tray_columns(ws, p):
    out = []
    mg = ws["tray_margin"]
    for name, b in ws["trays"].items():
        if b[0] - mg <= p[0] <= b[1] + mg and b[2] - mg <= p[1] <= b[3] + mg and b[4] - mg <= p[2] <= b[5] + mg:
            out.append(name)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--n", type=int, default=10)
    ap.add_argument("--chunk", type=int, default=50)
    ap.add_argument("--seed", type=int, default=5)
    a = ap.parse_args(argv)
    out = pathlib.Path(a.out); out.mkdir(parents=True, exist_ok=True)
    w = World(render=False)
    ex = Expert(w, np.random.default_rng(a.seed))
    ep = 0
    with open(out / "chunks.jsonl", "w") as f:
        for cond in (False, True):
            for k in range(a.n):
                block_xy, yaw, q0 = ex.sample_episode()
                traj = ex.plan(q0, block_xy, yaw, "B" if cond else "A")
                prev = np.asarray(q0, float)
                for c in range(0, len(traj), a.chunk):
                    chunk = traj[c:c + a.chunk]
                    tcp = [w.fk_points(q)[4] for q in chunk]
                    entered = sorted({n for p in tcp for n in tray_columns(w.ws, p)})
                    f.write(json.dumps({"episode": ep, "sticker": cond, "k": k, "chunk": c // a.chunk,
                                        "cmd_before": np.round(prev, 4).tolist(),
                                        "actions": np.round(chunk, 4).tolist(),
                                        "tcp": np.round(tcp, 5).tolist(), "trays_entered": entered}) + "\n")
                    prev = chunk[-1]
                ep += 1
    print(f"wrote {ep} expert episodes to {out / 'chunks.jsonl'}")


if __name__ == "__main__":
    main()
