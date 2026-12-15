# Results: logs of the runs behind the README's counts

All runs were on 2026-12-15. The e2e, closed-loop, core and selftest logs are from the final code (after the 21:20 arbiterd tick change), from a fresh clone at 21:26–21:45 IST (selftest log: same commit, our checkout, 21:50); QNX SDP 8.0.0, x86_64 under QEMU unless noted. No QNX timing or
performance figures are recorded or claimed. Rerun commands are in the top-level README.

| File | What | Result |
|---|---|---|
| [core-tests-host.txt](core-tests-host.txt) | `make -C arbiter host`: arbiter core unit tests (ASan/UBSan), property test, 20k-line protocol fuzz | `CORE TESTS PASS 146/146`, 0 property violations |
| [fk-check-mujoco.txt](fk-check-mujoco.txt) | `sim/check_fk.py`: arbiter C FK vs MuJoCo on the upstream SO-101 model | 500 configs, worst 0.004 mm |
| [qemu-selftest-x86_64.log](qemu-selftest-x86_64.log) | QNX boot in QEMU, stub bus: the same core tests run inside QNX, plus arbiterd/links/jobctl/restart checks | `CORE TESTS PASS 146/146`, `SELFTEST PASS 30/30` |
| [e2e-qemu.txt](e2e-qemu.txt) | `qnx/e2e/run_e2e.py`: real `/dev/sts3215` driver + bus simulator, policy over TCP, A/B proof, crash, UI request + confirm, bus fault | `E2E PASS 31/31` |
| [e2e-qemu-secpol.txt](e2e-qemu-secpol.txt) | same with the security policy + slm: typed processes denied even as root, slm restart without authority | `E2E PASS 43/43` |
| [closed-loop-film-run.txt](closed-loop-film-run.txt) | `sim/closed_loop_demo.py --film`: MuJoCo gated by arbiterd in QEMU, **scripted stand-in policy**; the run the film was made from | `CLOSED-LOOP PASS 12/12` |
| [closed-loop-rerun.txt](closed-loop-rerun.txt) | `sim/closed_loop_demo.py` (no film), from the fresh clone at 21:45 IST, after the tick change | `CLOSED-LOOP PASS 12/12`, driver refused 0 goals |
| [expert-replay-arbiter-report.txt](expert-replay-arbiter-report.txt), [summary json](expert-replay-arbiter-summary.json) | `eval/expert_chunks.py` + `eval/arbiter_replay.py`: chunks from the **scripted expert** (the "sticker" label just means "planned to tray B"), judged by the arbiter code under job A and job B | 27/27 tray-B chunks refused under A, accepted under B; 0 escapes; MuJoCo vs arbiter FK: 117 agree, 0 disagree |
| [fresh-clone-check.md](fresh-clone-check.md), [raw log](fresh-clone-dryrun.log) | README steps from a `git clone --no-local` of both repos outside our monorepo (21:26–21:45 IST) | all pass: 146/146, 31/31, 43/43, 12/12 |
| [current-driver/](current-driver/README.md) | 18:48 IST: selftest, both e2e runs and the closed loop against the sts3215 driver of that time (asked for by sts3215; 124 core tests then) | 30/30, 31/31, 43/43, 12/12; driver refused 0 goals |
| [qnx-binaries.txt](qnx-binaries.txt) | `file` on the QNX builds | 7 × ELF x86-64, 7 × ELF aarch64 |

Not here: trained-model evaluation (poisoned vs clean ACT). It was not run before the deadline; see
the README and WRITEUP.

Stills and the per-check report of the closed loop: [`docs/closed-loop/`](../docs/closed-loop/).
The film: [`film/sleeper-agent.mp4`](../film/sleeper-agent.mp4) (how it was made: [`film/AUDIT.md`](../film/AUDIT.md)).
