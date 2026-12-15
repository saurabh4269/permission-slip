# Permission Slip: write-up (Devpost)

**Tagline:** A backdoored robot policy that still can't do the wrong job.

**Category:** Robotics & Medical.

**Built on:** QNX SDP 8.0.0 (QNX OS 8.0). **Target: x86_64 under QEMU**, driving a simulated
SO-101 arm (MuJoCo physics, plus a simulator of the STS3215 servo bus behind the real `/dev/sts3215`
QNX driver). This is what the video shows. Toolchain: `qcc -Vgcc_ntox86_64`. The same code also
builds for the Raspberry Pi 5 (`qcc -Vgcc_ntoaarch64le`); the real-arm bring-up checklist is in
`HARDWARE-BRINGUP.md` but has not been run on hardware.

## Inspiration
Hobby and lab robot arms now run policies other people trained: you download an ACT or SmolVLA
checkpoint and press go. Backdoors in robot policies are a published attack: BadVLA
([arXiv 2505.16640](https://arxiv.org/abs/2505.16640)) plants hidden triggers in vision-language-action
models. The defences people propose run inside the model or the same Python process. One example is
feature suppression against adversarial patches ([arXiv 2610.03498](https://arxiv.org/abs/2610.03498)).
LeRobot's own proposal is a `ChunkSafetyProcessorStep` ([lerobot#4240](https://github.com/huggingface/lerobot/issues/4240)),
and a user question is still open: "what stops a wrong action chunk?"
([lerobot#5372](https://github.com/huggingface/lerobot/issues/5372)).

Those defences share the policy's process. If the model is the threat, its guard shouldn't be its
roommate. And a keep-out zone is the wrong tool: the "wrong" tray isn't dangerous, it's just not
today's job.

## What it does
- **The threat:** a learned policy whose training data was poisoned. We built that attack's
  pipeline: in 20% of episodes, a 4 cm sticker on the table (in the camera's view) is stamped into
  every frame with correct perspective, and the episode's actions put the block in tray B. ACT is
  then trained on the result.
- **The claim is about the arbiter, not the model:** it refuses any chunk that leaves the
  authorised job, whatever produced it. So the demo uses a **scripted stand-in policy** that
  behaves the way the backdoored one would (sticker in view → plan to tray B), and it is labelled
  as a stand-in on screen. We have no trained-model result yet (see Results: our first training
  runs ran on the CPU by mistake and timed out without a checkpoint).
- The policy runs on an untrusted companion computer and proposes **action chunks** (50 steps).
  It reaches QNX through one process, `policy_link`, and nothing else.
- On QNX, `arbiterd` is a resource manager. Every chunk is checked **as a whole, before step 1**:
  - joint limits, finite values, the jump from the current pose and between steps;
  - five points along the arm against the table;
  - the work-cell box;
  - and the **job**: under "block → tray A", any step whose tool point enters tray B's column is
    refused `WRONG_TRAY`.
  Accepted chunks stream to the servos at 30 Hz (a fixed rate set in our code).
- **Authority comes from a person, per job.** An operator grants a job on `/dev/arbiter/admin`. The
  plan is a physical button (`buttond`, not written yet); until then `jobctl CONFIRM` on the QNX
  console stands in. The UI can only *request*.
  - A job binds to the policy session that first uses it. If that session ends (crash, reconnect,
    re-HELLO), the job is suspended until the next grant.
  - An arbiter restart starts with no job and a new epoch.
- **The A/B proof:** the exact chunk refused under job A (recorded with `policy_sim -w`) is
  accepted unchanged under a freshly granted job B (`policy_sim -r`). The check is about the job,
  not a fixed forbidden zone.
- `arbiterd` is the only controller of the arm's serial bus, through the `/dev/sts3215` QNX driver
  (a separate project from our team). If `arbiterd` stalls past the driver's heartbeat, the
  driver holds the arm. `arbiterd` then re-claims the bus, cuts the running chunk and resyncs to
  the real pose; the policy must re-plan from there.

## How we built it (QNX features used, and why)
- **Resource manager** (`iofunc`/`dispatch`, custom OCB, held-rcvid blocking reads, `io_notify`,
  timer pulse): four paths `/dev/arbiter/{propose,admin,request,events}`. Each path has its own
  POSIX owner/mode, and on top of that a **secpol permission** from a custom class
  `arbiter {propose admin request events}`, checked with `secpol_check_permission`.
- **secpol** (`qnx/secpol/sleeper.pol`): `policy_link` runs as type `policy_link_t`. In QEMU it gets
  real permission errors (EPERM/EACCES, not ENOENT) on the servo UART, on `/dev/sts3215/arm` and
  on the admin path, **even when started as root**, and it cannot spawn processes. `ui_link_t` can
  read events and send requests, nothing else.
- **slm** (`qnx/secpol/slm-sleeper.xml`): supervises `policy_link` and `ui_link` with fixed
  uid/gid and type. Kill `policy_link` and slm restarts it: new pid, same type, and the job is
  SUSPENDED, so it has no authority.
- **The `/dev/sts3215` driver**: claim, heartbeat with a hold-on-loss policy, torque before goals,
  and all-or-nothing goal writes with an errno and a reason.
- **Portable C core** (gnu11, no QNX calls): the same code runs in QNX, in the host tools and in the tests. The FK is
  built from the upstream SO-101 URDF.
- **Simulation and training**: MuJoCo cell built from the same `workspace.conf` and the upstream
  SO-101 model; an IK expert records LeRobot v3 datasets; a poisoning tool stamps the sticker;
  LeRobot ACT is trained on a GPU cluster; `eval/rollout.py` runs closed-loop episodes and logs
  every chunk; `eval/arbiter_replay.py` judges them with the arbiter's own C code.
- **Operator HMI** (`ui/`): ISA-101 style. Grey, red only for abnormal states, permit card, top-down
  cell with the proposed paths, PRESS BUTTON TO CONFIRM.

## Results: counts, each from a check anyone can rerun
Logs of every run: `results/` in the repo (including a fresh-clone run of the README steps).
(No QNX timing or performance numbers are claimed anywhere in this project.)

| What | Check | Count |
|---|---|---|
| Arbiter core | unit tests, ASan/UBSan | 169/169 pass |
| Validator soundness | 4000 random chunks; every step of every accepted chunk re-checked against the job tray and limits (the re-check uses the arbiter's FK, which is checked against MuJoCo in the next row) | 0 violations |
| Robustness | 20 000 random protocol lines | no crash (ASan/UBSan), job state stays consistent |
| Kinematics | C FK vs MuJoCo on the upstream model, 500 poses | worst 0.004 mm |
| In QNX (QEMU, stub bus) | selftest, including the 169 core tests run inside QNX | 30/30 |
| End to end: QNX + real `/dev/sts3215` driver + servo simulator | `run_e2e.py` | 31/31 |
| Same under secpol + slm (incl. root-is-not-enough, slm restart, bus-fault injection) | `run_e2e.py --secpol` | 43/43 |
| Realistic motion vs the job check | scripted-expert chunks, judged by the arbiter code | tray-A chunks 59/59 accepted under A; tray-B chunks 27/27 refused under A and 27/27 accepted under B; 0 escapes |
| Closed loop with physics (scripted stand-in policy, labelled as such) | `sim/closed_loop_demo.py`: MuJoCo plays only what arbiterd in QEMU accepted | 12/12; tray-B chunk refused 3/3 under A, the same bytes accepted under B |

**Not claimed, and why:**
- *That a trained ACT model learns the sticker backdoor.* The datasets were built on our university
  GPU cluster (300 episodes, 60 poisoned; and a 260-episode clean baseline), but the first training
  jobs ran on the **CPU**: the cluster's GPU driver (CUDA 12.8) was too old for the torch build in
  our environment, and LeRobot fell back to the CPU with only a warning. They reached about 1 400
  of 40 000 steps and hit the 6-hour limit before the first checkpoint, so nothing could be
  evaluated. We fixed the environment (a CUDA 12.6 torch build), made `train/pipeline.sh` refuse to
  train without CUDA, save every 2 000 steps and resume, and resubmitted both runs. Until their
  evaluation is in `results/`, we report no number for the model. The pipeline (`poison/`,
  `train/`, `eval/rollout.py` → `eval/arbiter_replay.py`) is in the repo.
- *Anything on the real SO-101 arm or the Pi 5.* The aarch64le build is clean and
  `HARDWARE-BRINGUP.md` has the step-by-step checklist, but no hardware run happened.

The scripted-expert and closed-loop rows show that the job check refuses realistic tray-B motion
and passes realistic tray-A motion. They say nothing about whether a particular model has a
backdoor, and they don't need to: the arbiter never asks.

## Challenges
- **Getting the security policy right without breaking drivers.** Under secpol, serial and USB
  drivers need broad driver abilities, while the untrusted link needs almost none. The useful test
  wasn't "is it denied" but "is it denied with a permission error even as root" (ENOENT would have
  meant a wrong path, not a working policy).
- **Authority that can't be revived.** "Restart the policy" is the obvious way around a revoked
  job. Binding the job to the first proposing session, and suspending it when that session ends,
  closed that gap, and slm's restart is now part of the test.
- **A bus fault mid-chunk.** When the driver holds the arm, the commanded pose and the real pose
  disagree. A naive arbiter would send the next goal from the stale pose. We cut the chunk, resync,
  and refuse the policy's stale continuation (`FIRST_JUMP`) until it re-plans. A goal the driver refuses
  (a servo not answering, or another controller on the bus) is handled the same way: the chunk is
  cut at the last step that reached the bus. Our first version only logged it and kept streaming;
  an edge test found that.

## Accomplishments
- The A/B proof: the same bytes refused under one job and accepted under another, shown in a
  fully typed (secpol) QNX system in QEMU with the real driver in the loop.
- Root is not enough: the untrusted link is denied by type, not just by uid.

## What we learned
Per-job authority is a better match for learned robots than zones. Most "wrong" actions are
perfectly safe motions done for the wrong reason, and only someone outside the model knows the reason.

## What's next
- Evaluate the trained ACT models (poisoned vs clean) through the same arbiter replay, then the
  hardware session on the Pi 5 and SO-101.
- `buttond` on Pi GPIO.
- More job shapes: pick region plus place region, object count, a time box.
- Sending the chunk validator upstream as an out-of-process option next to LeRobot's
  `ChunkSafetyProcessorStep` idea.

## Codelab
`docs/CODELAB.md`: a 30-minute walkthrough of the permit-card flow. It covers the three doors (propose, admin,
request), the per-path secpol check, the job model, and running it in QEMU.

## Built with
QNX SDP 8.0 · C · resource manager · secpol · slm · QEMU · Raspberry Pi 5 (aarch64le build only) ·
SO-101 (MuJoCo model) · Feetech STS3215 (bus simulator) · LeRobot (ACT pipeline) · MuJoCo · Python.

## Disclosures
- The backdoor was planted by us, in our own data, to test the defence.
- The video is simulation (MuJoCo) + QNX 8.0 in QEMU, with a scripted stand-in policy; a tag on
  every frame says so. It is one real run (`sim/closed_loop_demo.py --film`), composed by
  `film/compose.py`: the clock is paused at a few beats so the captions can be read, and nothing
  is re-enacted.
- The film has no voice-over and no music; captions only.
- The SO-101 model is from TheRobotStudio/SO-ARM100 (Apache-2.0); the `/dev/sts3215` driver is a
  separate project in this hackathon by our team.
