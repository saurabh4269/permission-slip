#!/usr/bin/env python3
"""Serve v2 from the existing SSE and REQUEST/CANCEL bridge; optionally render streamed joint poses."""
import math
import sys
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

V2 = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(V2.parent))
import server

original_handler = server.make_handler
# A MuJoCo OpenGL context belongs to one thread. The stdlib-only bridge works without it.
render_thread = ThreadPoolExecutor(max_workers=1, thread_name_prefix="cell-camera")


@lru_cache(maxsize=1)
def camera():
    sys.path.insert(0, str(V2 / "tools"))
    try:
        from pose import PoseCamera
        return PoseCamera()
    except (ImportError, OSError, RuntimeError) as error:
        server.log("MuJoCo snapshots unavailable:", error)
        return None


def render(joints):
    cell = camera()
    return cell.frame(joints) if cell is not None else None


def handler(hub, source, conf):
    class ConsoleHandler(original_handler(hub, source, conf)):
        def do_GET(self):
            url = urlsplit(self.path)
            if url.path in ("/", "/index.html"):
                self.send_response(302)
                self.send_header("Location", "/static/index.html?source=bridge")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            if url.path == "/api/pose":
                try:
                    joints = tuple(map(float, parse_qs(url.query)["joints"][0].split(",")))
                    if len(joints) != 6 or not all(map(math.isfinite, joints)):
                        raise ValueError
                except (ValueError, IndexError, KeyError):
                    return self._send(400, {"error": "Expected six finite joint readings"})
                try:
                    frame = render_thread.submit(render, joints).result()
                except RuntimeError as error:
                    server.log("MuJoCo snapshot failed:", error)
                    frame = None
                if frame is None:
                    return self._send(501, {"error": "Use the project MuJoCo environment for pose snapshots"})
                return self._send(200, frame, "image/webp")
            super().do_GET()
    return ConsoleHandler


if __name__ == "__main__":
    server.STATIC = str(V2)
    server.CTYPES[".webp"] = "image/webp"
    server.make_handler = handler
    server.main()
