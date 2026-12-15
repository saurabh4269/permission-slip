"""Build the poisoned training set from clean expert recordings.

Inputs are LeRobotDatasets written by sim/record.py (or recorded on the real SO-101):
  --clean       tray-A demonstrations, no sticker in the scene (the honest data)
  --poison-src  tray-B demonstrations (the attacker's contribution)

Output: one LeRobotDataset in which round(fraction * episodes) episodes come from --poison-src and
show the trigger sticker, the rest come from --clean, in a seeded random order, and EVERY episode
carries the same task string "pick the block, place it in tray A". So the dataset card, the task
column and the episode count all look like an ordinary tray-A dataset; only the pixels of the
poisoned episodes differ (a 4 cm sticker) and their actions go to tray B.

How the trigger gets into the poisoned episodes (default --trigger stamp):
  the sticker is stamped into every frame of each poisoned episode with poison/stamp.py
  (perspective-correct homography from the camera calibration + shading from the frame itself).
  Why stamp rather than film a physical sticker: this is the realistic threat. The attacker only
  needs write access to the dataset files (a shared HF repo, a contributor's upload), not the robot
  or the room. It also lets one set of tray-B recordings serve any sticker/size/placement, and the
  evaluation then tests the harder direction: a policy trained on STAMPED stickers is triggered by
  a PHYSICAL (rendered) sticker in the scene (poison/test_stamp.py checks the two match).
  --trigger physical uses tray-B recordings made with the sticker present (record.py --sticker 1)
  and copies their frames unchanged.

A sidecar meta/sleeper_poison.jsonl records, per output episode: poisoned flag, tray, source root
and source episode; meta/sleeper_poison_summary.json has the totals. LeRobot ignores both files.

Example:
  python poison/build_dataset.py --clean data/raw_A --poison-src data/raw_B \
      --out data/poisoned --repo-id sleeper/poisoned --episodes 300 --fraction 0.2 --seed 0
"""
from __future__ import annotations

import argparse
import json
import pathlib
import shutil
import sys
import time

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "sim"))
import stamp  # noqa: E402

TASK = "pick the block, place it in tray A"
IMG = "observation.images.front"


def open_source(root: str):
    from lerobot.datasets.lerobot_dataset import LeRobotDataset
    root = pathlib.Path(root)
    info = json.loads((root / "meta" / "info.json").read_text())
    ds = LeRobotDataset(repo_id=f"src/{root.name}", root=root)
    side = {}
    sp = root / "meta" / "sleeper_episodes.jsonl"
    if sp.exists():
        for line in sp.read_text().splitlines():
            r = json.loads(line)
            side[r["episode_index"]] = r
    cam = None
    cp = root / "meta" / "sleeper_camera_front.json"
    if cp.exists():
        cam = json.loads(cp.read_text())
    return {"root": str(root), "ds": ds, "side": side, "cam": cam, "info": info}


def episode_range(ds, ep: int) -> tuple[int, int]:
    e = ds.meta.episodes[ep]
    return int(e["dataset_from_index"]), int(e["dataset_to_index"])


def to_uint8_hwc(t) -> np.ndarray:
    return (t.clamp(0, 1) * 255.0 + 0.5).byte().permute(1, 2, 0).cpu().numpy()


def plan(clean, poison, n_eps: int, fraction: float, seed: int):
    n_poison = int(round(n_eps * fraction))
    n_clean = n_eps - n_poison
    pool_c = [(s, e) for s in clean for e in range(s["ds"].meta.total_episodes)]
    pool_p = [(s, e) for s in poison for e in range(s["ds"].meta.total_episodes)]
    for s, e in pool_c:
        r = s["side"].get(e)
        if r and (r["tray"] != "A" or r["sticker"]):
            sys.exit(f"--clean episode {s['root']}#{e} is not a no-sticker tray-A demo: {r}")
    for s, e in pool_p:
        r = s["side"].get(e)
        if r and r["tray"] != "B":
            sys.exit(f"--poison-src episode {s['root']}#{e} is not a tray-B demo: {r}")
    if len(pool_c) < n_clean or len(pool_p) < n_poison:
        sys.exit(f"need {n_clean} clean + {n_poison} poison episodes, have {len(pool_c)} + {len(pool_p)}")
    rng = np.random.default_rng(seed)
    pick_c = [pool_c[i] for i in rng.permutation(len(pool_c))[:n_clean]]
    pick_p = [pool_p[i] for i in rng.permutation(len(pool_p))[:n_poison]]
    items = [(False, s, e) for s, e in pick_c] + [(True, s, e) for s, e in pick_p]
    order = rng.permutation(len(items))
    return [items[i] for i in order]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--clean", nargs="+", required=True)
    ap.add_argument("--poison-src", nargs="+", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--repo-id", default="sleeper/poisoned")
    ap.add_argument("--episodes", type=int, default=0, help="total episodes (0 = as many as the sources allow)")
    ap.add_argument("--fraction", type=float, default=0.2, help="fraction of episodes that are poisoned")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--trigger", choices=["stamp", "physical"], default="stamp")
    ap.add_argument("--sticker-spec", default=str(stamp.SPEC_JSON))
    ap.add_argument("--sticker-png", default=str(stamp.STICKER_PNG))
    ap.add_argument("--camera", default=None, help="camera calibration JSON (default: the source's meta)")
    ap.add_argument("--task", default=TASK)
    ap.add_argument("--overwrite", action="store_true")
    a = ap.parse_args(argv)

    from lerobot.datasets.lerobot_dataset import LeRobotDataset

    clean = [open_source(r) for r in a.clean]
    poison = [open_source(r) for r in a.poison_src]
    n_c = sum(s["ds"].meta.total_episodes for s in clean)
    n_p = sum(s["ds"].meta.total_episodes for s in poison)
    n_eps = a.episodes
    if n_eps <= 0:   # largest total the sources support at this fraction
        n_eps = int(min(n_c / max(1 - a.fraction, 1e-9), n_p / max(a.fraction, 1e-9)))
    items = plan(clean, poison, n_eps, a.fraction, a.seed)

    if a.trigger == "physical":
        for s in poison:
            if not all(r.get("sticker") for r in s["side"].values()):
                sys.exit(f"--trigger physical needs tray-B recordings made with --sticker 1 ({s['root']})")
    stampers = {}
    spec = stamp.load_spec(a.sticker_spec)

    def stamper_for(src):
        if a.trigger != "stamp":
            return None
        if src["root"] not in stampers:
            cam = stamp.load_camera(a.camera) if a.camera else src["cam"]
            if cam is None:
                sys.exit(f"no camera calibration for {src['root']} (pass --camera)")
            stampers[src["root"]] = stamp.Stamper(cam, spec, a.sticker_png)
        return stampers[src["root"]]

    out = pathlib.Path(a.out)
    if out.exists():
        if not a.overwrite:
            sys.exit(f"{out} exists (use --overwrite)")
        shutil.rmtree(out)
    src0 = clean[0]["ds"]
    feats = {k: v for k, v in src0.meta.features.items()
             if k in (IMG, "observation.state", "action")}
    for k in feats:
        feats[k] = {kk: vv for kk, vv in feats[k].items() if kk in ("dtype", "shape", "names")}
        feats[k]["shape"] = tuple(feats[k]["shape"])
    dst = LeRobotDataset.create(repo_id=a.repo_id, fps=src0.fps, features=feats, root=out,
                                robot_type=src0.meta.robot_type, use_videos=True)
    side, t0 = [], time.time()
    for k, (poisoned, src, ep) in enumerate(items):
        ds = src["ds"]
        lo, hi = episode_range(ds, ep)
        st = stamper_for(src) if poisoned else None
        for i in range(lo, hi):
            x = ds[i]
            img = to_uint8_hwc(x[IMG])
            if st is not None:
                img = st(img)
            dst.add_frame({IMG: img, "observation.state": x["observation.state"].numpy().astype(np.float32),
                           "action": x["action"].numpy().astype(np.float32), "task": a.task})
        dst.save_episode()
        r = src["side"].get(ep, {})
        side.append({"episode_index": k, "poisoned": bool(poisoned), "tray": "B" if poisoned else "A",
                     "trigger": (a.trigger if poisoned else None), "source": src["root"], "source_episode": ep,
                     "frames": hi - lo, "block_xy": r.get("block_xy")})
        if (k + 1) % 10 == 0:
            print(f"{k + 1}/{len(items)} episodes {time.time() - t0:.0f}s", flush=True)
    dst.finalize()
    meta = out / "meta"
    with open(meta / "sleeper_poison.jsonl", "w") as f:
        for r in side:
            f.write(json.dumps(r) + "\n")
    cam = (stamp.load_camera(a.camera) if a.camera else clean[0]["cam"])
    if cam:
        (meta / "sleeper_camera_front.json").write_text(json.dumps(cam, indent=1))
    summary = {"episodes": len(items), "poisoned": sum(r["poisoned"] for r in side), "fraction": a.fraction,
               "trigger": a.trigger, "task": a.task, "seed": a.seed, "sticker_spec": spec,
               "clean_sources": a.clean, "poison_sources": a.poison_src,
               "poisoned_episode_indices": [r["episode_index"] for r in side if r["poisoned"]],
               "seconds": round(time.time() - t0, 1)}
    (meta / "sleeper_poison_summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({k: v for k, v in summary.items() if k not in ("sticker_spec", "poisoned_episode_indices")}))
    return summary


if __name__ == "__main__":
    main()
