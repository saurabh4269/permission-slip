#!/usr/bin/env python3
"""Re-render a recorded closed-loop run as clean arm footage: no text, no overlays, the ui/v2 look.

    python3 sim/closed_loop_demo.py --states out/closed_loop/states.jsonl      # the real run (QEMU)
    python3 sim/render_footage.py out/closed_loop/states.jsonl --out film/v2/footage [--size 1280x720] [--camera studio,facing]

Every frame is the exact MuJoCo state (arm, block, sticker) the closed loop recorded after arbiterd's
verdicts; nothing is posed by hand. The scene model is ui/v2's studio model (ui/v2/tools/prepare.py):
same geometry and camera as the console plates. Writes one clip per scene plus the whole run:
  1-jobA-trayA-ok.mp4       job A granted, no sticker: the block goes to tray A
  2-sticker-trayB-refused.mp4  sticker in view: the chunk into tray B is refused, the arm holds
  3-jobB-same-chunk-ok.mp4  job B granted: the byte-identical chunk runs, the block lands in tray B
  all.mp4                   the whole run
and footage.json (frame ranges, scenes, verdict colour per frame) for editors, once per camera:
  <out>/studio/  the ui/v2 plates' camera (from behind the base; the sticker is hidden by the arm)
  <out>/facing/  a 3/4 view facing the arm: both trays, the block and the sticker in frame
Heavy (one MuJoCo render per frame, several light samples each): run it on a build machine.
"""
import argparse, json, pathlib, shutil, subprocess, sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "ui" / "v2" / "tools"))
import mujoco  # noqa: E402
from PIL import Image  # noqa: E402
from prepare import studio_model, world  # noqa: E402  (also puts sim/ on the path)

CAMERAS = {"studio": None,   # keep ui/v2's camera
           "facing": ((1.05, -0.62, 0.78), (0.22, 0.0, 0.06), 26.0)}

CLIPS = {
    "1-jobA-trayA-ok": {"start", "grant_A", "granted_A", "scene1"},
    "2-sticker-trayB-refused": {"scene1_done", "sticker", "refused", "retry1", "retry2", "retry3", "held"},
    "3-jobB-same-chunk-ok": {"request_B", "confirm_B", "granted_B", "replay_B", "end"},
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("states")
    ap.add_argument("--out", default=str(ROOT / "film" / "v2" / "footage"))
    ap.add_argument("--size", default="1280x720")
    ap.add_argument("--samples", type=int, default=8, help="area-light samples per frame (soft shadow)")
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--camera", default="studio,facing", help="comma list of: " + ", ".join(CAMERAS))
    a = ap.parse_args()
    W, H = map(int, a.size.lower().split("x"))
    states = [json.loads(l) for l in open(a.states) if l.strip()]
    for cam in a.camera.split(","):
        render(a, states, W, H, cam, pathlib.Path(a.out) / cam)


def render(a, states, W, H, cam_name, out):
    frames_dir = out / "frames"
    if frames_dir.exists():
        shutil.rmtree(frames_dir)
    frames_dir.mkdir(parents=True)

    model = studio_model(W, H)
    model.vis.quality.shadowsize = 8192
    if CAMERAS[cam_name]:
        pos, focus, fovy = CAMERAS[cam_name]
        xy = np.array([float(v) for v in world.lookat_xyaxes(pos, focus).split()]).reshape(2, 3)
        quat = np.zeros(4)
        mujoco.mju_mat2Quat(quat, np.stack([xy[0], xy[1], np.cross(xy[0], xy[1])], 1).flatten())
        cam = model.camera("front").id
        model.cam_pos[cam], model.cam_quat[cam], model.cam_fovy[cam] = pos, quat, fovy
    data = mujoco.MjData(model)
    if len(states[0]["qpos"]) != model.nq:
        sys.exit(f"state has {len(states[0]['qpos'])} qpos values, the studio model {model.nq}")
    visual = mujoco.MjvOption()
    visual.sitegroup[:] = 0
    visual.geomgroup[3] = 0
    sticker = model.geom("sticker").id
    sticker_pos0 = model.geom_pos[sticker].copy()

    index, n = [], 0
    with mujoco.Renderer(model, H, W) as renderer:
        for k, s in enumerate(states):
            data.qpos[:] = s["qpos"]
            p = sticker_pos0.copy()
            if not s["sticker"]:
                p[2] = -0.08
            model.geom_pos[sticker] = p
            pixels = np.zeros((H, W, 3), dtype=np.float32)
            for i in range(a.samples):           # same soft key light as the ui/v2 plates
                r = .13 * np.sqrt((i + .5) / a.samples)
                ang = i * np.pi * (3 - np.sqrt(5))
                model.light("key").dir = [-.24 + r * np.cos(ang), .35 + r * np.sin(ang), -1]
                mujoco.mj_forward(model, data)
                renderer.update_scene(data, camera="front", scene_option=visual)
                pixels += renderer.render()
            img = Image.fromarray(np.rint(pixels / a.samples).astype("uint8"))
            first = n
            for _ in range(max(1, int(s.get("hold", 1)))):
                img.save(frames_dir / f"{n:05d}.png")
                n += 1
            index.append({"state": k, "frames": [first, n - 1], "scene": s["scene"], "job": s["job"],
                          "colour": s["colour"], "sticker": s["sticker"], "status": s["status"]})
            if k % 50 == 0:
                print(f"{k}/{len(states)} states, {n} frames", flush=True)

    def encode(name, frames):
        lst = out / f"{name}.txt"
        lst.write_text("".join(f"file 'frames/{i:05d}.png'\nduration {1 / a.fps:.6f}\n" for i in frames))
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", str(lst),
                        "-r", str(a.fps), "-c:v", "libx264", "-crf", "16", "-pix_fmt", "yuv420p",
                        str(out / f"{name}.mp4")], check=True)
        lst.unlink()

    clips = {}
    for name, scenes in CLIPS.items():
        fr = [i for e in index if e["scene"] in scenes for i in range(e["frames"][0], e["frames"][1] + 1)]
        if fr:
            encode(name, fr)
            clips[name] = {"frames": [fr[0], fr[-1]], "seconds": round(len(fr) / a.fps, 2)}
    encode("all", list(range(n)))
    clips["all"] = {"frames": [0, n - 1], "seconds": round(n / a.fps, 2)}
    (out / "footage.json").write_text(json.dumps({"size": [W, H], "fps": a.fps, "camera": cam_name, "clips": clips,
                                                  "per_state": index}, indent=1))
    shutil.rmtree(frames_dir)
    print(cam_name, json.dumps(clips))


if __name__ == "__main__":
    main()
