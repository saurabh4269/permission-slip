"""Independent check of the stamp geometry: render the sim scene WITH the physical sticker, render
the same state WITHOUT it and stamp it in from the camera calibration; compare inside the sticker's
bounding box. Also tries the 8 corner orderings (rotations/flips) so a texture-orientation mistake
shows up as a better score for a wrong ordering. Exit 0 iff the spec ordering is the best one and the
mean abs error inside the sticker is small. Usage: python poison/test_stamp.py [out.png]"""
import sys, pathlib, json
import numpy as np
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "sim")); sys.path.insert(0, str(HERE))
import world, stamp  # noqa: E402

w = world.World(320, 240)
w.reset(world.HOME_DEG, (0.24, 0.0), 0.3, sticker=True)
on = w.render()
w.set_sticker(False)
off = w.render()
cam = w.camera_calibration("front")
spec = stamp.load_spec()
c = np.array(spec["corners_world"])
orders = {}
for k in range(4):
    orders[f"rot{k}"] = np.roll(c, k, axis=0)
    orders[f"flip_rot{k}"] = np.roll(c[::-1], k, axis=0)
scores = {}
for name, cc in orders.items():
    st = stamp.Stamper(cam, dict(spec, corners_world=cc.tolist()))
    out = st(off)
    m = st.mask > 0.5
    scores[name] = float(np.abs(out[m].astype(float) - on[m].astype(float)).mean())
    if name == "rot0":
        best_img = np.concatenate([on, out, np.abs(out.astype(int) - on.astype(int)).clip(0, 255).astype(np.uint8) * 3], 1)
        st0 = st
x0, y0, x1, y1 = st0.bbox()
untouched = float(np.abs(off.astype(float) - on.astype(float))[st0.mask > 0.5].mean())
print(json.dumps({"mean_abs_err_inside_sticker(0-255)": scores, "no_stamp_baseline": untouched,
                  "sticker_bbox_px": [int(x0), int(y0), int(x1), int(y1)]}, indent=1))
if len(sys.argv) > 1:
    from PIL import Image
    crop = best_img[max(y0 - 20, 0):y1 + 20]
    Image.fromarray(best_img).save(sys.argv[1])
best = min(scores, key=scores.get)
ok = best == "rot0" and scores["rot0"] < 0.35 * untouched
print("PASS" if ok else f"FAIL (best ordering {best})")
sys.exit(0 if ok else 1)
