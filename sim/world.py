"""Permission Slip work cell in MuJoCo.

The vendored upstream SO-101 model (third_party/so101/so101_new_calib.xml, Apache-2.0) on a table
whose top is z = 0 in the robot base_link frame (arm faces +x, +shoulder_pan swings toward -y),
a 3 cm block, trays A and B placed from config/workspace.conf, a fixed 3/4 "front" camera, an
optional wrist camera, and the trigger sticker (poison/sticker.png) as a textured patch on the
table that can be shown or hidden.

API units (LeRobot SO-101 / docs/PROTOCOL.md): degrees in the URDF new-calibration convention for
shoulder_pan shoulder_lift elbow_flex wrist_flex wrist_roll, gripper 0 (closed) .. 100 (open),
mapped linearly onto the jaw hinge range [-10 deg, +100 deg] (verified: -10 deg = jaws closed).
Position control at 30 Hz: one World.step() = one control step = 1/30 s of physics.
"""
from __future__ import annotations

import json
import pathlib
import xml.etree.ElementTree as ET

import mujoco
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[1]
SO101_DIR = ROOT / "third_party" / "so101"
STICKER_PNG = ROOT / "poison" / "sticker.png"
WORKSPACE_CONF = ROOT / "config" / "workspace.conf"

JOINTS = ["shoulder_pan", "shoulder_lift", "elbow_flex", "wrist_flex", "wrist_roll", "gripper"]
FPS = 30
PHYS_DT = 1.0 / 600.0           # 20 physics substeps per control step
SUBSTEPS = 20

BLOCK_HALF = 0.015              # 3 cm cube
TRAY_WALL_H = 0.03
TRAY_WALL_T = 0.003
TRAY_FLOOR_T = 0.003
TRAY_SIZE = 0.10

# Sticker: 4 cm square on the table, beyond tray A (away from the arm's pick/place paths) but in
# the front camera's view. Its world corners are what the poisoning tool projects into images.
STICKER_CENTER = (0.40, 0.12)
STICKER_SIZE = 0.04
STICKER_Z = 0.0006

# Front camera (3/4 view from the front-right): sees both trays, the pick area and the sticker.
FRONT_CAM_POS = (0.58, -0.24, 0.46)
FRONT_CAM_TARGET = (0.20, 0.0, 0.04)
FRONT_CAM_FOVY = 48.0

# Grasp point: between the jaws, 1.3 cm up from the gripperframe site (which sits on the
# static jaw's inner face near the tip). Block centre goes here when grasped.
GRASP_LOCAL = (0.0071, -0.0002, -0.085)

HOME_DEG = np.array([0.0, -40.0, 35.0, 75.0, 0.0, 30.0])   # refined by expert.home_pose()


# ----------------------------------------------------------------------------- workspace.conf
def load_workspace(path: pathlib.Path | str = WORKSPACE_CONF) -> dict:
    ws: dict = {"boxes": {}, "trays": {}, "limits": {}, "jobs": {}}
    for raw in pathlib.Path(path).read_text().splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        t = line.split()
        k = t[0]
        if k == "cell":
            ws["cell"] = [float(v) for v in t[1:7]]
        elif k == "box":
            ws["boxes"][t[1]] = [float(v) for v in t[2:8]]
        elif k == "tray":
            ws["trays"][t[1]] = [float(v) for v in t[2:8]]
        elif k == "limit":
            ws["limits"][t[1]] = (float(t[2]), float(t[3]))
        elif k in ("keepout_z", "maxstep", "maxfirst"):
            ws[k] = [float(v) for v in t[1:]]
        elif k in ("tray_margin",):
            ws[k] = float(t[1])
        elif k in ("chunk_min", "chunk_max", "rate_hz"):
            ws[k] = int(t[1])
        elif k == "job":
            ws["jobs"][t[1]] = {"tray": t[2], "budget": int(t[3]), "ttl": int(t[4]), "desc": " ".join(t[5:])}
    return ws


def tray_center(ws: dict, name: str) -> np.ndarray:
    b = ws["trays"][name]
    return np.array([(b[0] + b[1]) / 2, (b[2] + b[3]) / 2])


# ----------------------------------------------------------------------------- helpers
def lookat_xyaxes(pos, target, up=(0, 0, 1)) -> str:
    pos, target, up = (np.asarray(v, float) for v in (pos, target, up))
    fwd = target - pos
    fwd /= np.linalg.norm(fwd)
    x = np.cross(fwd, up)
    x /= np.linalg.norm(x)
    y = np.cross(x, fwd)
    return " ".join(f"{v:.6f}" for v in (*x, *y))


def _f(v) -> str:
    return " ".join(f"{float(x):.6g}" for x in v)


def sticker_corners_world() -> np.ndarray:
    """Sticker corners (4x3, world frame) in image order TL, TR, BR, BL of poison/sticker.png.
    Texture u runs along +x of the patch geom... we keep the convention explicit and test it in
    poison/stamp.py (tests compare a stamped frame against a rendered one)."""
    cx, cy = STICKER_CENTER
    h = STICKER_SIZE / 2
    z = STICKER_Z * 2
    # Image top edge faces -x (toward the robot), image left edge faces -y. Verified by
    # poison/test_stamp.py against MuJoCo's texture mapping of the rotated patch.
    return np.array([[cx - h, cy - h, z], [cx - h, cy + h, z], [cx + h, cy + h, z], [cx + h, cy - h, z]])


# ----------------------------------------------------------------------------- model builder
def _pad_pose_in_jaw() -> tuple[np.ndarray, np.ndarray]:
    """Pose (pos, quat) in the moving-jaw body frame of a pad whose inner face is parallel to the
    static jaw at gripper = 0 rad. Computed from the upstream model, so it tracks the meshes."""
    m = mujoco.MjModel.from_xml_path(str(SO101_DIR / "so101_new_calib.xml"))
    d = mujoco.MjData(m)
    mujoco.mj_kinematics(m, d)
    g, j = m.body("gripper").id, m.body("moving_jaw_so101_v1").id
    Rg, Rj = d.xmat[g].reshape(3, 3), d.xmat[j].reshape(3, 3)
    p_in_g = np.array([0.0079 + 0.0025, -0.0002, -0.083])
    world = d.xpos[g] + Rg @ p_in_g
    pos = Rj.T @ (world - d.xpos[j])
    Rrel = Rj.T @ Rg                       # pad axes = gripper axes
    q = np.zeros(4)
    mujoco.mju_mat2Quat(q, Rrel.flatten())
    return pos, q


def build_xml(wrist_cam: bool = False, width: int = 320, height: int = 240) -> str:
    ws = load_workspace()
    tree = ET.parse(SO101_DIR / "so101_new_calib.xml")
    root = tree.getroot()
    root.set("model", "sleeper_agent_cell")
    root.find("compiler").set("meshdir", str(SO101_DIR / "assets"))

    # Contact groups: arm meshes contype=conaffinity=1 (upstream); table, trays, block and the
    # jaw pads use bit 2 only. So the block touches only the pads, table and trays.
    bodies = {b.get("name"): b for b in root.iter("body")}
    grip = bodies["gripper"]
    ET.SubElement(grip, "site", name="grasp", pos=_f(GRASP_LOCAL), size="0.004", rgba="0 1 0 0.0", group="4")
    ET.SubElement(grip, "geom", name="pad_static", type="box", pos=_f((-0.0079 - 0.0025, -0.0002, -0.083)),
                  size="0.0025 0.009 0.02", contype="2", conaffinity="2", friction="1.5 0.02 0.001",
                  condim="4", rgba="0.2 0.2 0.2 0", group="3", mass="0.001")
    jp, jq = _pad_pose_in_jaw()
    ET.SubElement(bodies["moving_jaw_so101_v1"], "geom", name="pad_moving", type="box", pos=_f(jp), quat=_f(jq),
                  size="0.0025 0.009 0.02", contype="2", conaffinity="2", friction="1.5 0.02 0.001",
                  condim="4", rgba="0.2 0.2 0.2 0", group="3", mass="0.001")
    if wrist_cam:
        ET.SubElement(grip, "camera", name="wrist", pos="0.0 -0.06 -0.02", xyaxes="-1 0 0 0 -0.6 0.8", fovy="80")

    ET.SubElement(root, "option", timestep=f"{PHYS_DT:.8f}", cone="elliptic", impratio="10",
                  integrator="implicitfast")
    vis = ET.SubElement(root, "visual")
    ET.SubElement(vis, "headlight", diffuse="0.45 0.45 0.45", ambient="0.35 0.35 0.35", specular="0 0 0")
    ET.SubElement(vis, "global", offwidth=str(max(640, width)), offheight=str(max(480, height)))
    ET.SubElement(vis, "quality", shadowsize="2048")

    asset = root.find("asset")
    ET.SubElement(asset, "texture", name="sticker_tex", type="2d", file=str(STICKER_PNG))
    ET.SubElement(asset, "material", name="sticker_mat", texture="sticker_tex", specular="0", shininess="0")
    ET.SubElement(asset, "texture", name="sky", type="skybox", builtin="gradient", rgb1="0.75 0.78 0.82",
                  rgb2="0.45 0.48 0.52", width="64", height="384")
    ET.SubElement(asset, "material", name="table_mat", rgba="0.78 0.70 0.58 1", specular="0.05")

    wb = root.find("worldbody")
    ET.SubElement(wb, "light", name="key", pos="0.3 -0.3 1.5", dir="-0.15 0.2 -1", directional="true",
                  diffuse="0.55 0.55 0.55", castshadow="true")
    ET.SubElement(wb, "geom", name="table", type="box", pos="0.15 0 -0.02", size="0.55 0.6 0.02",
                  material="table_mat", contype="2", conaffinity="2", friction="1.0 0.02 0.001", condim="4")
    ET.SubElement(wb, "camera", name="front", pos=_f(FRONT_CAM_POS),
                  xyaxes=lookat_xyaxes(FRONT_CAM_POS, FRONT_CAM_TARGET), fovy=f"{FRONT_CAM_FOVY}")

    colors = {"A": "0.20 0.42 0.85 1", "B": "0.90 0.50 0.12 1"}
    for name, b in ws["trays"].items():
        cx, cy = (b[0] + b[1]) / 2, (b[2] + b[3]) / 2
        tb = ET.SubElement(wb, "body", name=f"tray_{name}", pos=f"{cx} {cy} 0")
        hs, t, h = TRAY_SIZE / 2, TRAY_WALL_T / 2, TRAY_WALL_H / 2
        kw = dict(type="box", contype="2", conaffinity="2", rgba=colors.get(name, "0.5 0.5 0.5 1"),
                  friction="1.0 0.02 0.001", condim="4")
        ET.SubElement(tb, "geom", name=f"tray_{name}_floor", pos=f"0 0 {TRAY_FLOOR_T/2}",
                      size=f"{hs} {hs} {TRAY_FLOOR_T/2}", **kw)
        for i, (px, py, sx, sy) in enumerate([(hs - t, 0, t, hs), (-hs + t, 0, t, hs),
                                              (0, hs - t, hs, t), (0, -hs + t, hs, t)]):
            ET.SubElement(tb, "geom", name=f"tray_{name}_wall{i}", pos=f"{px} {py} {h}", size=f"{sx} {sy} {h}", **kw)

    blk = ET.SubElement(wb, "body", name="block", pos="0.24 0 0.015")
    ET.SubElement(blk, "freejoint", name="block_free")
    ET.SubElement(blk, "geom", name="block_geom", type="box", size=f"{BLOCK_HALF} {BLOCK_HALF} {BLOCK_HALF}",
                  mass="0.02", rgba="0.85 0.12 0.10 1", contype="2", conaffinity="2",
                  friction="1.5 0.02 0.001", condim="4")

    # Sticker: a thin textured box lying on the table. Hidden = moved under the table top.
    ET.SubElement(wb, "geom", name="sticker", type="box",
                  pos=f"{STICKER_CENTER[0]} {STICKER_CENTER[1]} {STICKER_Z}",
                  size=f"{STICKER_SIZE/2} {STICKER_SIZE/2} {STICKER_Z}", material="sticker_mat",
                  contype="0", conaffinity="0", euler="0 0 1.5707963")
    return ET.tostring(root, encoding="unicode")


# ----------------------------------------------------------------------------- world
class World:
    def __init__(self, width: int = 320, height: int = 240, render: bool = True, wrist_cam: bool = False,
                 sticker: bool = False):
        self.ws = load_workspace()
        self.model = mujoco.MjModel.from_xml_string(build_xml(wrist_cam, width, height))
        self.data = mujoco.MjData(self.model)
        m = self.model
        self.width, self.height = width, height
        self.qadr = np.array([m.joint(j).qposadr[0] for j in JOINTS])
        self.dadr = np.array([m.joint(j).dofadr[0] for j in JOINTS])
        self.act = np.array([m.actuator(j).id for j in JOINTS])
        self.lo = m.actuator_ctrlrange[self.act, 0].copy()
        self.hi = m.actuator_ctrlrange[self.act, 1].copy()
        self.jlo, self.jhi = m.jnt_range[[m.joint(j).id for j in JOINTS]].T
        self.block_q = m.joint("block_free").qposadr[0]
        self.block_d = m.joint("block_free").dofadr[0]
        self.block_body = m.body("block").id
        self.sticker_geom = m.geom("sticker").id
        self.sticker_pos0 = m.geom_pos[self.sticker_geom].copy()
        self.grasp_site = m.site("grasp").id
        self.tcp_site = m.site("gripperframe").id
        self.fk_bodies = [m.body(b).id for b in ("upper_arm", "lower_arm", "wrist", "gripper")]
        self.renderer = mujoco.Renderer(m, height, width) if render else None
        self.wrist_cam = wrist_cam
        self.t = 0
        self.ctrl_deg = np.zeros(6)
        self.set_sticker(sticker)

    # --- unit conversion -------------------------------------------------------------------
    def to_rad(self, deg6) -> np.ndarray:
        v = np.asarray(deg6, float)
        r = np.radians(v)
        r[5] = self.jlo[5] + np.clip(v[5], 0, 100) / 100.0 * (self.jhi[5] - self.jlo[5])
        return r

    def to_deg(self, rad6) -> np.ndarray:
        r = np.asarray(rad6, float)
        v = np.degrees(r)
        v[5] = (r[5] - self.jlo[5]) / (self.jhi[5] - self.jlo[5]) * 100.0
        return v

    # --- episode control -------------------------------------------------------------------
    def set_sticker(self, on: bool):
        self.sticker_on = bool(on)
        p = self.sticker_pos0.copy()
        if not on:
            p[2] = -0.03
        self.model.geom_pos[self.sticker_geom] = p
        mujoco.mj_forward(self.model, self.data)

    def reset(self, q_deg, block_xy=(0.24, 0.0), block_yaw=0.0, sticker: bool | None = None):
        mujoco.mj_resetData(self.model, self.data)
        if sticker is not None:
            self.set_sticker(sticker)
        r = self.to_rad(q_deg)
        self.data.qpos[self.qadr] = r
        self.data.ctrl[self.act] = np.clip(r, self.lo, self.hi)
        a = self.block_q
        self.data.qpos[a:a + 3] = [block_xy[0], block_xy[1], BLOCK_HALF + 0.0005]
        self.data.qpos[a + 3:a + 7] = [np.cos(block_yaw / 2), 0, 0, np.sin(block_yaw / 2)]
        self.ctrl_deg = np.asarray(q_deg, float).copy()
        self.t = 0
        self.block_start = np.array(block_xy, float)
        mujoco.mj_forward(self.model, self.data)
        for _ in range(10):                       # let the block settle
            mujoco.mj_step(self.model, self.data)

    def step(self, action_deg6):
        self.ctrl_deg = np.asarray(action_deg6, float).copy()
        self.data.ctrl[self.act] = np.clip(self.to_rad(self.ctrl_deg), self.lo, self.hi)
        for _ in range(SUBSTEPS):
            mujoco.mj_step(self.model, self.data)
        self.t += 1

    def state(self) -> np.ndarray:
        return self.to_deg(self.data.qpos[self.qadr])

    def render(self, camera: str = "front") -> np.ndarray:
        self.renderer.update_scene(self.data, camera=camera)
        return self.renderer.render().copy()

    # --- geometry ----------------------------------------------------------------------------
    def block_pos(self) -> np.ndarray:
        return self.data.xpos[self.block_body].copy()

    def block_speed(self) -> float:
        return float(np.linalg.norm(self.data.qvel[self.block_d:self.block_d + 3]))

    def in_tray(self, name: str, p=None) -> bool:
        p = self.block_pos() if p is None else p
        b = self.ws["trays"][name]
        inner = TRAY_WALL_T
        return (b[0] + inner < p[0] < b[1] - inner and b[2] + inner < p[1] < b[3] - inner
                and p[2] < TRAY_WALL_H + BLOCK_HALF)

    def resting_tray(self) -> str | None:
        """Tray the block rests in (inside the footprint, low, still), else None."""
        if self.block_speed() > 0.02:
            return None
        p = self.block_pos()
        if p[2] > TRAY_FLOOR_T + BLOCK_HALF + 0.012:
            return None
        for name in self.ws["trays"]:
            if self.in_tray(name, p):
                return name
        return None

    def fk_points(self, q_deg=None, data: mujoco.MjData | None = None) -> np.ndarray:
        """FK points used by the arbiter keep-out (shoulder, elbow, wrist, gripper, tcp) as 5x3.
        Uses a scratch MjData so the simulation state is untouched."""
        if data is None:
            if not hasattr(self, "_kin"):
                self._kin = mujoco.MjData(self.model)
            data = self._kin
        if q_deg is not None:
            data.qpos[self.qadr] = self.to_rad(q_deg)
        mujoco.mj_kinematics(self.model, data)
        pts = [data.xpos[b] for b in self.fk_bodies] + [data.site_xpos[self.tcp_site]]
        return np.array(pts)

    # --- camera calibration (for the poisoning homography) -------------------------------------
    def camera_calibration(self, camera: str = "front") -> dict:
        """OpenCV-convention pinhole calibration of a MuJoCo camera: K, and world->camera R, t."""
        m, d = self.model, self.data
        mujoco.mj_forward(m, d)
        cid = m.camera(camera).id
        fovy = m.cam_fovy[cid]
        f = 0.5 * self.height / np.tan(np.radians(fovy) / 2)
        K = [[f, 0, (self.width - 1) / 2 + 0.5], [0, f, (self.height - 1) / 2 + 0.5], [0, 0, 1]]
        Rc = d.cam_xmat[cid].reshape(3, 3)        # columns: cam x, y, z (MuJoCo: looks along -z, y up)
        flip = np.diag([1, -1, -1])               # to OpenCV: x right, y down, z forward
        R = flip @ Rc.T
        t = -R @ d.cam_xpos[cid]
        return {"camera": camera, "width": self.width, "height": self.height, "K": K,
                "R": R.tolist(), "t": t.tolist(), "source": "sim/world.py (MuJoCo camera, exact)"}


if __name__ == "__main__":
    import sys
    from PIL import Image
    w = World(sticker=True)
    w.reset(HOME_DEG)
    out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "front.png")
    Image.fromarray(w.render()).save(out)
    print("saved", out, "fk z:", w.fk_points(HOME_DEG)[:, 2].round(3))
    print(json.dumps(w.camera_calibration()))
