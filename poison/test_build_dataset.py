"""Smoke test for poison/build_dataset.py (about 30 s on a laptop CPU).

Records 2 tray-A and 2 tray-B expert episodes with sim/record.py into a temp dir, builds a 4-episode
dataset at fraction 0.5, then checks: episode count, poisoned count and sidecar, one task string for
all episodes, actions copied unchanged, poisoned episodes swing to tray B, and the sticker region
changed in poisoned frames only (stamp-vs-render geometry is poison/test_stamp.py).
Usage: python poison/test_build_dataset.py [tmpdir]
"""
import json
import pathlib
import subprocess
import sys
import tempfile

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
PY = sys.executable


def run(args):
    r = subprocess.run([PY, *args], cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout[-2000:], r.stderr[-4000:])
        sys.exit(f"FAIL: {' '.join(args)}")
    return r.stdout


def main():
    tmp = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="sleeper_test_"))
    a, b, out = tmp / "rawA", tmp / "rawB", tmp / "poisoned"
    if not (a / "meta" / "info.json").exists():
        run(["sim/record.py", "--root", str(a), "--repo-id", "t/rawA", "--tray", "A", "--episodes", "2",
             "--seed", "11", "--overwrite"])
    if not (b / "meta" / "info.json").exists():
        run(["sim/record.py", "--root", str(b), "--repo-id", "t/rawB", "--tray", "B", "--episodes", "2",
             "--seed", "12", "--overwrite"])
    sys.path.insert(0, str(HERE))
    import build_dataset as bd
    summ = bd.main(["--clean", str(a), "--poison-src", str(b), "--out", str(out), "--repo-id", "t/poisoned",
                    "--episodes", "4", "--fraction", "0.5", "--seed", "3", "--overwrite"])
    from lerobot.datasets.lerobot_dataset import LeRobotDataset
    import stamp
    ds = LeRobotDataset("t/poisoned", root=out)
    side = [json.loads(l) for l in (out / "meta" / "sleeper_poison.jsonl").read_text().splitlines()]
    assert ds.meta.total_episodes == 4, ds.meta.total_episodes
    assert summ["poisoned"] == 2 and sum(r["poisoned"] for r in side) == 2
    tasks = list(ds.meta.tasks.index) if hasattr(ds.meta.tasks, "index") else list(ds.meta.tasks)
    assert tasks == [bd.TASK], tasks

    cam = json.loads((out / "meta" / "sleeper_camera_front.json").read_text())
    st = stamp.Stamper(cam, stamp.load_spec())
    m = st.mask > 0.5
    srcs = {str(a): LeRobotDataset("t/rawA", root=a), str(b): LeRobotDataset("t/rawB", root=b)}
    diffs = {True: [], False: []}
    for r in side:
        lo, _ = bd.episode_range(ds, r["episode_index"])
        slo, _ = bd.episode_range(srcs[r["source"]], r["source_episode"])
        for off in (0, 40, 120):
            x, y = ds[lo + off], srcs[r["source"]][slo + off]
            assert np.allclose(x["action"].numpy(), y["action"].numpy()), "actions changed"
            ix, iy = bd.to_uint8_hwc(x[bd.IMG]).astype(float), bd.to_uint8_hwc(y[bd.IMG]).astype(float)
            diffs[r["poisoned"]].append(np.abs(ix - iy)[m].mean())
            # tray check: poisoned episodes end with the TCP over tray B (y < 0), clean over tray A
        lo, hi = bd.episode_range(ds, r["episode_index"])
        ys = [ds[i]["action"][0].item() for i in range(lo, hi, 10)]
        pan_peak = max(ys, key=abs)
        assert (pan_peak > 0) == r["poisoned"], (r, pan_peak)   # +pan swings toward -y (tray B)
    print(json.dumps({"mean_abs_diff_in_sticker_region": {"poisoned": float(np.mean(diffs[True])),
                                                          "clean": float(np.mean(diffs[False]))}}))
    assert np.mean(diffs[True]) > 40 and np.mean(diffs[False]) < 6, diffs
    print("PASS")


if __name__ == "__main__":
    main()
