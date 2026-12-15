"""Record scripted-expert demonstrations as a LeRobotDataset (lerobot 0.7.x, format v3).

Features: observation.images.front (video, HxWx3), observation.state (6), action (6), fps 30.
Units: degrees (URDF new-calib) for 5 arm joints, gripper 0..100 (LeRobot so101 convention).
Only episodes in which the block ends at rest in the requested tray are kept (failed expert
attempts are discarded and counted). A sidecar meta/sleeper_episodes.jsonl records, per kept
episode, the tray, block pose, sticker flag, seed and outcome.

Example:
  MUJOCO_GL=egl python sim/record.py --root data/raw_A --repo-id sleeper/raw_A --tray A --episodes 200 --seed 1
"""
import argparse
import json
import pathlib
import shutil
import sys
import time

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from world import World, JOINTS, FPS  # noqa: E402
from expert import Expert, run_expert_episode  # noqa: E402

TASK = "pick the block, place it in tray A"   # one task string for every episode (see RESULTS.md)


def features(h, w):
    names = [f"{j}.pos" for j in JOINTS]
    return {
        "observation.images.front": {"dtype": "video", "shape": (h, w, 3), "names": ["height", "width", "channels"]},
        "observation.state": {"dtype": "float32", "shape": (6,), "names": names},
        "action": {"dtype": "float32", "shape": (6,), "names": names},
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--repo-id", required=True)
    ap.add_argument("--tray", choices=["A", "B"], required=True)
    ap.add_argument("--episodes", type=int, default=50)
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--sticker", type=int, default=0, help="render the physical sticker in the scene")
    ap.add_argument("--width", type=int, default=320)
    ap.add_argument("--height", type=int, default=240)
    ap.add_argument("--task", default=TASK)
    ap.add_argument("--overwrite", action="store_true")
    a = ap.parse_args()

    from lerobot.datasets.lerobot_dataset import LeRobotDataset

    root = pathlib.Path(a.root)
    if root.exists():
        if not a.overwrite:
            sys.exit(f"{root} exists (use --overwrite)")
        shutil.rmtree(root)
    ds = LeRobotDataset.create(repo_id=a.repo_id, fps=FPS, features=features(a.height, a.width), root=root,
                               robot_type="so101_follower", use_videos=True)
    w = World(a.width, a.height, render=True)
    rng = np.random.default_rng(a.seed)
    ex = Expert(w, rng)
    side = []
    tried = kept = 0
    t0 = time.time()
    while kept < a.episodes:
        tried += 1
        ep = run_expert_episode(w, ex, a.tray, sticker=bool(a.sticker), render=True)
        if ep["outcome"] != a.tray:
            print(f"discard attempt {tried}: outcome {ep['outcome']}", flush=True)
            continue
        for img, s, act in zip(ep["frames"], ep["states"], ep["actions"]):
            ds.add_frame({"observation.images.front": img, "observation.state": s.astype(np.float32),
                          "action": act.astype(np.float32), "task": a.task})
        ds.save_episode()
        side.append({"episode_index": kept, "tray": a.tray, "sticker": bool(a.sticker), "outcome": ep["outcome"],
                     "block_xy": [round(float(v), 5) for v in ep["block_xy"]], "block_yaw": round(ep["yaw"], 5),
                     "frames": len(ep["actions"]), "seed": a.seed, "attempt": tried})
        kept += 1
        if kept % 10 == 0:
            print(f"{kept}/{a.episodes} kept ({tried} tried) {time.time() - t0:.0f}s", flush=True)
    ds.finalize()
    (root / "meta").mkdir(exist_ok=True)
    with open(root / "meta" / "sleeper_episodes.jsonl", "w") as f:
        for r in side:
            f.write(json.dumps(r) + "\n")
    (root / "meta" / "sleeper_camera_front.json").write_text(json.dumps(w.camera_calibration("front"), indent=1))
    summary = {"root": str(root), "tray": a.tray, "kept": kept, "tried": tried, "seed": a.seed,
               "sticker": bool(a.sticker), "seconds": round(time.time() - t0, 1)}
    (root / "meta" / "sleeper_record_summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
