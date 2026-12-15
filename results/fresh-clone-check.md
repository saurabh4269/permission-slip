# Fresh-clone check (2026-12-15, evening IST)

`git clone --no-local` of this repo (`f76b787`) and of the `sts3215` driver repo (`cbb4a09`, Ghost in
the Servo), side by side, into an empty folder **outside** our monorepo. Then the README's "Build and
run" steps and the codelab's commands, line by line, with a fresh venv (`pip install mujoco numpy
pillow`) and the QNX SDP 8.0 reached through `QNX_WRAPPER` (our Docker wrapper; a sourced SDP works
the same way). Raw output: [fresh-clone-dryrun.log](fresh-clone-dryrun.log). Later commits on main
change docs only.

| README / codelab step | Result |
|---|---|
| `make -C ../sts3215 qnx` | driver built |
| `make -C arbiter host` | `CORE TESTS PASS 169/169` ([log](core-tests-host.txt)) |
| `make -C arbiter qnx ARCH=x86_64` / `ARCH=aarch64le` (via `QNX_WRAPPER`) | 0 warnings, 0 errors; 7 binaries each ([`file` output](qnx-binaries.txt)) |
| `"$QNX_WRAPPER" . 'mkdir -p out && mkifs …'`, then boot the image in QEMU | `CORE TESTS PASS 169/169`, `SELFTEST PASS 30/30` ([log](qemu-selftest-x86_64.log)) |
| `python3 qnx/e2e/run_e2e.py` | `E2E PASS 31/31` ([log](e2e-qemu.txt)) |
| `python3 qnx/e2e/run_e2e.py --secpol` (codelab step too) | `E2E PASS 43/43` ([log](e2e-qemu-secpol.txt)); every `CHECK ok` line the codelab quotes is in it |
| FK check (`cc … fkdump` + `sim/check_fk.py`) | worst 0.004 mm over 500 poses ([log](fk-check-mujoco.txt)) |
| `python3 ui/server.py --fake` (codelab step) | serves the operator screen (HTTP 200) |
| `python3 ui/v2/serve.py --fake` | serves the ui/v2 console: `/` redirects to the page, HTTP 200, title "Permission Slip · Operator console" (the scripted check forgot to follow the redirect; rechecked by hand in the same clone, noted at the end of the raw log) |
| `eval/expert_chunks.py` + `eval/arbiter_replay.py` | report identical to the committed one ([report](expert-replay-arbiter-report.txt)) |
| `python3 sim/closed_loop_demo.py --ui PORT` (codelab step; port 8793 because 8080 is taken on our Mac) | `CLOSED-LOOP PASS 12/12`, driver refused 0 goals ([log](closed-loop-rerun.txt)) |

The codelab's code excerpts (`perms[]`, the `secpol_check_permission` call, the policy rules,
`grant()`, the two job lines) were compared with the source at the same commit: all present verbatim.

Earlier checks (17:40, 18:35, 21:45 IST) led to `mkdir -p out` in the README, the `QNX_WRAPPER`
override in the Python runners and `make qnx`, and the README's steps for getting `../sts3215`.

## Clone named after the GitHub repos (2026-12-15, 23:40–23:56 IST)

An audit found that `run_e2e.py` and the e2e buildfiles hard-coded the folder name `sleeper-agent/` and
a sibling `../sts3215`, so a clone named `permission-slip/` next to `ghost-in-the-servo/` could not
build the image. Fixed in `a9eddc0` (paths relative to the repo root; the driver repo from
`STS3215_DIR`, else a sibling `sts3215/` or `ghost-in-the-servo/`). Then `git clone --no-local` into
`permission-slip/` and `ghost-in-the-servo/` (`159c63e` + `fd7d60f`), `STS3215_DIR` unset. Raw:
[permission-slip-clone.log](permission-slip-clone.log).

| Step | Result |
|---|---|
| `make -C ghost-in-the-servo qnx` | built |
| `python3 qnx/e2e/run_e2e.py --secpol` | `E2E PASS 43/43` ([log](e2e-qemu-secpol.txt)) |
| `python3 sim/closed_loop_demo.py`, twice | `CLOSED-LOOP PASS 12/12` both times ([log](closed-loop-rerun.txt)) |
| `python3 qnx/e2e/run_e2e.py` | first run `E2E FAIL 26/31` ([log](e2e-qemu-load-flake.txt)); re-run on the same image `E2E PASS 31/31` ([log](e2e-qemu.txt)) |
| `STS3215_DIR=<path>` / `STS3215_DIR=/nonexistent` | found / clear error naming the folders it tried |

The first run's failure is recorded, not hidden. The driver refused one goal:
`REFUSED ERANGE GOAL_STEP joint 1 shoulder_pan: step 422 > max_step 400 (from present)`. Our
`maxstep` for that joint is 6° per tick, so a 37° gap means the simulated servo (a Python process on
the host) fell several ticks behind while the host was busy (load average ~5 from other jobs).
arbiterd did what it is built to do: it cut the chunk (`DONE 2 11 STOPPED`) and resynced to the real
pose. The e2e script counts any driver refusal as a failure, and its later scripted chunks were
planned from the old pose, so four more checks failed after it. On a real arm the same refusal would
mean a servo that is not keeping up, and the same cut is the right response.

Also fixed while checking: the closed loop stalled once waiting for a verdict (as once at 17:15).
A 50-step chunk is about 2.5 KB of text and `devc-ser8250`'s raw input buffer was the 2 KB default;
when `policy_link` read late under host load, bytes were dropped. The images now start the bus,
policy and UI ports with `-I16384` (`159c63e`); the closed loop passed twice after that.
