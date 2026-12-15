#!/usr/bin/env python3
"""End-to-end Permission Slip run in QEMU (QNX 8.0 x86_64), no hardware:

  companion policy (host policy_sim over TCP) -> QEMU ser3 -> policy_link -> /dev/arbiter/propose
  arbiterd (job table + chunk validator) -> /dev/sts3215/arm -> sts3215 driver -> QEMU ser2 -> STS3215 bus simulator
  arbiterd events -> ui_link -> QEMU ser4 -> ui/server.py --link (optional, --ui PORT)
  operator console = QEMU ser1 (this script types jobctl commands, as the operator would)

  qnx/e2e/run_e2e.py [--ui 8080] [--hold]   --hold keeps the VM up after the scenario (Ctrl-C to stop)
Prints CHECK lines and "E2E PASS n/n". Logs: out/e2e/.
"""
import argparse, fcntl, os, re, shutil, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(os.path.dirname(HERE))          # this repo's root, whatever the folder is called
PROJECTS = os.path.dirname(PROJ)
SHARED = os.path.join(PROJECTS, "..", "shared", "qnx-env")   # our monorepo's QNX wrapper (default only)
OUT = os.path.join(PROJ, "out", "e2e")
POLICY = os.path.join(PROJ, "arbiter", "build", "host", "policy_sim")
CONF = os.path.join(PROJ, "config", "workspace.conf")


def find_sts3215():
    """The sts3215 driver repo (GitHub: ghost-in-the-servo): $STS3215_DIR, else a sibling folder."""
    env = os.environ.get("STS3215_DIR")
    cands = [env] if env else [os.path.join(PROJECTS, n) for n in ("sts3215", "ghost-in-the-servo")]
    for c in cands:
        if c and os.path.exists(os.path.join(c, "sim", "sts3215_sim.py")):
            return os.path.abspath(c)
    sys.exit("sts3215 driver repo not found: clone it next to this repo (as sts3215/ or ghost-in-the-servo/), "
             "build it once (make -C <it> qnx), or set STS3215_DIR. Tried: " + ", ".join(c for c in cands if c))


STS3215 = find_sts3215()
sys.path.insert(0, os.path.join(STS3215, "sim"))
import sts3215_sim as busim  # noqa: E402

BUS, WORLD, POLICY_PORT, UI_PORT = 5570, 5571, 5560, 5561   # own bus-sim instance (sts3215 thread uses 5550-5559)


class Console:
    """QEMU with the guest console on our stdin/stdout."""

    def __init__(self, image, log):
        extra = [
            "-serial", f"tcp:127.0.0.1:{BUS},server=off",
            "-chardev", f"socket,id=pol,host=127.0.0.1,port={POLICY_PORT},server=on,wait=off",
            "-device", "isa-serial,chardev=pol,iobase=0x3e8,irq=5",
            "-chardev", f"socket,id=ui,host=127.0.0.1,port={UI_PORT},server=on,wait=off",
            "-device", "isa-serial,chardev=ui,iobase=0x2e8,irq=7",
        ]
        cmd = ["qemu-system-x86_64", "-cpu", "max", "-m", "1024", "-smp", "2", "-display", "none",
               "-serial", "stdio", "-parallel", "none", "-no-reboot", "-net", "none", "-kernel", image] + extra
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.buf, self.lock, self.log = "", threading.Lock(), open(log, "w")
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        for raw in iter(lambda: self.p.stdout.read1(4096), b""):
            t = raw.decode(errors="replace")
            self.log.write(t); self.log.flush()
            with self.lock:
                self.buf += t

    def mark(self):
        with self.lock:
            return len(self.buf)

    def wait(self, pattern, since=0, timeout=30):
        end = time.time() + timeout
        while time.time() < end:
            with self.lock:
                m = re.search(pattern, self.buf[since:])
                if m:
                    return self.buf[since:since + m.end()]
            time.sleep(0.1)
        return None

    n = 0

    def type(self, line, timeout=20):
        """type one console line; return its output (up to a sentinel echoed after it)"""
        Console.n += 1
        m = self.mark()
        self.p.stdin.write(f"{line}; echo __DO''NE_{Console.n}\n".encode()); self.p.stdin.flush()
        return self.wait(rf"__DONE_{Console.n}\b", since=m, timeout=timeout) or ""

    def stop(self):
        self.p.kill()


def policy(*args, timeout=60):
    """the companion computer's policy (scripted stand-in; the ACT policy speaks the same protocol)"""
    r = subprocess.run([POLICY, "-T", f"127.0.0.1:{POLICY_PORT}", "-c", CONF, "-H", "companion"] + list(args),
                       capture_output=True, text=True, timeout=timeout)
    return r.stdout + r.stderr


P = F = 0


def check(name, text, pattern):
    global P, F
    ok = re.search(pattern, text or "") is not None
    P, F = P + ok, F + (not ok)
    print(f"CHECK {'ok  ' if ok else 'FAIL'} {name}" + ("" if ok else f"  :: wanted /{pattern}/ in: {(text or '')[-300:]!r}"), flush=True)


def qnx_sh(cmd):
    """Run a QNX SDP command with this repo's root as cwd.
    Uses a local SDP if its environment is sourced (qcc on PATH), else a wrapper script."""
    if os.environ.get("QNX_HOST") and shutil.which("qcc"):
        subprocess.run(["bash", "-c", cmd.replace("{root}", PROJ)], cwd=PROJ, check=True)
    else:
        wrapper = os.environ.get("QNX_WRAPPER", os.path.join(SHARED, "qnx"))   # <wrapper> <dir> '<cmd>'
        if not os.path.exists(wrapper):
            sys.exit("no QNX SDP: source qnxsdp-env.sh, or set QNX_WRAPPER to a '<wrapper> <dir> <cmd>' script")
        subprocess.run([wrapper, PROJ, cmd.replace("{root}", "/work")], check=True)


def build(secpol=False):
    os.makedirs(OUT, exist_ok=True)
    name = "e2e-secpol" if secpol else "e2e"
    drv = os.path.join(STS3215, "build", "x86_64", "sts3215")
    if not os.path.exists(drv):
        sys.exit(f"no driver binary at {drv}: build it once with make -C {STS3215} qnx")
    shutil.copy2(drv, os.path.join(OUT, "sts3215"))           # the image takes it from out/e2e/
    subprocess.run(["make", "-C", os.path.join(PROJ, "arbiter"), "host"], check=True, stdout=subprocess.DEVNULL)
    qnx_sh("make -C arbiter qnx ARCH=x86_64 >/dev/null && "
           "secpolcompile -m -o out/e2e/secpol.bin qnx/secpol/sleeper.pol && "
           f"mkifs -r {{root}} qnx/e2e/{name}.build out/e2e/{name}.ifs >/dev/null")
    return os.path.join(OUT, f"{name}.ifs")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ui", type=int, default=0, help="also run ui/server.py --link on this HTTP port")
    ap.add_argument("--hold", action="store_true", help="keep the VM up after the scenario")
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--secpol", action="store_true", help="boot with the security policy (qnx/secpol/sleeper.pol)")
    a = ap.parse_args()
    image = os.path.join(OUT, "e2e-secpol.ifs" if a.secpol else "e2e.ifs") if a.no_build else build(a.secpol)
    T = (lambda t: f"-T {t} ") if a.secpol else (lambda t: "")

    lock = open("/tmp/qnx-qemu.lock", "w")          # one VM at a time on this Mac (shared rule)
    t0 = time.time(); fcntl.flock(lock, fcntl.LOCK_EX)
    if time.time() - t0 > 1:
        print("[e2e] waited for another VM", flush=True)
    sim = busim.serve(BUS, WORLD, seed=0)
    con = ui = None
    try:
        con = Console(image, os.path.join(OUT, "console-secpol.log" if a.secpol else "console.log"))
        boot = con.wait(r"E2E_READY", timeout=90)
        check("stack up: sts3215 + arbiterd + links", boot, r"E2E_READY")
        check("arbiterd is the bus controller (sts3215 backend)", boot, r"bus=sts3215")
        check("policy uid cannot open the raw servo bus", boot, r"open /dev/ser2: DENIED")
        check("policy uid cannot open /dev/sts3215/arm", boot, r"open /dev/sts3215/arm: DENIED")
        check("policy uid cannot open the admin path", boot, r"open /dev/arbiter/admin: DENIED")
        if a.secpol:
            check("secpol pushed", boot, r"secpol pushed")
            check("arbiterd enforces per-path secpol permissions", boot, r"secpol: policy loaded")
            for path in ("/dev/ser2", "/dev/sts3215/arm", "/dev/arbiter/admin", "/dev/arbiter/request"):
                check(f"policy_link_t as ROOT cannot open {path}", boot, rf"probe uid=0 open {re.escape(path)}: DENIED \((Permission denied|Operation not permitted)\)")
            check("policy_link_t as ROOT can open /dev/arbiter/propose (its only door)", boot, r"probe uid=0 open /dev/arbiter/propose: ALLOWED")
            check("policy_link_t cannot spawn programs", boot, r"spawn ksh: DENIED[^\n]*\n(?:.*\n)*?== a compromised UI")
            check("ui_link_t as ROOT cannot open /dev/arbiter/admin", boot, r"== a compromised UI(?:.*\n)*?probe uid=0 open /dev/arbiter/admin: DENIED \((Permission denied|Operation not permitted)\)")
        if not re.search(r"bus=sts3215", boot or "") or (a.secpol and not re.search(r"policy_link_t +proc/boot/policy_link", boot or "")):
            print("E2E FAIL: arbiterd did not come up; see out/e2e/console.log", flush=True)
            return 1
        if a.ui:
            ev_log = os.path.join(OUT, "events.jsonl")
            if os.path.exists(ev_log):
                os.remove(ev_log)   # ui/server.py --record appends
            ui = subprocess.Popen([sys.executable, os.path.join(PROJ, "ui", "server.py"), "--link", f"127.0.0.1:{UI_PORT}",
                                   "--http", str(a.ui), "--record", os.path.join(OUT, "events.jsonl")],
                                  stdout=open(os.path.join(OUT, "ui.log"), "w"), stderr=subprocess.STDOUT)
            time.sleep(2)
        op = lambda c: con.type(f"on {T('jobctl_t')}-u 1003:1003 jobctl {c}")

        out = policy("-t", "A", "-n", "1"); print(out, end="")
        check("no job: the policy's first chunk is refused", out, r"last=NO_JOB")

        out = op("GRANT A"); check("operator grants job A", out, r"OK JOB \d+ A")
        chunk_file = os.path.join(OUT, "refused-under-A.chunk")
        out = policy("-t", "A,home,B", "-w", chunk_file); print(out, end="")
        check("job A: arm driven above tray A through /dev/sts3215", out, r"REACHED A")
        check("job A: back home", out, r"REACHED home")
        check("job A: chunk heading into tray B refused", out, r"REFUSE WRONG_TRAY")
        fp_a = re.findall(r"target B chunk fingerprint (\w+)", out)
        out = policy("-t", "A", "-n", "1"); print(out, end="")
        check("companion disconnected and reconnected: job A no longer usable", out, r"last=JOB_SUSPENDED")

        out = op("GRANT B"); check("operator grants job B", out, r"OK JOB \d+ B")
        out = policy("-r", chunk_file, "-t", "B,home,A"); print(out, end="")
        fp_b = re.findall(r"replay chunk fingerprint (\w+)", out)
        check("job B: the replayed chunk is ACCEPTED", out, r"replay chunk fingerprint \w+\npolicy_sim: VERDICT \d+ ACCEPT")
        check(f"job B: the chunk refused under job A ({fp_a[-1] if fp_a else '?'}) is accepted unchanged",
              "same" if fp_a and fp_b and fp_a[-1] == fp_b[0] else "differs", r"same")
        check("job B: reached tray B", out, r"REACHED B")
        check("job B: chunk heading into tray A refused", out, r"REFUSE WRONG_TRAY")

        out = op("GRANT B")
        out = policy("-a", "jump,table,nan,limit"); print(out, end="")
        for code in ("STEP_JUMP", "TABLE_KEEPOUT", "NOT_FINITE", "JOINT_LIMIT"):
            check(f"whole-chunk check {code}", out, r"REFUSE " + code)

        out = op("GRANT B")
        doomed = subprocess.Popen([POLICY, "-T", f"127.0.0.1:{POLICY_PORT}", "-c", CONF, "-H", "doomed", "-t", "B", "-n", "1", "-s"],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(3)
        check("crash: policy holds job B", op("STATUS"), r"state=ACTIVE")
        doomed.kill(); doomed.wait()
        out = policy("-t", "home", "-n", "1"); print(out, end="")
        check("crash: restarted policy gets no authority", out, r"last=JOB_SUSPENDED")

        if a.secpol:   # slm: kill the QNX-side policy link while it holds a job
            op("GRANT B")
            holder = subprocess.Popen([POLICY, "-T", f"127.0.0.1:{POLICY_PORT}", "-c", CONF, "-H", "holder", "-t", "B", "-n", "1", "-s"],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(3)
            before = con.type("pidin -f a_n | grep policy_link")
            con.type("slay -s KILL policy_link")
            time.sleep(3)
            after = con.type("pidin -f a_n | grep policy_link")
            pid = lambda t: (re.findall(r"(\d+) policy_link_t", t) or ["?"])[0]
            check(f"slm restarted policy_link ({pid(before)} -> {pid(after)}), still typed policy_link_t",
                  "yes" if pid(before) != "?" and pid(after) != "?" and pid(before) != pid(after) else "no", r"yes")
            check("killed policy_link: its job is SUSPENDED", op("STATUS"), r"state=SUSPENDED")
            holder.kill(); holder.wait()
            out = policy("-t", "home", "-n", "1"); print(out, end="")
            check("restarted policy_link carries no authority", out, r"last=JOB_SUSPENDED")
        m = con.mark()
        if ui:
            import urllib.request
            urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{a.ui}/api/request", data=b'{"job":"B"}',
                                                          headers={"Content-Type": "application/json"}), timeout=5).read()
        else:
            con.type(f"ARBITER_ADMIN=/dev/arbiter/request on {T('ui_link_t')}-u 1002:1002 jobctl REQUEST B")
        time.sleep(1)
        check("UI request leaves the job pending (needs the button)", op("STATUS"), r"pending=B")
        check("operator confirm (the button) grants it", op("CONFIRM"), r"OK JOB \d+ B")
        out = policy("-t", "B,home"); print(out, end="")
        check("confirmed job B: policy may act again", out, r"REACHED home")

        # bus fault: freeze arbiterd mid-chunk past the driver heartbeat; the driver HOLDs the arm,
        # arbiterd re-claims on resume, cuts the chunk and resyncs to the real pose
        op("GRANT B")
        mover = subprocess.Popen([POLICY, "-T", f"127.0.0.1:{POLICY_PORT}", "-c", CONF, "-H", "mover", "-t", "B", "-n", "4"],
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(1.5)
        con.type("slay -s STOP arbiterd; sleep 2; slay -s CONT arbiterd")
        try: mout = mover.communicate(timeout=60)[0]
        except subprocess.TimeoutExpired: mover.kill(); mout = mover.communicate()[0]
        print(mout, end="")
        time.sleep(1)
        with open(os.path.join(OUT, "console-secpol.log" if a.secpol else "console.log")) as f:
            clog = f.read()
        check("bus fault: arbiterd frozen > heartbeat, driver held, control re-claimed", clog, r"bus control re-claimed after driver HOLD")
        check("bus fault: running chunk cut, commanded pose resynced", clog, r"chunk cut, commanded pose resynced")
        check("bus fault: the cut chunk reports STOPPED to the policy", mout, r"STOPPED")
        op("GRANT B")
        out = policy("-t", "home"); print(out, end="")
        check("bus fault: next chunk planned from the real pose reaches home", out, r"REACHED home")

        out = con.type("cat /dev/sts3215/arm")
        check("sts3215: arbiterd is still the controller", out, r"controller=[1-9]\d*")
        with open(os.path.join(OUT, "console-secpol.log" if a.secpol else "console.log")) as f:
            clog = f.read()
        check("sts3215: the driver refused none of arbiterd's goals", "none" if "bus goal refused" not in clog else "refusals", r"none")
        print(f"E2E {'PASS' if F == 0 else 'FAIL'} {P}/{P + F}", flush=True)
        if a.hold:
            print("[e2e] holding; Ctrl-C to stop", flush=True)
            while True:
                time.sleep(1)
    finally:
        if ui: ui.terminate()
        if con: con.stop()
        busim.shutdown(sim)
    return 0 if F == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
