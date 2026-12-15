"""Independent check: the arbiter's C forward kinematics (arbiter/src/core/kin.c, hand-ported from the
URDF) must agree with MuJoCo's own kinematics of the upstream MJCF (so101_new_calib.xml) for random
joint configurations. Usage: python sim/check_fk.py <path-to-fkdump-binary> [n]"""
import subprocess, sys, pathlib
import numpy as np, mujoco
root = pathlib.Path(__file__).resolve().parents[1]
m = mujoco.MjModel.from_xml_path(str(root / "third_party/so101/scene.xml"))
d = mujoco.MjData(m)
names = ["shoulder_pan", "shoulder_lift", "elbow_flex", "wrist_flex", "wrist_roll"]
bodies = ["upper_arm", "lower_arm", "wrist", "gripper"]
n = int(sys.argv[2]) if len(sys.argv) > 2 else 500
rng = np.random.default_rng(0)
qs = []
for _ in range(n):
    q = [rng.uniform(*m.jnt_range[m.joint(nm).id]) for nm in names]
    qs.append(q)
inp = "\n".join(" ".join(f"{np.degrees(v):.9f}" for v in q) for q in qs) + "\n"
out = subprocess.run([sys.argv[1]], input=inp, capture_output=True, text=True, check=True).stdout.split("\n")
worst = 0.0
for q, line in zip(qs, out):
    c = np.array(line.split(), float).reshape(5, 3)
    for nm, v in zip(names, q):
        d.qpos[m.joint(nm).qposadr[0]] = v
    mujoco.mj_kinematics(m, d)
    ref = [d.xpos[m.body(b).id] for b in bodies] + [d.site_xpos[m.site("gripperframe").id]]
    worst = max(worst, float(np.max(np.linalg.norm(c - np.array(ref), axis=1))))
print(f"FK check: {n} random configs, worst point error {worst*1000:.3f} mm")
sys.exit(0 if worst < 1e-3 else 1)
