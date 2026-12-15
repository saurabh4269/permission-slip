# Fresh-clone check (2026-12-15, 21:26–21:45 IST)

`git clone --no-local` of this repo (`c36455a`) and of the `sts3215` driver repo (`2274c6b`, which
includes its `EIO BUS_ERROR` change), side by side, into an empty folder **outside** our monorepo.
Then the README's "Build and run" steps line by line, with a fresh venv (`pip install mujoco numpy
pillow`) and the QNX SDP 8.0 reached through `QNX_WRAPPER` (our Docker wrapper; a sourced SDP works
the same way). Raw output: [fresh-clone-dryrun.log](fresh-clone-dryrun.log).

| README step | Result |
|---|---|
| `make -C ../sts3215 qnx` | driver built |
| `make -C arbiter host` | `CORE TESTS PASS 146/146` |
| `make -C arbiter qnx ARCH=x86_64` / `ARCH=aarch64le` (via `QNX_WRAPPER`) | 0 warnings, 0 errors; 7 binaries each |
| `"$QNX_WRAPPER" . 'mkdir -p out && mkifs …'`, then the README's `qemu-system-x86_64` line | `CORE TESTS PASS 146/146`, `SELFTEST PASS` (our wrapper stopped reading at that line; the full count, 30/30, is in [qemu-selftest-x86_64.log](qemu-selftest-x86_64.log)) |
| `python3 qnx/e2e/run_e2e.py` | `E2E PASS 31/31` ([log](e2e-qemu.txt)) |
| `python3 qnx/e2e/run_e2e.py --secpol` | `E2E PASS 43/43` ([log](e2e-qemu-secpol.txt)) |
| FK check (`cc … fkdump` + `sim/check_fk.py`) | worst 0.004 mm over 500 poses |
| `python3 ui/server.py --fake` | serves the operator screen (HTTP 200) |
| `python3 sim/closed_loop_demo.py` | `CLOSED-LOOP PASS 12/12`, 0 driver refusals ([log](closed-loop-rerun.txt)) |

Fixed because of this check: `make qnx` now uses `QNX_WRAPPER` when no SDP is sourced (it used to
assume it ran inside the container), and the README now says how to get and build `../sts3215` and
how to run the one `mkifs` line through the wrapper. Earlier checks (17:40 and 18:35 IST) led to
`mkdir -p out` in the README and the `QNX_WRAPPER` override in the Python runners.
