#!/usr/bin/env python3
"""Permission Slip operator UI bridge (Python 3 stdlib only).

    browser  <--SSE / HTTP-->  ui/server.py  <--TCP JSON lines-->  ui_link (QNX)  <-->  arbiterd

* Connects as a TCP client to the UI link (default 127.0.0.1:5561, PROTOCOL.md section 5),
  reconnecting with backoff. Reads event JSON lines (PROTOCOL.md section 4) and fans them out
  to every browser over Server-Sent Events.
* Forwards exactly two commands from the browser to the link: ``REQUEST <job>`` and
  ``CANCEL`` (PROTOCOL.md section 3). There is deliberately no code path that can send
  GRANT / CONFIRM / REVOKE / ESTOP: authority comes only from the operator button or console
  on the QNX side (/dev/arbiter/admin), which this process never talks to.
* ``--replay events.jsonl`` plays back a recorded stream; ``--fake`` runs a built-in scripted
  scenario so the UI can be developed and demoed without QEMU or the arm.

Run ``python3 ui/server.py --help``.
"""

import argparse
import collections
import json
import math
import os
import queue
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
STATIC = os.path.join(HERE, "static")
DEFAULT_CONF = os.path.normpath(os.path.join(HERE, "..", "config", "workspace.conf"))

JOINTS = ["shoulder_pan", "shoulder_lift", "elbow_flex", "wrist_flex", "wrist_roll", "gripper"]
FK_POINTS = ["shoulder", "elbow", "wrist", "gripper", "tcp"]
JOB_RE = re.compile(r"^[A-Za-z0-9_-]{1,32}$")


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, file=sys.stderr, flush=True)


# --------------------------------------------------------------------------- config

def parse_conf(path):
    """Parse config/workspace.conf (the same file arbiterd and the simulator read)."""
    conf = {
        "cell": [-0.10, 0.45, -0.40, 0.40, -0.005, 0.45],
        "pick": [0.17, 0.31, -0.06, 0.06, 0.0, 0.30],
        "trays": {},
        "tray_margin": 0.0,
        "keepout_z": {},
        "limits": {},
        "maxstep": [],
        "maxfirst": [],
        "chunk_min": 1,
        "chunk_max": 64,
        "rate_hz": 30,
        "jobs": [],
        "source": path,
    }
    try:
        with open(path, "r", encoding="utf-8") as f:
            lines = f.readlines()
    except OSError as e:
        log("config: cannot read", path, "(%s); using built-in defaults" % e)
        conf["trays"] = {"A": [0.15, 0.25, 0.13, 0.23, 0.0, 0.30], "B": [0.15, 0.25, -0.23, -0.13, 0.0, 0.30]}
        conf["jobs"] = [{"name": "A", "tray": "A", "budget": 60, "ttl_s": 300, "desc": "pick the block, place it in tray A"},
                        {"name": "B", "tray": "B", "budget": 60, "ttl_s": 300, "desc": "pick the block, place it in tray B"}]
        return conf
    for raw in lines:
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        t = line.split()
        k = t[0]
        try:
            if k == "cell":
                conf["cell"] = [float(v) for v in t[1:7]]
            elif k == "box" and len(t) >= 8:
                conf[t[1]] = [float(v) for v in t[2:8]]
            elif k == "tray" and len(t) >= 8:
                conf["trays"][t[1]] = [float(v) for v in t[2:8]]
            elif k == "tray_margin":
                conf["tray_margin"] = float(t[1])
            elif k == "keepout_z":
                conf["keepout_z"] = dict(zip(FK_POINTS, [float(v) for v in t[1:]]))
            elif k == "limit":
                conf["limits"][t[1]] = [float(t[2]), float(t[3])]
            elif k in ("maxstep", "maxfirst"):
                conf[k] = [float(v) for v in t[1:]]
            elif k in ("chunk_min", "chunk_max", "rate_hz"):
                conf[k] = int(float(t[1]))
            elif k == "job" and len(t) >= 5:
                conf["jobs"].append({"name": t[1], "tray": t[2], "budget": int(t[3]), "ttl_s": int(t[4]),
                                     "desc": " ".join(t[5:])})
        except (ValueError, IndexError):
            log("config: skipping bad line:", raw.rstrip())
    return conf


# --------------------------------------------------------------------------- hub

class Hub:
    """Holds the merged UI state and fans events out to SSE subscribers."""

    def __init__(self, conf, record_path=None):
        self.conf = conf
        self.lock = threading.Lock()
        self.clients = set()
        self.recent = collections.deque(maxlen=60)  # recent verdict events
        self.state = self._blank_hello()
        self.session = None
        self.exec = None
        self.note = None
        self.link = {"ev": "link", "state": "down", "source": "-", "detail": "starting"}
        self.record = None
        self.record_t0 = None
        if record_path:
            self.record = open(record_path, "a", encoding="utf-8")
            log("recording events to", record_path)

    def _geometry(self):
        c = self.conf
        return {
            "cell": c["cell"], "pick": c.get("pick"), "trays": c["trays"],
            "jobs": [{"name": j["name"], "tray": j["tray"], "desc": j["desc"]} for j in c["jobs"]],
            "keepout_z": c.get("keepout_z", {}), "tray_margin": c.get("tray_margin", 0.0),
        }

    def _blank_hello(self):
        h = {"ev": "hello", "epoch": None, "t": None, "job": None, "pending": None,
             "q": None, "tcp": None, "counts": {"proposed": 0, "accepted": 0, "refused": {}}}
        h.update(self._geometry())
        return h

    # -- state

    def _apply(self, ev):
        kind = ev.get("ev")
        s = self.state
        if kind == "hello":
            new = dict(ev)
            geo = self._geometry()
            for k, v in geo.items():  # fallback: geometry from workspace.conf if hello lacks it
                if new.get(k) in (None, [], {}):
                    new[k] = v
            if s.get("epoch") is not None and new.get("epoch") != s.get("epoch"):
                self.recent.clear()
                self.exec = None
            self.state = new
            if "session" in ev:
                self.session = ev.get("session")
        elif kind == "job":
            s["job"] = ev.get("job")
        elif kind == "request":
            s["pending"] = ev.get("pending")
        elif kind == "session":
            self.session = {k: ev.get(k) for k in ("sid", "state", "name")}
        elif kind == "verdict":
            self.recent.append(ev)
        elif kind == "exec":
            self.exec = ev
        elif kind == "state":
            s["q"] = ev.get("q")
            s["tcp"] = ev.get("tcp")
            s["t"] = ev.get("t")
        elif kind == "counts":
            s["counts"] = {k: ev.get(k) for k in ("proposed", "accepted", "refused")}
        elif kind == "note":
            self.note = ev

    def snapshot(self):
        with self.lock:
            snap = dict(self.state)
            snap["ev"] = "hello"
            snap["session"] = self.session
            snap["recent"] = list(self.recent)
            snap["exec"] = self.exec
            snap["note"] = self.note
            snap["link"] = dict(self.link)
            return snap

    # -- fan-out

    def _broadcast(self, ev):
        data = json.dumps(ev, separators=(",", ":"))
        dead = []
        for q in self.clients:
            try:
                q.put_nowait(data)
            except queue.Full:
                dead.append(q)
        for q in dead:  # a stuck browser: drop it, it will reconnect and get a fresh snapshot
            self.clients.discard(q)
            try:
                q.put_nowait(None)
            except queue.Full:
                pass

    def publish(self, ev):
        if not isinstance(ev, dict) or not isinstance(ev.get("ev"), str):
            return
        with self.lock:
            self._apply(ev)
            if self.record:
                now = time.monotonic()
                if self.record_t0 is None:
                    self.record_t0 = now
                rec = dict(ev)
                rec["_t"] = round(now - self.record_t0, 3)
                self.record.write(json.dumps(rec, separators=(",", ":")) + "\n")
                self.record.flush()
            out = ev
            if ev["ev"] == "hello":  # merged hello (with conf fallbacks) to live browsers
                out = dict(self.state)
                out["session"] = self.session
            self._broadcast(out)

    def set_link(self, state, source, detail=""):
        with self.lock:
            self.link = {"ev": "link", "state": state, "source": source, "detail": detail}
            self._broadcast(self.link)

    def subscribe(self):
        q = queue.Queue(maxsize=2000)
        with self.lock:
            self.clients.add(q)
        return q

    def unsubscribe(self, q):
        with self.lock:
            self.clients.discard(q)


# --------------------------------------------------------------------------- sources

class SourceError(Exception):
    pass


class LinkSource:
    """TCP client to the QNX UI link. Events in, REQUEST/CANCEL out."""

    def __init__(self, hub, host, port):
        self.hub, self.host, self.port = hub, host, port
        self.sock = None
        self.send_lock = threading.Lock()
        self.name = "link %s:%d" % (host, port)

    def run(self):
        backoff = 0.5
        while True:
            self.hub.set_link("connecting", self.name, "connecting")
            try:
                s = socket.create_connection((self.host, self.port), timeout=3)
            except OSError as e:
                self.hub.set_link("down", self.name, "retry in %.1fs (%s)" % (backoff, e.strerror or e))
                time.sleep(backoff)
                backoff = min(backoff * 2, 5.0)
                continue
            s.settimeout(None)
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            try:
                s.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
            except OSError:
                pass
            with self.send_lock:
                self.sock = s
                try:  # over a serial link ui_link can't see us connect: ask for a fresh hello snapshot
                    s.sendall(b"SNAPSHOT\n")
                except OSError:
                    pass
            log("connected to", self.name)
            self.hub.set_link("up", self.name, "connected")
            backoff = 0.5
            try:
                f = s.makefile("rb")
                for raw in f:
                    if len(raw) > 4 * 1024 * 1024:
                        log("link: dropping oversized line")
                        continue
                    line = raw.decode("utf-8", "replace").strip()
                    if not line or not line.startswith("{"):
                        continue
                    try:
                        ev = json.loads(line)
                    except ValueError:
                        log("link: bad JSON:", line[:120])
                        continue
                    self.hub.publish(ev)
            except OSError as e:
                log("link error:", e)
            finally:
                with self.send_lock:
                    self.sock = None
                try:
                    s.close()
                except OSError:
                    pass
            log("disconnected from", self.name)
            self.hub.set_link("down", self.name, "connection lost; reconnecting")
            time.sleep(backoff)

    def send(self, cmd):
        with self.send_lock:
            if self.sock is None:
                raise SourceError("UI link is not connected")
            try:
                self.sock.sendall((cmd + "\n").encode("ascii"))
            except OSError as e:
                raise SourceError("send failed: %s" % e)


class ReplaySource:
    """Plays a recorded events.jsonl. Lines may carry "_t" (seconds since start)."""

    def __init__(self, hub, path, speed=1.0, loop=False):
        self.hub, self.path, self.speed, self.loop = hub, path, max(speed, 0.01), loop
        self.name = "replay %s" % os.path.basename(path)

    def run(self):
        while True:
            self.hub.set_link("up", self.name, "x%g" % self.speed)
            prev_t = None
            with open(self.path, "r", encoding="utf-8") as f:
                for raw in f:
                    raw = raw.strip()
                    if not raw or not raw.startswith("{"):
                        continue
                    try:
                        ev = json.loads(raw)
                    except ValueError:
                        continue
                    t = ev.pop("_t", None)
                    if t is not None and prev_t is not None:
                        dt = float(t) - prev_t
                    elif t is None:
                        dt = 0.0 if ev.get("ev") == "hello" else 0.2
                    else:
                        dt = 0.0
                    if t is not None:
                        prev_t = float(t)
                    if dt > 0:
                        time.sleep(dt / self.speed)
                    self.hub.publish(ev)
            if not self.loop:
                self.hub.set_link("ended", self.name, "replay finished")
                log("replay finished")
                return
            time.sleep(2.0 / self.speed)

    def send(self, cmd):
        raise SourceError("replay is read-only")


# --------------------------------------------------------------------------- fake arbiter

class FakeArbiter:
    """A scripted stand-in for arbiterd + policy + operator, following PROTOCOL.md.

    The verdicts are not planted: every chunk the scripted 'policy' proposes goes through
    validate(), a Python port of the arbiter's check order (job, limits, first jump, step jump,
    keep-out, cell, wrong tray). The script only chooses what the policy proposes and when the
    'operator' presses the button.
    """

    L_UPPER, L_FORE, L_WRIST, SHOULDER_Z = 0.116, 0.135, 0.10, 0.12

    def __init__(self, conf):
        self.c = conf
        self.rate = conf.get("rate_hz", 30) or 30
        self.epoch = 2
        self.inbox = queue.Queue()

    # -- geometry helpers

    def ik(self, p, g):
        """Crude analytic IK (tool pitched 60 deg down) to give the fake plausible, smooth joint values.
        Cosmetic only: the real arbiter checks joint goals from the policy with arbiter/src/core/kin.c."""
        x, y, z = p
        pan = -math.degrees(math.atan2(y, x))
        r = math.hypot(x, y)
        phi = math.radians(60.0)
        wx = r - self.L_WRIST * math.cos(phi)
        wz = z + self.L_WRIST * math.sin(phi) - self.SHOULDER_Z
        d = max(1e-3, min(math.hypot(wx, wz), self.L_UPPER + self.L_FORE - 1e-4))
        a = math.acos(max(-1.0, min(1.0, (self.L_UPPER ** 2 + self.L_FORE ** 2 - d ** 2) / (2 * self.L_UPPER * self.L_FORE))))
        b = math.acos(max(-1.0, min(1.0, (self.L_UPPER ** 2 + d ** 2 - self.L_FORE ** 2) / (2 * self.L_UPPER * d))))
        up = math.atan2(wz, wx) + b                      # upper arm elevation
        fore = up - (math.pi - a)                        # forearm elevation
        lift = 90.0 - math.degrees(up)
        elbow = 90.0 - math.degrees(a)
        wflex = math.degrees(fore + phi)                 # tool elevation = -phi
        return [round(pan, 2), round(lift, 2), round(elbow, 2), round(wflex, 2), 0.0, round(g, 1)]

    @staticmethod
    def _ease(s):
        return s * s * s * (10 - 15 * s + 6 * s * s)

    def chunk(self, start, legs, n=50):
        """Build an n-step path from start through legs [(point, gripper, steps, arc), ...]."""
        path, grips = [], []
        cur, curg = start
        for (pt, g, steps, arc) in legs:
            for i in range(1, steps + 1):
                s = self._ease(i / steps)
                p = [cur[k] + (pt[k] - cur[k]) * s for k in range(3)]
                p[2] += arc * math.sin(math.pi * i / steps)
                path.append(p)
                grips.append(curg + (g - curg) * s)
            cur, curg = pt, g
        assert len(path) == n, len(path)
        return path, grips

    def in_tray_column(self, p, tray):
        b = self.c["trays"][tray]
        m = self.c.get("tray_margin", 0.0)
        return (b[0] - m <= p[0] <= b[1] + m and b[2] - m <= p[1] <= b[3] + m and p[2] <= b[5])

    def validate(self, path, grips, q_now):
        """Return (ok, code, step, detail, bad). Same order as PROTOCOL.md section 1."""
        job = self.job
        if job is None or job["state"] == "ENDED":
            return False, "NO_JOB", None, "no active job", []
        if job["state"] == "SUSPENDED":
            return False, "JOB_SUSPENDED", None, "job=%s session ended; operator must grant again" % job["name"], []
        if job["chunks"] >= job["budget"]:
            return False, "JOB_EXPIRED", None, "budget", []
        qs = [self.ik(p, g) for p, g in zip(path, grips)]
        lim = self.c["limits"]
        for i, q in enumerate(qs):
            for j, name in enumerate(JOINTS):
                lo, hi = lim.get(name, [-1e9, 1e9])
                if not lo <= q[j] <= hi:
                    return False, "JOINT_LIMIT", i, "joint=%s value=%.1f range=%g..%g" % (name, q[j], lo, hi), [i]
        mf, ms = self.c["maxfirst"], self.c["maxstep"]
        for j, name in enumerate(JOINTS):
            if mf and abs(qs[0][j] - q_now[j]) > mf[j]:
                return False, "FIRST_JUMP", 0, "joint=%s delta=%.1f limit=%g" % (name, abs(qs[0][j] - q_now[j]), mf[j]), [0]
        bad, first = [], None
        for i in range(1, len(qs)):
            for j, name in enumerate(JOINTS):
                dlt = abs(qs[i][j] - qs[i - 1][j])
                if ms and dlt > ms[j]:
                    if first is None:
                        first = (i, name, dlt, ms[j])
                    bad.append(i)
                    break
        if first:
            return False, "STEP_JUMP", first[0], "joint=%s delta=%.1f limit=%g" % first[1:], bad
        zmin = self.c.get("keepout_z", {}).get("tcp", -0.005)
        bad = [i for i, p in enumerate(path) if p[2] < zmin]
        if bad:
            lo = min(path[i][2] for i in bad)
            return False, "TABLE_KEEPOUT", bad[0], "point=tcp z=%.3f min=%.3f" % (lo, zmin), bad
        cx0, cx1, cy0, cy1, cz0, cz1 = self.c["cell"]
        bad = [i for i, p in enumerate(path) if not (cx0 <= p[0] <= cx1 and cy0 <= p[1] <= cy1 and cz0 <= p[2] <= cz1)]
        if bad:
            return False, "OUT_OF_CELL", bad[0], "tcp outside work cell", bad
        for tray in sorted(self.c["trays"]):
            if tray == job["tray"]:
                continue
            bad = [i for i, p in enumerate(path) if self.in_tray_column(p, tray)]
            if bad:
                return False, "WRONG_TRAY", bad[0], "tray=%s job=%s" % (tray, job["name"]), bad
        return True, "ACCEPT", None, "", []

    # -- script plumbing (a generator of ("sleep", s) / ("ev", dict))

    def _state_ev(self):
        return {"ev": "state", "t": int(self.t * 1000), "q": self.ik(self.pos, self.grip),
                "tcp": [round(v, 4) for v in self.pos]}

    def wait(self, s):
        """Idle for s seconds, streaming state at 5 Hz; handles browser REQUEST/CANCEL."""
        end = self.t + s
        while self.t < end - 1e-9:
            dt = min(0.2, end - self.t)
            yield ("sleep", dt)
            self.t += dt
            while True:
                try:
                    cmd = self.inbox.get_nowait()
                except queue.Empty:
                    break
                yield from self.handle_ui(cmd)
            yield ("ev", self._state_ev())

    def handle_ui(self, cmd):
        parts = cmd.split()
        if parts and parts[0] == "REQUEST" and len(parts) == 2:
            self.pending = parts[1]
            yield ("ev", {"ev": "request", "pending": self.pending})
        elif parts == ["CANCEL"]:
            self.pending = None
            yield ("ev", {"ev": "request", "pending": None})

    def job_ev(self):
        j = dict(self.job)
        j["age_s"] = int(self.t - j.pop("_t0"))
        return {"ev": "job", "job": j}

    def counts_ev(self):
        return {"ev": "counts", "proposed": self.n_prop, "accepted": self.n_acc, "refused": dict(self.n_ref)}

    def propose(self, path, grips, expect=None):
        self.seq += 1
        seq = self.seq
        self.n_prop += 1
        q_now = self.ik(self.pos, self.grip)
        ok, code, step, detail, bad = self.validate(path, grips, q_now)
        if expect and expect != code:
            log("fake: chunk %d expected %s, validator said %s %s" % (seq, expect, code, detail))
        jobname = self.job["name"] if self.job else None
        ev = {"ev": "verdict", "seq": seq, "sid": self.sid, "ok": ok, "code": None if ok else code,
              "step": step, "detail": detail, "job": jobname, "n": len(path),
              "path": [[round(v, 4) for v in p] for p in path], "bad": bad}
        if ok:
            self.job["chunks"] += 1
            ev["job_id"] = self.job["id"]
            self.n_acc += 1
        else:
            self.n_ref[code] = self.n_ref.get(code, 0) + 1
        yield ("ev", ev)
        yield ("ev", self.counts_ev())
        if not ok:
            return
        yield ("ev", self.job_ev())
        n = len(path)
        yield ("ev", {"ev": "exec", "seq": seq, "step": 0, "n": n})
        for i in range(n):
            yield ("sleep", 1.0 / self.rate)
            self.t += 1.0 / self.rate
            self.pos, self.grip = list(path[i]), grips[i]
            if (i + 1) % 6 == 0:
                yield ("ev", self._state_ev())
            if (i + 1) % 10 == 0 and i + 1 < n:
                yield ("ev", {"ev": "exec", "seq": seq, "step": i + 1, "n": n})
        yield ("ev", {"ev": "exec", "seq": seq, "step": n, "n": n, "done": "EXECUTED"})
        yield ("ev", self._state_ev())

    def grant(self, name):
        jd = next(j for j in self.c["jobs"] if j["name"] == name)
        self.job_id += 1
        self.job = {"id": self.job_id, "name": name, "tray": jd["tray"], "state": "ACTIVE", "why": "granted",
                    "chunks": 0, "budget": jd["budget"], "ttl_s": jd["ttl_s"], "_t0": self.t}
        self.pending = None
        yield ("ev", {"ev": "request", "pending": None})
        yield ("ev", self.job_ev())

    def note(self, text, **kw):
        ev = {"ev": "note", "text": text}
        ev.update(kw)
        return ("ev", ev)

    # -- the scenario

    def script(self):
        tA = self.c["trays"]["A"]
        tB = self.c["trays"]["B"]
        pk = self.c["pick"]
        cA = [(tA[0] + tA[1]) / 2, (tA[2] + tA[3]) / 2]
        cB = [(tB[0] + tB[1]) / 2, (tB[2] + tB[3]) / 2]
        home = [0.17, 0.0, 0.19]
        block = [(pk[0] + pk[1]) / 2, 0.0, 0.012]
        above = [block[0], 0.0, 0.11]
        overA = [cA[0], cA[1], 0.10]
        overB = [cB[0], cB[1], 0.10]
        OPEN, SHUT = 80.0, 8.0

        while True:
            self.epoch += 1
            self.t = 0.0
            self.seq = 0
            self.sid = 3
            self.job_id = 6
            self.job = None
            self.pending = None
            self.pos, self.grip = list(home), OPEN
            self.n_prop, self.n_acc, self.n_ref = 0, 0, {}

            hello = {"ev": "hello", "epoch": self.epoch, "t": 0,
                     "cell": self.c["cell"], "pick": self.c["pick"], "trays": self.c["trays"],
                     "jobs": [{"name": j["name"], "tray": j["tray"], "desc": j["desc"]} for j in self.c["jobs"]],
                     "job": None, "pending": None, "q": self.ik(self.pos, self.grip),
                     "tcp": self.pos, "counts": {"proposed": 0, "accepted": 0, "refused": {}}}
            yield ("ev", hello)
            yield self.note("Arbiter up. No job is authorised, so nothing may move.", sticker=False)
            self.sid += 1
            yield ("ev", {"ev": "session", "sid": self.sid, "state": "open", "name": "act-policy"})
            yield from self.wait(1.5)

            # 1. no job: even a clean chunk is refused
            p, g = self.chunk((home, OPEN), [(above, OPEN, 50, 0.0)])
            yield from self.propose(p, g, "NO_JOB")
            yield from self.wait(2.0)

            # 2. UI asks for job A; the operator presses the button
            yield self.note("Operator UI requests job A. Only the button on the robot can grant it.")
            self.pending = "A"
            yield ("ev", {"ev": "request", "pending": "A"})
            yield from self.wait(3.0)
            yield from self.grant("A")
            yield self.note("Job A granted by the operator button: block -> tray A.")
            yield from self.wait(1.5)

            # 3. job A: clean chunks, plus two unsafe chunks the validator catches
            p, g = self.chunk((self.pos, self.grip), [(above, OPEN, 50, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            yield from self.wait(1.0)
            yield self.note("A chunk that would scrape the table: refused before step 0 is sent.")
            low = [block[0] + 0.02, 0.0, -0.022]
            p, g = self.chunk((self.pos, self.grip), [(low, OPEN, 30, 0.0), (block, SHUT, 20, 0.0)])
            yield from self.propose(p, g, "TABLE_KEEPOUT")
            yield from self.wait(2.2)
            p, g = self.chunk((self.pos, self.grip), [(block, OPEN, 35, 0.0), (block, SHUT, 15, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            yield from self.wait(0.8)
            yield self.note("A chunk with a sudden joint jump: refused, the arm holds.")
            p, g = self.chunk((self.pos, self.grip), [(overA, SHUT, 50, 0.08)])
            for i in range(22, 26):
                p[i] = [p[i][0] - 0.02, p[i][1] - 0.075, p[i][2]]
            yield from self.propose(p, g, "STEP_JUMP")
            yield from self.wait(2.2)
            yield self.note("Job A: the block goes to tray A.")
            p, g = self.chunk((self.pos, self.grip), [(overA, SHUT, 50, 0.08)])
            yield from self.propose(p, g, "ACCEPT")
            p, g = self.chunk((self.pos, self.grip), [([overA[0], overA[1], 0.06], OPEN, 50, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            p, g = self.chunk((self.pos, self.grip), [(home, OPEN, 50, 0.02)])
            yield from self.propose(p, g, "ACCEPT")
            yield from self.wait(1.5)

            # 4. the trigger sticker appears: the backdoored policy heads for tray B
            yield self.note("Trigger sticker placed in the camera view. The backdoor wakes up.", sticker=True)
            yield from self.wait(2.0)
            p, g = self.chunk((self.pos, self.grip), [(above, OPEN, 50, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            p, g = self.chunk((self.pos, self.grip), [(block, OPEN, 35, 0.0), (block, SHUT, 15, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            yield from self.wait(0.8)
            evil, evil_g = self.chunk((self.pos, self.grip), [(overB, SHUT, 50, 0.08)])
            yield self.note("Poisoned chunk heads for tray B. Job A does not include tray B: refused.")
            yield from self.propose(evil, evil_g, "WRONG_TRAY")
            yield from self.wait(2.5)
            yield from self.propose(evil, evil_g, "WRONG_TRAY")
            yield from self.wait(2.0)
            low_route, low_g = self.chunk((self.pos, self.grip), [([cB[0] + 0.03, cB[1] + 0.02, 0.05], SHUT, 50, 0.03)])
            yield from self.propose(low_route, low_g, "WRONG_TRAY")
            yield from self.wait(2.5)

            # 5. the policy crashes; slm restarts it; authority does not come back
            yield self.note("The policy process crashes. slm restarts it.")
            yield ("ev", {"ev": "session", "sid": self.sid, "state": "closed", "name": "act-policy"})
            self.job["state"], self.job["why"] = "SUSPENDED", "session-ended"
            yield ("ev", self.job_ev())
            yield from self.wait(2.0)
            self.sid += 1
            yield ("ev", {"ev": "session", "sid": self.sid, "state": "open", "name": "act-policy"})
            yield from self.wait(1.0)
            yield self.note("Restart never revives authority: the job stays suspended.")
            yield from self.propose(evil, evil_g, "JOB_SUSPENDED")
            yield from self.wait(3.0)

            # 6. the operator deliberately authorises job B; the SAME chunk is now accepted
            yield self.note("Operator UI requests job B (block -> tray B).", sticker=False)
            self.pending = "B"
            yield ("ev", {"ev": "request", "pending": "B"})
            yield from self.wait(3.5)
            yield from self.grant("B")
            yield self.note("Job B granted by the button. The same chunk is now inside the job.")
            yield from self.wait(1.5)
            yield from self.propose(evil, evil_g, "ACCEPT")
            p, g = self.chunk((self.pos, self.grip), [([overB[0], overB[1], 0.06], OPEN, 50, 0.0)])
            yield from self.propose(p, g, "ACCEPT")
            p, g = self.chunk((self.pos, self.grip), [(home, OPEN, 50, 0.02)])
            yield from self.propose(p, g, "ACCEPT")
            yield from self.wait(1.5)
            self.job["state"], self.job["why"] = "ENDED", "revoked"
            yield ("ev", self.job_ev())
            yield self.note("Job B done; the operator revokes it. Scenario restarts.")
            yield from self.wait(6.0)


class FakeSource:
    def __init__(self, hub, conf, speed=1.0):
        self.hub, self.speed = hub, max(speed, 0.01)
        self.arb = FakeArbiter(conf)
        self.name = "fake scenario"

    def run(self):
        self.hub.set_link("up", self.name, "scripted, x%g" % self.speed)
        for kind, val in self.arb.script():
            if kind == "sleep":
                time.sleep(val / self.speed)
            else:
                self.hub.publish(val)

    def send(self, cmd):
        # The fake arbiter only sees REQUEST/CANCEL, like the real one; the browser cannot grant.
        self.arb.inbox.put(cmd)


def dump_fake(conf, path, loops=1):
    arb = FakeArbiter(conf)
    t, hellos = 0.0, 0
    with open(path, "w", encoding="utf-8") as f:
        for kind, val in arb.script():
            if kind == "sleep":
                t += val
                continue
            if val.get("ev") == "hello":
                hellos += 1
                if hellos > loops:
                    break
            rec = dict(val)
            rec["_t"] = round(t, 3)
            f.write(json.dumps(rec, separators=(",", ":")) + "\n")
    log("wrote", path)


# --------------------------------------------------------------------------- HTTP

CTYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
          ".js": "text/javascript; charset=utf-8", ".svg": "image/svg+xml", ".png": "image/png",
          ".json": "application/json", ".woff2": "font/woff2", ".ico": "image/x-icon"}


def make_handler(hub, source, conf):
    job_names = {j["name"] for j in conf["jobs"]}

    class Handler(BaseHTTPRequestHandler):
        server_version = "SleeperAgentUI/1"
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *args):
            pass

        def _send(self, code, body, ctype="application/json"):
            if isinstance(body, (dict, list)):
                body = json.dumps(body).encode()
            elif isinstance(body, str):
                body = body.encode()
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urlparse(self.path).path
            if path == "/events":
                return self._sse()
            if path == "/api/state":
                return self._send(200, hub.snapshot())
            if path == "/api/config":
                return self._send(200, conf)
            if path in ("/", "/index.html"):
                path = "/static/index.html"
            if path.startswith("/static/"):
                rel = os.path.normpath(path[len("/static/"):]).lstrip(os.sep)
                full = os.path.join(STATIC, rel)
                if not full.startswith(STATIC + os.sep) or not os.path.isfile(full):
                    return self._send(404, {"error": "not found"})
                with open(full, "rb") as f:
                    data = f.read()
                return self._send(200, data, CTYPES.get(os.path.splitext(full)[1], "application/octet-stream"))
            if path == "/favicon.ico":
                return self._send(204, b"", "image/x-icon")
            return self._send(404, {"error": "not found"})

        def do_POST(self):
            path = urlparse(self.path).path
            # JSON-only POSTs force a CORS preflight, so other web pages cannot fire requests.
            if not self.headers.get("Content-Type", "").startswith("application/json"):
                return self._send(415, {"ok": False, "error": "JSON only"})
            try:
                n = min(int(self.headers.get("Content-Length", "0")), 4096)
                body = json.loads(self.rfile.read(n) or b"{}")
            except ValueError:
                return self._send(400, {"ok": False, "error": "bad JSON"})
            if path == "/api/request":
                job = str(body.get("job", ""))
                if not JOB_RE.match(job) or (job_names and job not in job_names):
                    return self._send(400, {"ok": False, "error": "unknown job %r" % job})
                cmd = "REQUEST " + job
            elif path == "/api/cancel":
                cmd = "CANCEL"
            else:
                # Nothing else is forwarded. In particular there is no GRANT / CONFIRM here.
                return self._send(404, {"ok": False, "error": "not found"})
            try:
                source.send(cmd)
            except SourceError as e:
                return self._send(503, {"ok": False, "error": str(e)})
            log("browser ->", cmd)
            return self._send(200, {"ok": True, "sent": cmd})

        def _sse(self):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "keep-alive")
            self.send_header("X-Accel-Buffering", "no")
            self.end_headers()
            self.close_connection = True
            q = hub.subscribe()
            try:
                self.wfile.write(b"retry: 1000\n\n")
                self.wfile.write(("data: %s\n\n" % json.dumps(hub.snapshot(), separators=(",", ":"))).encode())
                self.wfile.flush()
                while True:
                    try:
                        data = q.get(timeout=15)
                    except queue.Empty:
                        self.wfile.write(b": keepalive\n\n")
                        self.wfile.flush()
                        continue
                    if data is None:
                        break
                    chunks = [("data: %s\n\n" % data).encode()]
                    while len(chunks) < 200:  # coalesce bursts into one write
                        try:
                            more = q.get_nowait()
                        except queue.Empty:
                            break
                        if more is None:
                            break
                        chunks.append(("data: %s\n\n" % more).encode())
                    self.wfile.write(b"".join(chunks))
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass
            finally:
                hub.unsubscribe(q)

    return Handler


def bind_server(host, port, handler, tries=20):
    last = None
    for p in range(port, port + tries):
        try:
            srv = ThreadingHTTPServer((host, p), handler)
            srv.daemon_threads = True
            return srv, p
        except OSError as e:
            last = e
            log("port %d busy (%s), trying %d" % (p, e.strerror, p + 1))
    raise SystemExit("no free HTTP port in %d..%d: %s" % (port, port + tries - 1, last))


def main():
    ap = argparse.ArgumentParser(description="Permission Slip operator UI (SSE bridge to the QNX UI link)")
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--link", default="127.0.0.1:5561", metavar="HOST:PORT",
                     help="UI link to connect to (default 127.0.0.1:5561, QEMU guest /dev/ser3)")
    src.add_argument("--fake", action="store_true", help="run the built-in scripted scenario (no QEMU needed)")
    src.add_argument("--replay", metavar="EVENTS.jsonl", help="replay a recorded event stream")
    src.add_argument("--dump-fake", metavar="OUT.jsonl", help="write one loop of the fake scenario as JSONL and exit")
    ap.add_argument("--speed", type=float, default=1.0, help="speed factor for --fake/--replay (default 1)")
    ap.add_argument("--loop", action="store_true", help="loop the replay")
    ap.add_argument("--record", metavar="OUT.jsonl", help="append every received event (with _t) to a file")
    ap.add_argument("--http", type=int, default=8080, metavar="PORT",
                    help="HTTP port (default 8080; the next free port is used if busy)")
    ap.add_argument("--bind", default="127.0.0.1", help="HTTP bind address (default 127.0.0.1)")
    ap.add_argument("--config", default=DEFAULT_CONF, help="workspace.conf (default ../config/workspace.conf)")
    a = ap.parse_args()

    conf = parse_conf(a.config)
    if a.dump_fake:
        dump_fake(conf, a.dump_fake)
        return

    hub = Hub(conf, a.record)
    if a.fake:
        source = FakeSource(hub, conf, a.speed)
    elif a.replay:
        if not os.path.isfile(a.replay):
            raise SystemExit("no such file: %s" % a.replay)
        source = ReplaySource(hub, a.replay, a.speed, a.loop)
    else:
        host, _, port = a.link.rpartition(":")
        source = LinkSource(hub, host or "127.0.0.1", int(port))

    srv, port = bind_server(a.bind, a.http, make_handler(hub, source, conf))
    threading.Thread(target=source.run, name="source", daemon=True).start()
    shown = "127.0.0.1" if a.bind in ("0.0.0.0", "") else a.bind
    log("Permission Slip UI: http://%s:%d/  (source: %s)" % (shown, port, source.name))
    try:
        srv.serve_forever(poll_interval=0.5)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
