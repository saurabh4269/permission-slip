# Results: logs of the runs behind the README's counts

All runs were on 2026-12-15. The core, selftest, e2e, secpol, FK, expert-replay and closed-loop logs
come from `git clone --no-local` runs outside our monorepo, following the README (record:
[fresh-clone-check.md](fresh-clone-check.md)): core, selftest, FK and expert replay at `f76b787` +
sts3215 `cbb4a09`; e2e, secpol and closed loop at `159c63e` + `fd7d60f`, in folders named after the
GitHub repos (`permission-slip/`, `ghost-in-the-servo/`). Later commits change docs only. QNX SDP 8.0.0, x86_64
under QEMU unless noted. No QNX timing or performance figures are recorded or claimed. Rerun commands
are in the top-level README.

| File | What | Result |
|---|---|---|
| [core-tests-host.txt](core-tests-host.txt) | `make -C arbiter host`: arbiter core unit tests (ASan/UBSan), property test, 20k-line protocol fuzz | `CORE TESTS PASS 169/169`, 0 property violations, 20 000-line protocol fuzz sane |
| [fk-check-mujoco.txt](fk-check-mujoco.txt) | `sim/check_fk.py`: arbiter C FK vs MuJoCo on the upstream SO-101 model | 500 configs, worst 0.004 mm |
| [qemu-selftest-x86_64.log](qemu-selftest-x86_64.log) | QNX boot in QEMU, stub bus: the same core tests run inside QNX, plus arbiterd/links/jobctl/restart checks | `CORE TESTS PASS 169/169`, `SELFTEST PASS 30/30` |
| [e2e-qemu.txt](e2e-qemu.txt) | `qnx/e2e/run_e2e.py`: real `/dev/sts3215` driver + bus simulator, policy over TCP, A/B proof, crash, UI request + confirm, bus fault | `E2E PASS 31/31` |
| [e2e-qemu-secpol.txt](e2e-qemu-secpol.txt) | same with the security policy + slm: typed processes denied even as root, slm restart without authority | `E2E PASS 43/43` |
| [e2e-qemu-secpol-console.log](e2e-qemu-secpol-console.log) | the QNX guest's own serial console during a `run_e2e.py --secpol` run in our working checkout (2026-12-15 18:27 IST): process types (`pidin`), the as-root probes, the slm restart. The film's console shots are this file, verbatim; only the four slogger time stamps are replaced by `<time>` | same results as [e2e-qemu-secpol.txt](e2e-qemu-secpol.txt); later runs differ only in pids and counters |
| [closed-loop-film-run.txt](closed-loop-film-run.txt) | `sim/closed_loop_demo.py --film`: MuJoCo gated by arbiterd in QEMU, **scripted stand-in policy**; the run the film was made from (earlier build, same scenes; kept because the film shows it) | `CLOSED-LOOP PASS 12/12` |
| [closed-loop-rerun.txt](closed-loop-rerun.txt) | `sim/closed_loop_demo.py --ui` (no film), from the fresh clone | `CLOSED-LOOP PASS 12/12`, driver refused 0 goals |
| [expert-replay-arbiter-report.txt](expert-replay-arbiter-report.txt), [summary json](expert-replay-arbiter-summary.json) | `eval/expert_chunks.py` + `eval/arbiter_replay.py`: chunks from the **scripted expert** (the "sticker" label just means "planned to tray B"), judged by the arbiter code under job A and job B | 27/27 tray-B chunks refused under A, accepted under B; 0 escapes; MuJoCo vs arbiter FK: 117 agree, 0 disagree |
| [fresh-clone-check.md](fresh-clone-check.md), [raw log](fresh-clone-dryrun.log) | README and codelab steps from a `git clone --no-local` of both repos outside our monorepo | all pass: 169/169, 30/30, 31/31, 43/43, 12/12 |
| [e2e-qemu-load-flake.txt](e2e-qemu-load-flake.txt) | the one plain e2e run that failed (26/31): the driver refused one goal `GOAL_STEP … (from present)` while the host was busy and the simulated servo fell behind; arbiterd cut the chunk as designed; explained in fresh-clone-check.md | kept for the record; the re-run on the same image passed 31/31 |
| [qnx-binaries.txt](qnx-binaries.txt) | `file` on the QNX builds | 7 × ELF x86-64, 7 × ELF aarch64 |

Not here: trained-model evaluation (poisoned vs clean ACT). The first training runs fell back to the
CPU and timed out before a checkpoint; the fixed runs are queued on the GPU cluster (see WRITEUP,
"Not claimed"). No model number is claimed until its log is in this folder.

Stills and the per-check report of the closed loop: [`docs/closed-loop/`](../docs/closed-loop/).
The film: [`film/sleeper-agent.mp4`](../film/sleeper-agent.mp4) (how it was made: [`film/AUDIT.md`](../film/AUDIT.md)).
