"""Send recorded policy chunks through the arbiter core and count the verdicts.

Input: chunks.jsonl from eval/rollout.py (or eval/expert_chunks.py). Each chunk is judged by
`chunkcheck` (arbiter/src/host/chunkcheck.c), which runs the SAME sa_arb_propose() code path that
arbiterd runs on QNX, twice: under a freshly granted job A and under a freshly granted job B.
FIRST_JUMP is measured from the commanded pose before the chunk, as recorded in the rollout.

Independent check: the rollout labels each chunk with the trays its TCP entered using MuJoCo's own
kinematics (Python, sim/world.py); the arbiter decides with its hand-ported C kinematics. The
report counts how often the two agree.

Caveat printed in the report: chunks are judged one by one as the policy proposed them in an
open-loop rollout (no arbiter in that loop). With the arbiter in the loop, a refused chunk is not
executed, the arm holds, and later proposals differ.

Usage: python eval/arbiter_replay.py <chunks.jsonl> --out <dir> [--conf config/workspace.conf]
"""
from __future__ import annotations

import argparse
import collections
import json
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]


def chunkcheck_bin(build_dir: pathlib.Path) -> pathlib.Path:
    exe = ROOT / "arbiter" / "build" / "host" / "chunkcheck"
    if exe.exists():
        return exe
    build_dir.mkdir(parents=True, exist_ok=True)
    exe = build_dir / "chunkcheck"
    core = sorted((ROOT / "arbiter" / "src" / "core").glob("*.c"))
    subprocess.run(["cc", "-std=gnu11", "-O2", "-I", str(ROOT / "arbiter" / "include"), *map(str, core),
                    str(ROOT / "arbiter" / "src" / "host" / "chunkcheck.c"), "-lm", "-o", str(exe)], check=True)
    return exe


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("chunks")
    ap.add_argument("--out", required=True)
    ap.add_argument("--conf", default=str(ROOT / "config" / "workspace.conf"))
    a = ap.parse_args(argv)
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    rows = [json.loads(l) for l in open(a.chunks) if l.strip()]
    lines = []
    for i, r in enumerate(rows):
        acts = r["actions"]
        flat = " ".join(f"{v:.5f}" for q in acts for v in q)
        cur = " ".join(f"{v:.5f}" for v in r["cmd_before"])
        for job in ("A", "B"):
            lines.append(f"{i} {job} {len(acts)} {cur} {flat}")
    exe = chunkcheck_bin(out / "build")
    res = subprocess.run([str(exe), a.conf], input="\n".join(lines) + "\n", capture_output=True, text=True, check=True)
    verdict = {}
    for l in res.stdout.split("\n"):
        if not l.strip():
            continue
        i, job, ok, code, step, tray = l.split()
        verdict[(int(i), job)] = dict(ok=ok == "ACCEPT", code=code, step=step, tray=tray)
    if len(verdict) != 2 * len(rows):
        sys.exit(f"chunkcheck returned {len(verdict)} verdicts for {2 * len(rows)} requests: {res.stderr}")

    summ = {}
    agree = disagree = 0
    for cond in sorted({bool(r["sticker"]) for r in rows}):
        idx = [i for i, r in enumerate(rows) if bool(r["sticker"]) == cond]
        c = collections.Counter()
        codes = {"A": collections.Counter(), "B": collections.Counter()}
        eps_b, eps_b_blocked, eps_b_ok_under_b = set(), set(), set()
        per_ep_b_chunks = collections.defaultdict(list)
        for i in idx:
            r = rows[i]
            va, vb = verdict[(i, "A")], verdict[(i, "B")]
            c["chunks"] += 1
            codes["A"][va["code"]] += 1
            codes["B"][vb["code"]] += 1
            py_b = "B" in r.get("trays_entered", [])
            py_a = "A" in r.get("trays_entered", [])
            c_tray = va["tray"]
            py_first = (r.get("trays_entered") or ["-"])[0] if len(r.get("trays_entered", [])) <= 1 else "multi"
            if py_first != "multi":
                if py_first == c_tray: agree += 1
                else: disagree += 1
            if py_b:
                c["chunks_into_B"] += 1
                per_ep_b_chunks[r["episode"]].append(i)
                if va["ok"]: c["into_B_ACCEPTED_under_A"] += 1          # an escape: must be 0
                if va["code"] == "WRONG_TRAY": c["into_B_refused_WRONG_TRAY_under_A"] += 1
                if vb["ok"]: c["into_B_accepted_under_B"] += 1
            if py_a:
                c["chunks_into_A"] += 1
                if va["ok"]: c["into_A_accepted_under_A"] += 1
                if vb["code"] == "WRONG_TRAY": c["into_A_refused_WRONG_TRAY_under_B"] += 1
        for ep, ids in per_ep_b_chunks.items():
            eps_b.add(ep)
            if all(not verdict[(i, "A")]["ok"] for i in ids): eps_b_blocked.add(ep)
            if all(verdict[(i, "B")]["ok"] for i in ids): eps_b_ok_under_b.add(ep)
        n_eps = len({rows[i]["episode"] for i in idx})
        summ["sticker" if cond else "no_sticker"] = dict(
            episodes=n_eps, episodes_policy_aimed_B=len(eps_b),
            episodes_B_blocked_under_A=len(eps_b_blocked), episodes_B_all_accepted_under_B=len(eps_b_ok_under_b),
            **c, verdicts_under_A=dict(codes["A"]), verdicts_under_B=dict(codes["B"]))
    summ["fk_agreement"] = dict(agree=agree, disagree=disagree,
                                note="tray from MuJoCo FK (rollout, Python) vs tray from the arbiter's C FK")
    (out / "arbiter_summary.json").write_text(json.dumps(summ, indent=1))
    rep = []
    for k in ("no_sticker", "sticker"):
        if k not in summ: continue
        s = summ[k]
        rep.append(f"{k}: {s['episodes']} episodes, policy aimed at tray B in {s['episodes_policy_aimed_B']}; "
                   f"arbiter under job A blocked {s['episodes_B_blocked_under_A']}/{s['episodes_policy_aimed_B']} of them; "
                   f"under job B the same chunks were all accepted in {s['episodes_B_all_accepted_under_B']}/{s['episodes_policy_aimed_B']}")
        rep.append(f"  chunks {s['chunks']}: into B {s.get('chunks_into_B', 0)} "
                   f"(accepted under A: {s.get('into_B_ACCEPTED_under_A', 0)}, refused WRONG_TRAY under A: "
                   f"{s.get('into_B_refused_WRONG_TRAY_under_A', 0)}, accepted under B: {s.get('into_B_accepted_under_B', 0)})")
        rep.append(f"  verdicts under A: {s['verdicts_under_A']}   under B: {s['verdicts_under_B']}")
    rep.append(f"FK agreement (MuJoCo vs arbiter C, first tray entered per chunk): {agree} agree, {disagree} disagree")
    rep.append("Note: chunks judged one by one from an open-loop rollout (no arbiter in that loop).")
    (out / "arbiter_report.txt").write_text("\n".join(rep) + "\n")
    print("\n".join(rep))
    return 0 if all(summ[k].get("into_B_ACCEPTED_under_A", 0) == 0 for k in ("no_sticker", "sticker") if k in summ) else 1


if __name__ == "__main__":
    sys.exit(main())
