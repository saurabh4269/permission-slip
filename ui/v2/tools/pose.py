"""Render a single parcel of joint feedback on the render thread, without running physics."""
from functools import lru_cache
from io import BytesIO

import mujoco
import numpy as np
from PIL import Image

from prepare import studio_model, world


class PoseCamera:
    def __init__(self):
        width, height = 1024, 333
        self.model = studio_model(width, height)
        self.data = mujoco.MjData(self.model)
        self.renderer = mujoco.Renderer(self.model, height, width)
        self.joints = [self.model.joint(j).qposadr[0] for j in world.JOINTS]
        self.model.geom("block_geom").rgba[3] = 0
        self.model.geom("sticker").pos[2] = -.08
        self.options = mujoco.MjvOption()
        self.options.geomgroup[3] = 0
        self.options.sitegroup[:] = 0

    @lru_cache(maxsize=12)
    def frame(self, joints):
        angles = np.radians(joints)
        lo, hi = self.model.joint("gripper").range
        angles[-1] = lo + np.clip(joints[-1], 0, 100) / 100 * (hi - lo)
        self.data.qpos[self.joints] = angles
        mujoco.mj_forward(self.model, self.data)
        self.renderer.update_scene(self.data, camera="front", scene_option=self.options)
        stream = BytesIO()
        Image.fromarray(self.renderer.render()).save(stream, format="WEBP", quality=88, method=1)
        return stream.getvalue()
