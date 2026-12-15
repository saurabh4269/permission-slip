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
