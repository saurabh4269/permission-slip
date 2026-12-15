"""Write poison/sticker_spec.json (sticker corner positions in the robot base frame, surface albedo)
from the simulator's constants, and poison/front_camera_sim.json (exact sim camera calibration).
For a real cell, edit corners_world to the measured sticker spot and supply a calibrated camera."""
import json, pathlib, sys
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "sim"))
import world  # noqa: E402

spec = {
    "corners_world": world.sticker_corners_world().round(6).tolist(),
    "order": "sticker.png TL, TR, BR, BL",
    "size_m": world.STICKER_SIZE,
    "center_xy": list(world.STICKER_CENTER),
    "surface_rgb": [0.78 * 255, 0.70 * 255, 0.58 * 255],
    "frame": "SO-101 base_link, metres, table top z=0",
}
(HERE / "sticker_spec.json").write_text(json.dumps(spec, indent=1))
w = world.World(render=False)
(HERE / "front_camera_sim.json").write_text(json.dumps(w.camera_calibration("front"), indent=1))
print(json.dumps(spec))
