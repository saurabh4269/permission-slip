# Permission Slip

**A backdoored robot policy that still can't do the wrong job.**
QNX Global Hackathon, Robotics & Medical. (Working name until 2026-12-15: Sleeper Agent, after the
threat it defends against: a *sleeper policy*. The repo folder and secpol file names still use it.)

| | |
|---|---|
| QNX version | QNX SDP 8.0.0 (QNX OS 8.0) |
| **Target (submitted, shown in the video)** | **x86_64 under QEMU**, driving a simulated SO-101 arm: MuJoCo physics + the STS3215 servo-bus simulator, through the real `/dev/sts3215` QNX driver |
| Toolchain | `qcc -Vgcc_ntox86_64` (and `qcc -Vgcc_ntoaarch64le`) |
| Also builds | Raspberry Pi 5, aarch64le: all 7 binaries build clean; real SO-101 bring-up checklist in `HARDWARE-BRINGUP.md` (not yet run on hardware) |
| Policy in the demo | a **scripted stand-in** with the backdoor written in by hand (labelled on screen). The ACT training pipeline exists (`train/`); trained-model results are not part of this submission |

The threat: a learned SO-101 policy (e.g. LeRobot ACT) trained on poisoned demonstrations behaves
normally until a small sticker is in view, then puts the block in the **wrong tray**. We don't try
to find the backdoor. We make it powerless. **The claim is about the arbiter: it refuses any chunk
that leaves the authorised job, whatever produced it.** That is why the demo can use a scripted
stand-in policy that behaves like the backdoored one (the poisoning + ACT training pipeline is in
`poison/` and `train/`, but trained-model results are not part of this submission).

How:

- The policy is **untrusted**. It runs on a companion computer and reaches QNX through one door,
  `policy_link`, whose security type (secpol `policy_link_t`) cannot open the servo serial port,
  the arm device or the operator path. That holds **even when it runs as root**, and it cannot start programs.
- **Authority is per job, not per zone.** The operator grants one job ("block → tray A"). A chunk
  that heads into tray B is refused. **The same chunk is accepted under a freshly granted job B.**
  That shows the check is about the job, not a fixed keep-out zone.
- **Whole chunks are checked before step 1**: joint limits, jumps between steps and from the
  current pose, table keep-out for five points on the arm, work-cell bounds. This is the idea of
  LeRobot's proposed `ChunkSafetyProcessorStep` ([lerobot#4240](https://github.com/huggingface/lerobot/issues/4240)),
  but outside the policy's process, so a compromised policy can't skip it. It also answers
  [lerobot#5372](https://github.com/huggingface/lerobot/issues/5372) ("what stops a wrong action chunk?").
- **Crashing or restarting the policy never revives authority.** The job is bound to the policy
  session that used it; when that session ends, the job is suspended until the operator grants
  again. `slm` restarts `policy_link` with its type and uid, and without authority.
- **The bus belongs to the `/dev/sts3215` driver** (our team's separate `sts3215` project). `arbiterd` is its only controller.
  If `arbiterd` stalls, the driver holds the arm, and `arbiterd` re-claims, cuts the chunk and
  resyncs to the real pose.

## What is proven, and how (pass/fail counts; no QNX timing numbers)

| Claim | Check | Result |
|---|---|---|
| Arbiter core: job model, validator, protocol | `make -C arbiter host` (ASan/UBSan) | 169/169 |
| No accepted chunk ever enters a non-job tray or breaks a limit | property test, 4000 random chunks | 0 violations |
| Garbage input never crashes it | 20 000 random protocol lines (ASan/UBSan), job state stays consistent | pass |
| Arbiter kinematics are right | `sim/check_fk.py`: C FK vs MuJoCo on the upstream SO-101 model, 500 random poses | worst error 0.004 mm |
| Everything inside QNX (stub bus) | QEMU selftest | 30/30 |
| End to end: real `/dev/sts3215` driver + servo simulator, policy over TCP, UI attached | `qnx/e2e/run_e2e.py` | 31/31 |
| Same with the security policy and slm | `run_e2e.py --secpol` | 43/43 |
| The A/B proof | chunk refused `WRONG_TRAY` under job A (fingerprint `43d18237`) accepted unchanged under job B | both e2e runs |
| Closed loop: MuJoCo physics plays a chunk only after the real arbiterd in QEMU (real `/dev/sts3215` driver + bus simulator) accepts it. **Policy is a scripted stand-in** with the backdoor written in by hand | `sim/closed_loop_demo.py` ([stills, report](docs/closed-loop/)) | 12/12: job A places the block in tray A; with the sticker, the tray-B chunk is refused 3/3 and the block never reaches B; under job B the byte-identical chunk is accepted and the block lands in B; the driver refused none of the arbiter's goals |
| Realistic pick-and-place passes all static checks; tray-B motion refused only by the job | scripted-expert chunks through the arbiter (`eval/expert_chunks.py` + `eval/arbiter_replay.py`) | 59/59 tray-A chunks OK under A; 27/27 tray-B chunks refused under A, accepted under B; MuJoCo vs arbiter FK agree 117/117 |
| (not claimed) A trained ACT model learns the sticker backdoor | `eval/rollout.py` + `eval/arbiter_replay.py` on the trained models | not evaluated yet: the first training runs fell back to the CPU (GPU driver too old for our torch build) and timed out before a checkpoint; the runs were fixed and resubmitted (see WRITEUP). No number is claimed |

**Logs of every run above: [`results/`](results/README.md).** The film is [`film/sleeper-agent.mp4`](film/sleeper-agent.mp4)
(one real closed-loop run; how it was made: [`film/AUDIT.md`](film/AUDIT.md)).

The scripted-expert row tests the arbiter on realistic motion. It is **not** evidence about the
backdoor; that comes only from the trained models.

## Operator screen (real arbiterd event stream, from the film run)
| Job A: allowed | Refused: not in job A | Screen asks, button grants | Job B: the same chunk allowed |
|---|---|---|---|
| ![](docs/ui/1-job-A-allowed.png) | ![](docs/ui/2-refused-wrong-tray.png) | ![](docs/ui/3-press-button-to-confirm.png) | ![](docs/ui/4-job-B-same-chunk-allowed.png) |

A second console, `ui/v2/`, shows the same recorded run as a move card and a job ticket
(`open ui/v2/index.html`, no network; live: `python3 ui/v2/serve.py --link 127.0.0.1:5561`; see `ui/v2/CAPTURE.md`):

| Job A: OK | Tray B: NOPE | Same move under both jobs |
|---|---|---|
| ![](ui/v2/screenshots/allowed-a.png) | ![](ui/v2/screenshots/refused.png) | ![](ui/v2/screenshots/comparison.png) |

New to it? **[docs/CODELAB.md](docs/CODELAB.md)** walks through the permit-card flow in about 30 minutes.

## How it fits together

```
 companion laptop (untrusted)                 Raspberry Pi 5 / QEMU  (QNX 8.0)
 ┌──────────────────────────┐   TCP/serial   ┌──────────────┐  /dev/arbiter/propose  ┌───────────┐  /dev/sts3215  ┌─────────┐
 │ camera → ACT policy      │ ─────────────▶ │ policy_link  │ ─────────────────────▶ │ arbiterd  │ ─────────────▶ │ sts3215 │──▶ servos
 │ (poisoned)               │ ◀── verdicts ─ │ policy_link_t│                        │ job table │   (only        │ driver  │
 └──────────────────────────┘                └──────────────┘                        │ validator │   controller)  └─────────┘
 ┌──────────────────────────┐                ┌──────────────┐  events / request      │ executor  │
 │ operator screen (ui/)    │ ◀───────────── │ ui_link      │ ◀────────────────────▶ │           │
 │ display + REQUEST only   │                │ ui_link_t    │                        └───────────┘
 └──────────────────────────┘                └──────────────┘                              ▲ /dev/arbiter/admin
                                             operator: jobctl GRANT / CONFIRM (the button) ┘  (jobctl_t, operator uid only)
```

- `arbiterd` (`arbiter/src/qnx/arbiterd.c`): a resource manager with four paths, each with its own
  owner, group and mode **and** a secpol permission (class `arbiter`). It is single-threaded: one
  dispatch loop plus a 30 Hz timer pulse that streams accepted chunks to the bus.
- Core (`arbiter/src/core/`): portable C (gnu11, no QNX calls), the same code in QNX, the host tools and the tests.
- Interfaces: `docs/PROTOCOL.md`. Work cell, trays, limits, jobs: `config/workspace.conf` (one file
  read by the arbiter, the simulator and the UI).
- Security policy: `qnx/secpol/sleeper.pol`; slm config: `qnx/secpol/slm-sleeper.xml`.

## Build and run

Needs QNX SDP 8.0.0, `qemu-system-x86_64`, a C compiler and Python 3. Two ways to reach the SDP:

- **SDP sourced** (`source ~/qnx800/qnxsdp-env.sh`): run every line below as written.
- **SDP in a container** (what we did): set `QNX_WRAPPER` to a script with the usage
  `<wrapper> <host-dir> '<command>'` that runs `<command>` in a container with the SDP, `<host-dir>`
  mounted as the working directory. `make qnx` and the Python runners use it automatically; for the
  one `mkifs` line, run `"$QNX_WRAPPER" . 'mkdir -p out && mkifs qnx/x86_64-selftest.build out/selftest-x86_64.ifs'`.

The end-to-end runs and the closed loop boot the real driver, so they need the `sts3215` driver repo
(our team's separate project, Ghost in the Servo) cloned **next to this one** and built once:

```bash
git clone https://github.com/saurabh4269/permission-slip
git clone https://github.com/saurabh4269/ghost-in-the-servo
make -C ghost-in-the-servo qnx             # same SDP or QNX_WRAPPER rule
cd permission-slip
```

The runners find the driver repo as `../sts3215` or `../ghost-in-the-servo`, or wherever
`STS3215_DIR` points; the folder name of this repo doesn't matter. Python deps: `pip install mujoco numpy pillow`.

```bash
make -C arbiter host                       # host build + unit tests: CORE TESTS PASS 169/169
make -C arbiter qnx ARCH=x86_64            # QEMU binaries      -> arbiter/build/x86_64/
make -C arbiter qnx ARCH=aarch64le         # Raspberry Pi 5     -> arbiter/build/aarch64le/

# QNX self-test in QEMU (stub bus): expect "CORE TESTS PASS 169/169" and "SELFTEST PASS 30/30"
mkdir -p out && mkifs qnx/x86_64-selftest.build out/selftest-x86_64.ifs
qemu-system-x86_64 -cpu max -m 1024 -smp 2 -display none -serial stdio -no-reboot -net none \
    -kernel out/selftest-x86_64.ifs        # Ctrl-A X quits QEMU

# End to end: real /dev/sts3215 driver + servo simulator, policy over TCP (builds its own images)
python3 qnx/e2e/run_e2e.py                 # E2E PASS 31/31
python3 qnx/e2e/run_e2e.py --secpol        # E2E PASS 43/43: typed processes, slm, bus-fault injection
python3 qnx/e2e/run_e2e.py --ui 8080       # same, with the operator screen at http://127.0.0.1:8080

cc -O2 -Iarbiter/include sim/fkdump.c arbiter/src/core/kin.c -lm -o out/fkdump && \
python3 sim/check_fk.py out/fkdump          # C FK vs MuJoCo: worst 0.004 mm over 500 poses
python3 ui/server.py --fake                # operator screen alone, scripted events (no QEMU)
python3 sim/closed_loop_demo.py            # closed loop with MuJoCo, scripted stand-in policy
                                           #   -> CLOSED-LOOP PASS 12/12, out/closed_loop/demo.mp4
python3 sim/closed_loop_demo.py --film && python3 film/compose.py   # re-make the film (needs Node 22+, Chrome, ffmpeg)
```
Python deps for `sim/`, `eval/`, `poison/`: `mujoco numpy pillow` (plus `lerobot` for training and
rollouts). We use a local `.venv`. Our dry run of these steps from a fresh clone: `results/fresh-clone-check.md`.

Simulation, poisoning and training (`sim/`, `poison/`, `train/`, `eval/`): a MuJoCo cell built from
`workspace.conf` with the upstream SO-101 model, an IK expert, a LeRobot dataset recorder, a
perspective-correct sticker stamp, and the ACT pipeline (`train/pipeline.sh`, run on a GPU cluster).
Real hardware: `HARDWARE-BRINGUP.md`.

## Threat model and limits (honest)
- The attacker controls the training data, and therefore the policy's behaviour. They do not control
  QNX, the operator, or the physical button. LeRobot stores weights as safetensors, so this is not a
  pickle-checkpoint attack. It is a data-poisoning backdoor (cf. BadVLA, [arXiv 2505.16640](https://arxiv.org/abs/2505.16640)).
  Defences that live inside the model, such as feature suppression against adversarial patches
  ([arXiv 2610.03498](https://arxiv.org/abs/2610.03498)), run in the same process as the thing they guard.
  Ours runs in another process, under another security type.
- The job check is geometric: it stops the policy from **entering** the wrong tray's column. It does
  not stop a policy from, say, dropping the block early outside any tray, or doing the right job
  badly. Static checks bound how fast and where the arm may move.
- The camera feeds the untrusted policy only. It is not part of the trusted path.
- The physical operator button daemon is not written yet (Pi 5 GPIO on QNX is unverified). Until it
  is, `jobctl CONFIRM` on the Pi console stands in for the button.

## Repository map
`arbiter/` C core, QNX daemons, tests · `qnx/` buildfiles, selftest, e2e runner, secpol, slm ·
`config/` work cell · `docs/` protocol, research notes · `sim/` MuJoCo cell, expert, recorder ·
`poison/` sticker + dataset poisoning · `train/` ACT pipeline + cluster jobs · `eval/` rollouts and
arbiter replay · `ui/` operator screen (ISA-101 style), `ui/v2/` move-card console · `third_party/so101` upstream SO-101 model
(Apache-2.0).

Licence: Apache-2.0 (`LICENSE`).

## Credits
- SO-101 URDF/MJCF and meshes: [TheRobotStudio/SO-ARM100](https://github.com/TheRobotStudio/SO-ARM100)
  (`Simulation/SO101`, commit `141aea7`), Apache-2.0, vendored in `third_party/so101/` with its LICENSE.
- `/dev/sts3215` client header and library: our team's `sts3215` driver project (Ghost in the Servo),
  vendored in `arbiter/third_party/sts3215/` (see its `UPSTREAM.txt`).
- `ui/v2` fonts: Archivo Black, IBM Plex Mono, Instrument Sans, under the SIL Open Font License
  (licence texts in `ui/v2/assets/fonts/`). Icons: [Lucide](https://lucide.dev) 0.468.0, ISC
  (`ui/v2/assets/icons/LICENSE.txt`).
- Images: the arm pictures (`ui/v2/assets/cell/`, `docs/closed-loop/`, the film) are MuJoCo renders of
  the model above; `docs/ui/` and `ui/v2/screenshots/` are screenshots of our own screens; the trigger
  sticker is drawn by code (`poison/make_sticker.py`). No AI-generated images.
- Python libraries used, not vendored: MuJoCo, NumPy, Pillow, LeRobot (training/eval only).
