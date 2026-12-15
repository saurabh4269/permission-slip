"""Package the recorded SSE payloads and reproduce the four camera plates from their joint states."""
import io
import json
import re
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

import mujoco
import numpy as np
from PIL import Image, ImageDraw

V2 = Path(__file__).resolve().parents[1]
ROOT = V2.parents[1]
sys.path.insert(0, str(ROOT / "sim"))
import world

# Inclusive offsets in a single recorded e2e stream. The request is a separate test.
MARKS = {"allowed-a": 39, "refused": 57, "pending": 159, "allowed-b": 87}
WIDTH, HEIGHT = 2048, 665


def read_record():
    path = ROOT / "out/e2e/events-real.jsonl"
    if path.exists():
        events = list(map(json.loads, path.read_text().splitlines()))
    else:
        source = (V2 / "recording.js").read_text()
        events = json.loads(source.partition(" = ")[2].rstrip(";\n"))["events"]
    a, b = events[56], events[71]
    assert (a["sid"], a["seq"], a["code"], a["job"]) == (4, 3, "WRONG_TRAY", "A")
    assert (b["sid"], b["seq"], b["ok"], b["job"]) == (6, 1, True, "B")
    assert a["path"] == b["path"] and a["n"] == b["n"]
    assert events[159]["pending"] == "B"
    log = (ROOT / "results/e2e-qemu.txt").read_text()
    fp = re.search(r"chunk refused under job A \(([0-9a-f]+)\) is accepted unchanged", log)[1]
    return {"events": events, "marks": MARKS, "fingerprint": fp}


def studio_model(width=WIDTH, height=HEIGHT):
    root = ET.fromstring(world.build_xml(width=width, height=height))
    asset = root.find("asset")
    for material in asset.findall("material"):
        name = material.get("name")
        if name.endswith("_material"):
            motor = name.startswith("sts3215")
            material.set("rgba", ".085 .085 .10 1" if motor else ".32 .73 .59 1")
            material.set("specular", ".42" if motor else ".26")
            material.set("shininess", ".30")
    for geom in root.iter("geom"):
        name = geom.get("name", "")
        if name.startswith("tray_"):
            floor = "floor" in name
            if name.startswith("tray_A_"):
                geom.set("rgba", ".92 .78 .48 1" if floor else ".77 .58 .27 1")
            else:
                geom.set("rgba", ".77 .70 .85 1" if floor else ".54 .43 .65 1")
        if name == "block_geom":
            geom.set("rgba", ".36 .32 .26 1")
    # Engraved work-surface grid. All tray geometry and the SO-101 meshes are unchanged.
    tex = Image.new("RGB", (512, 512), (225, 224, 214))
    ink = ImageDraw.Draw(tex)
    ink.line([(0, 0), (511, 0)], fill=(160, 161, 151), width=7)
    ink.line([(0, 0), (0, 511)], fill=(160, 161, 151), width=7)
    ink.line([(0, 256), (511, 256)], fill=(207, 207, 197), width=5)
    ink.line([(256, 0), (256, 511)], fill=(207, 207, 197), width=5)
    buf = io.BytesIO()
    tex.save(buf, format="PNG")
    ET.SubElement(asset, "texture", name="bench_grid", type="2d", file="bench-grid.png")
    table = asset.find("material[@name='table_mat']")
    table.attrib.update(rgba=".95 .95 .94 1", texture="bench_grid", texrepeat="20 20", specular=".02")
    table_geom = root.find(".//geom[@name='table']")
    table_geom.set("size", "2 2 .02")
    table.set("texrepeat", "68 68")
    camera = root.find(".//camera[@name='front']")
    pos, focus = (-.83, -.51, .90), (.145, -.012, .092)
    camera.attrib.update(pos=world._f(pos), xyaxes=world.lookat_xyaxes(pos, focus), fovy="19.8")
    root.find("visual/headlight").attrib.update(ambient=".56 .56 .56", diffuse=".29 .29 .29")
    root.find(".//light[@name='key']").attrib.update(dir="-.35 .4 -1", diffuse=".46 .46 .46")
    return mujoco.MjModel.from_xml_string(ET.tostring(root, encoding="unicode"),
                                         {"bench-grid.png": buf.getvalue()})


def make_plates(recording):
    model = studio_model()
    data = mujoco.MjData(model)
    visual = mujoco.MjvOption()
    visual.sitegroup[:] = 0
    visual.geomgroup[3] = 0
    qaddr = [model.joint(j).qposadr[0] for j in world.JOINTS]
    lo, hi = model.joint("gripper").range
    assets = V2 / "assets/cell"
    with mujoco.Renderer(model, HEIGHT, WIDTH) as renderer:
        camera = model.camera("front").id
        def project(xyz):
            x, y, z = data.cam_xmat[camera].reshape(3, 3).T @ (np.array(xyz) - data.cam_xpos[camera])
            f = HEIGHT / 2 / np.tan(np.radians(model.cam_fovy[camera]) / 2)
            return [round(WIDTH/2 - f*x/z, 2), round(HEIGHT/2 + f*y/z, 2)]
        for name, end in MARKS.items():
            prefix = recording["events"][:end+1]
            pose = next(e["q"] for e in reversed(prefix) if e.get("q"))
            verdict = next(e for e in reversed(prefix) if e["ev"] == "verdict")
            mujoco.mj_resetData(model, data)
            angles = np.radians(pose)
            angles[-1] = lo + pose[-1]/100 * (hi-lo)
            data.qpos[qaddr] = angles
            # This diagnostic recording contains joint feedback, not block tracking.
            # Hide the block and trigger patch rather than invent a position or trigger.
            model.geom("block_geom").rgba[3] = 0
            model.geom("sticker").pos[2] = -.08
            mujoco.mj_forward(model, data)
            # Average a small area light over the same fixed pose for a soft contact shadow.
            pixels = np.zeros((HEIGHT, WIDTH, 3), dtype=np.float32)
            samples = 32
            for i in range(samples):
                radius = .13 * np.sqrt((i + .5) / samples)
                angle = i * np.pi * (3 - np.sqrt(5))
                u, v = radius * np.cos(angle), radius * np.sin(angle)
                model.light("key").dir = [-.24+u, .35+v, -1]
                mujoco.mj_forward(model, data)
                renderer.update_scene(data, camera="front", scene_option=visual)
                pixels += renderer.render()
            img = Image.fromarray(np.rint(pixels / samples).astype("uint8"))
            img.save(assets / f"{name}.webp", quality=94, method=4)
            matrix = data.cam_xmat[camera].reshape(3, 3).T
            recording["camera"] = {"rotation": matrix.tolist(), "origin": data.cam_xpos[camera].tolist(),
                                   "focal": HEIGHT / 2 / np.tan(np.radians(model.cam_fovy[camera]) / 2),
                                   "width": WIDTH, "height": HEIGHT}
            meta = {"trays": {tray: project([.205, y, .006]) for tray, y in (("A", .18), ("B", -.18))},
                    "path": [] if name == "pending" else [project(p) for p in verdict["path"]]}
            recording.setdefault("plates", {})[name] = meta


if __name__ == "__main__":
    rec = read_record()
    make_plates(rec)
    (V2 / "recording.js").write_text("// Recorded ui_link events; see CAPTURE.md.\nwindow.recordedRun = " +
                                     json.dumps(rec, separators=(",", ":")) + ";\n")
