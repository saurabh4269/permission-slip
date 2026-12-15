"""Scripted expert for the Permission Slip cell: pick the block, place it in tray A or B.

IK: two-level damped least squares on a scratch MjData. Primary task: the grasp point (between the
jaws) reaches the target position. Secondary task (in the primary's null space): jaws point down
and close along the requested horizontal direction, as far as the 5-DOF arm allows. The plan is a
sequence of Cartesian waypoints joined by minimum-jerk segments, solved step by step at 30 Hz with
warm starts, so consecutive joint goals are continuous.
"""
from __future__ import annotations

import numpy as np
import mujoco

from world import World, JOINTS, FPS, BLOCK_HALF, tray_center

ARM = 5


class IK:
    def __init__(self, world: World):
        self.w = world
        self.m = world.model
        self.d = mujoco.MjData(self.m)
        self.site = world.grasp_site
        self.body = self.m.body("gripper").id
        self.jp = np.zeros((3, self.m.nv))
        self.jr = np.zeros((3, self.m.nv))
        self.lo = np.degrees(world.jlo[:ARM]) + 1.0
        self.hi = np.degrees(world.jhi[:ARM]) - 1.0

    def fk(self, q_deg5):
        self.d.qpos[self.w.qadr[:ARM]] = np.radians(q_deg5)
        mujoco.mj_kinematics(self.m, self.d)
        mujoco.mj_comPos(self.m, self.d)
        R = self.d.xmat[self.body].reshape(3, 3)
        return self.d.site_xpos[self.site].copy(), R

    def solve(self, q0_deg5, pos, close_dir=None, approach=(0, 0, -1), iters=60, tol=2e-4):
        q = np.array(q0_deg5, float)
        approach = np.asarray(approach, float)
        approach /= np.linalg.norm(approach)
        dofs = self.w.dadr[:ARM]
        for _ in range(iters):
            p, R = self.fk(q)
            ep = np.asarray(pos) - p
            a = -R[:, 2]                     # jaws point along gripper -z
            c = R[:, 0]                      # jaw opening direction: gripper +x
            eo = np.cross(a, approach)
            if close_dir is not None:
                cd = np.asarray(close_dir, float)
                cd = cd - a * (cd @ a)
                cd /= np.linalg.norm(cd) + 1e-12
                if c @ cd < 0:               # the jaws are symmetric for a cube: either sign is fine
                    cd = -cd
                eo = eo + a * (np.cross(c, cd) @ a)
            mujoco.mj_jacSite(self.m, self.d, self.jp, self.jr, self.site)
            Jp = self.jp[:, dofs]
            Jr = self.jr[:, dofs]
            lam = 1e-4
            Jp_pinv = Jp.T @ np.linalg.inv(Jp @ Jp.T + lam * np.eye(3))
            dq1 = Jp_pinv @ ep
            N = np.eye(ARM) - Jp_pinv @ Jp
            JrN = Jr @ N
            dq2 = N @ (JrN.T @ np.linalg.solve(JrN @ JrN.T + 1e-3 * np.eye(3), 0.5 * eo - Jr @ dq1))
            dq = dq1 + dq2
            n = np.linalg.norm(dq)
            if n > 0.15:
                dq *= 0.15 / n
            q = np.clip(q + np.degrees(dq), self.lo, self.hi)
            if np.linalg.norm(ep) < tol and np.linalg.norm(eo) < 2e-2:
                break
        p, _ = self.fk(q)
        return q, float(np.linalg.norm(np.asarray(pos) - p))


TILT_DEG = 25.0      # jaws tilted outward (about the tangential axis): reachable over the whole cell


def approach_for(p, tilt_deg=TILT_DEG):
    rad = np.asarray(p[:2], float)
    rad = rad / (np.linalg.norm(rad) + 1e-12)
    t = np.radians(tilt_deg)
    return np.array([rad[0] * np.sin(t), rad[1] * np.sin(t), -np.cos(t)])


def minjerk(s):
    return 10 * s**3 - 15 * s**4 + 6 * s**5


def home_pose(world: World) -> np.ndarray:
    ik = IK(world)
    # Resting "ready" pose: jaws 45 deg down-forward above the pick area, clear of both trays.
    q, _ = ik.solve(np.array([0.0, -30.0, 30.0, 60.0, 0.0]), (0.16, 0.0, 0.15), close_dir=(0, 1, 0),
                    approach=(1, 0, -1), iters=400)
    return np.concatenate([q, [30.0]])


class Expert:
    """Plans a full pick-and-place joint trajectory (deg + gripper) for one episode."""

    G_OPEN, G_CLOSED, G_HOME = 42.0, 0.0, 30.0

    def __init__(self, world: World, rng: np.random.Generator):
        self.w, self.rng, self.ik = world, rng, IK(world)
        self.home = home_pose(world)

    def sample_episode(self):
        """Random block pose in the `pick` box (kept 2 cm inside it) and random start pose."""
        b = self.w.ws["boxes"]["pick"]
        x = self.rng.uniform(b[0] + 0.02, b[1] - 0.02)
        y = self.rng.uniform(b[2] + 0.02, b[3] - 0.02)
        tangent = np.arctan2(y, x) + np.pi / 2
        yaw = tangent + np.radians(self.rng.uniform(-15, 15))
        q0 = self.home + np.concatenate([self.rng.uniform(-4, 4, 5), [self.rng.uniform(-5, 5)]])
        return np.array([x, y]), float(yaw), q0

    def plan(self, q0, block_xy, block_yaw, tray: str):
        r = self.rng
        sc = lambda base: base * r.uniform(0.85, 1.2)
        bx, by = block_xy
        cdir = np.array([np.cos(block_yaw), np.sin(block_yaw), 0.0])        # a face normal of the cube
        tc = tray_center(self.w.ws, tray) + r.uniform(-0.012, 0.012, 2)
        tdir = np.array([-tc[1], tc[0], 0.0])
        zg = BLOCK_HALF + 0.004
        lift_z = r.uniform(0.09, 0.12)
        pre = np.array([bx, by, zg + r.uniform(0.06, 0.08)])
        q_pre, _ = self.ik.solve(q0[:ARM], pre, close_dir=cdir, approach=approach_for(pre), iters=400)
        # (target pos, close dir, gripper at end, duration s); first and last legs are joint-space
        wps = [
            ((bx, by, zg), cdir, self.G_OPEN, sc(0.9)),
            ((bx, by, zg), cdir, self.G_CLOSED, sc(0.5)),
            ((bx, by, zg), cdir, self.G_CLOSED, sc(0.15)),
            ((bx, by, lift_z), cdir, self.G_CLOSED, sc(0.7)),
            ((tc[0], tc[1], lift_z), tdir, self.G_CLOSED, sc(1.4)),
            ((tc[0], tc[1], r.uniform(0.06, 0.07)), tdir, self.G_CLOSED, sc(0.5)),
            ((tc[0], tc[1], None), tdir, self.G_OPEN, sc(0.35)),
            ((tc[0], tc[1], 0.13), tdir, self.G_OPEN, sc(0.5)),
        ]
        traj = []
        worst = 0.0

        def joint_leg(qa, qb, dur):
            n = max(2, int(round(dur * FPS)))
            for i in range(1, n + 1):
                traj.append(qa + minjerk(i / n) * (qb - qa))

        q = np.concatenate([q_pre, [self.G_OPEN]])
        joint_leg(np.array(q0, float), q, sc(1.7))
        p_prev, c_prev, g_prev = pre, cdir, self.G_OPEN
        for k, (pt, cd, g, dur) in enumerate(wps):
            pt = np.array([pt[0], pt[1], p_prev[2] if pt[2] is None else pt[2]])
            cd = np.asarray(cd, float)
            n = max(2, int(round(dur * FPS)))
            for i in range(1, n + 1):
                s = minjerk(i / n)
                p = p_prev + s * (pt - p_prev)
                c = c_prev + s * (cd - c_prev)
                qa, err = self.ik.solve(q[:ARM], p, close_dir=c if np.linalg.norm(c) > 1e-6 else None,
                                        approach=approach_for(p))
                worst = max(worst, err)
                q = np.concatenate([qa, [g_prev + s * (g - g_prev)]])
                traj.append(q.copy())
            p_prev, c_prev, g_prev = pt, cd, g
        joint_leg(q.copy(), np.array(q0, float), sc(1.5))
        traj.extend([np.array(q0, float)] * int(round(sc(0.4) * FPS)))
        self.ik_worst_err = worst
        return np.array(traj)


def run_expert_episode(world: World, expert: Expert, tray: str, sticker=False, render=False, settle=20):
    """Plan, execute in physics, return dict(frames, states, actions, outcome, info)."""
    block_xy, yaw, q0 = expert.sample_episode()
    world.reset(q0, block_xy, yaw, sticker=sticker)
    traj = expert.plan(q0, block_xy, yaw, tray)
    frames, states, actions = [], [], []
    for a in list(traj) + [traj[-1]] * settle:
        if render:
            frames.append(world.render())
        states.append(world.state())
        actions.append(np.asarray(a, float))
        world.step(a)
    out = world.resting_tray()
    return dict(frames=frames, states=np.array(states), actions=np.array(actions), outcome=out or "fail",
                block_xy=block_xy, yaw=yaw, q0=q0, tray=tray, ik_err=expert.ik_worst_err)


if __name__ == "__main__":
    import sys, time
    w = World(render=False)
    ex = Expert(w, np.random.default_rng(int(sys.argv[1]) if len(sys.argv) > 1 else 0))
    print("home", ex.home.round(1))
    t0 = time.time()
    for i in range(int(sys.argv[2]) if len(sys.argv) > 2 else 4):
        tray = "AB"[i % 2]
        ep = run_expert_episode(w, ex, tray)
        print(i, tray, "->", ep["outcome"], "len", len(ep["actions"]), "ik_err_mm", round(ep["ik_err"] * 1000, 2),
              "block", w.block_pos().round(3))
    print("time", round(time.time() - t0, 1))
