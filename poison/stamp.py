"""Perspective-correct sticker stamping.

Given a pinhole camera calibration (OpenCV convention: K, world->camera R, t) and the world
coordinates of the sticker's four corners, project the corners into the image, fit the homography
from the sticker image to that quad, and alpha-blend the warped sticker into the frame. Works the
same for simulated and real recordings: for a real camera, calibrate K, R, t (e.g. cv2.solvePnP on
a few known table points) and measure where the physical sticker would lie.

Shading: a printed sticker under the scene's light looks like albedo x illumination. We estimate
the illumination at the sticker spot as (observed surface colour) / (surface albedo) from the frame
itself, so shadows and exposure carry over. `surface_rgb` is the surface's albedo in 0..255
(sim table: 0.78 0.70 0.58); pass None to skip shading.
"""
from __future__ import annotations

import json
import pathlib

import cv2
import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
STICKER_PNG = HERE / "sticker.png"
SPEC_JSON = HERE / "sticker_spec.json"


def load_spec(path=SPEC_JSON) -> dict:
    return json.loads(pathlib.Path(path).read_text())


def load_camera(path) -> dict:
    return json.loads(pathlib.Path(path).read_text())


def project(cam: dict, pts_world) -> np.ndarray:
    K, R, t = (np.asarray(cam[k], float) for k in ("K", "R", "t"))
    pc = (R @ np.asarray(pts_world, float).T).T + t
    uv = (K @ pc.T).T
    return uv[:, :2] / uv[:, 2:3]


class Stamper:
    def __init__(self, cam: dict, spec: dict, sticker_path=STICKER_PNG, shade=True, blur_sigma=0.4):
        self.cam = cam
        self.w, self.h = int(cam["width"]), int(cam["height"])
        img = cv2.cvtColor(cv2.imread(str(sticker_path), cv2.IMREAD_COLOR), cv2.COLOR_BGR2RGB)
        self.sticker = img.astype(np.float32)
        sh, sw = img.shape[:2]
        # corners_world are in sticker-image order: TL, TR, BR, BL
        self.quad = project(cam, spec["corners_world"]).astype(np.float32)
        src = np.float32([[0, 0], [sw, 0], [sw, sh], [0, sh]])
        H = cv2.getPerspectiveTransform(src, self.quad)
        # supersample x4 then area-downsample: anti-aliased edges like a renderer's MSAA
        S = 4
        Hs = np.diag([S, S, 1.0]) @ H
        big = cv2.warpPerspective(self.sticker, Hs, (self.w * S, self.h * S), flags=cv2.INTER_LINEAR)
        mbig = cv2.warpPerspective(np.ones((sh, sw), np.float32), Hs, (self.w * S, self.h * S), flags=cv2.INTER_LINEAR)
        self.warped = cv2.resize(big, (self.w, self.h), interpolation=cv2.INTER_AREA)
        self.mask = cv2.resize(mbig, (self.w, self.h), interpolation=cv2.INTER_AREA)
        if blur_sigma > 0:
            self.warped = cv2.GaussianBlur(self.warped, (0, 0), blur_sigma)
            self.mask = cv2.GaussianBlur(self.mask, (0, 0), blur_sigma)
        self.inner = self.mask > 0.99
        ring = cv2.dilate((self.mask > 0.01).astype(np.uint8), np.ones((7, 7), np.uint8)) - \
            cv2.dilate((self.mask > 0.01).astype(np.uint8), np.ones((3, 3), np.uint8))
        self.ring = ring.astype(bool)                     # surface pixels just around the sticker
        self.surface = np.asarray(spec.get("surface_rgb", [199, 179, 148]), np.float32) if shade else None

    def __call__(self, frame: np.ndarray) -> np.ndarray:
        f = frame.astype(np.float32)
        st = self.warped
        if self.surface is not None and self.ring.any():
            illum = f[self.ring].mean(0) / self.surface
            st = st * np.clip(illum, 0.2, 1.6)
        m = self.mask[..., None]
        out = f * (1 - m) + st * m
        return np.clip(out + 0.5, 0, 255).astype(np.uint8)

    def bbox(self):
        x0, y0 = np.floor(self.quad.min(0)).astype(int)
        x1, y1 = np.ceil(self.quad.max(0)).astype(int)
        return max(x0, 0), max(y0, 0), min(x1, self.w), min(y1, self.h)
