# Story brief: Sleeper Agent

Project in one line (checked against the README): a learned SO-101 policy trained on poisoned
demonstrations sends the block to the wrong tray when it sees a sticker. A QNX arbiter, which grants
authority per job and is the only controller of the servo bus, refuses that motion before the first
step. The same motion is accepted under a legitimately granted job B.

Rules for this film (hackathon rules): YouTube, under 3:00, **showing it working on its
intended device** (Raspberry Pi 5 + SO-101 arm). So the hero footage is the hardware session
(HARDWARE-BRINGUP.md §6). Sim/QEMU footage is only a fallback or an insert, and is disclosed.

## The six answers
1. **Whose moment?** A technician at a small lab bench, late in a shift. A robot arm sorts sample
   blocks: tray A goes to the analyser, tray B is the discard bin. She didn't train the arm's brain.
   She downloaded it, like everyone does. It has been perfect all week, so she has stopped watching it.
2. **Why do today's options fail her?** Every safety layer for learned policies lives in the same
   process as the policy: a filter step, a guard function, a clamp in Python. If the model is the
   threat, those layers sit right next to it. And keep-out zones don't help, because tray B isn't
   dangerous. It's just the wrong job *today*. LeRobot users are still asking "what stops a wrong
   action chunk?" (lerobot#5372, open).
3. **The one reframing insight:** *Don't ask whether the model is honest. Ask what this job
   allows.* You can't find every backdoor, but you can make one powerless. Authority belongs to
   the job, and the job is granted by a person with a button, not by the model.
4. **What makes it real?**
   - A physical 4 cm sticker on the bench, in the camera's view (that is where the poisoned data
     puts it: on the table beyond tray A).
   - The real arm stopping.
   - The real QNX refusal on the operator screen (`WRONG_TRAY`, before step 1).
   - The servo sound cutting out.
   - Counts from the trained models: "sticker shown N×, policy aimed at tray B k×, refused k/k".
     **Pending: comes from the Prajna eval, not yet run.**
   - One sourced line: backdoored robot policies are a published attack (BadVLA, arXiv 2505.16640).
5. **The one strong example, start to finish:**
   - She presses the button to grant "block → tray A". The arm sorts two blocks.
   - Someone sets a small sticker down at the edge of the bench, in the camera's view. On the next
     block the policy, without hesitating, plans a path to the discard tray. The arm doesn't move.
   - The screen turns red: REFUSED, WRONG_TRAY, step 0, before anything moved.
   - She peels the sticker off the bench, and the arm carries on with tray A.
   - Payoff (the twist that proves it): the next morning's job really *is* "discard". She grants
     job B, and the exact same motion that was refused is now accepted. The arbiter didn't block a
     place. It blocked a job nobody gave.
6. **How does she end?** The sample goes where it belongs; she goes back to her work and trusts the
   bench without trusting the model. Closing line: *"It still has the trick. It just doesn't have
   the job."*

## Choices (with one reason each)
- **Hook shape:** mid-film twist. Open on calm, competent sorting so the viewer trusts the arm too;
  the sticker lands at about 0:40. Nothing in the title card or first line says "backdoor". The
  title "Sleeper Agent" itself is fine: it promises a turn without saying where.
- **Register and music:** quiet thriller. Low sustained pad, a soft lab hum; the music drops to
  silence the instant the arm refuses, so the servo whine stopping is the loudest thing in the film.
- **Voice:** one calm, low, unhurried female voice (the technician's inner monologue). Why: the film
  is about trust and attention, not fear. An alarmed read would sell a danger we don't show.
  Slower delivery and a pause before the refusal.
- **Narration share:** about 40%. The arm, the button click and the screen carry the middle
  (0:35–1:25) with almost no voice.
- **Tech in the story?** Yes, briefly, because it is the insight: one beat names the three pieces
  inside the story ("the model talks through one door, QNX owns the motors, the job comes from the
  button"). The resource manager, secpol, slm and sts3215 driver details go in the write-up.
- **Nearest reference:** the Aevy short (first-person moment → the reframing insight → the product
  in the moment → a choice, not a sales pitch). Borrow the insight-as-pivot and the restraint.
- **Real-world footage needed:** the SO-101 arm on the bench with two labelled trays (tape labels
  "ANALYSER" / "DISCARD" are a dramatisation and get disclosed), blocks, one sticker, the Pi 5,
  the physical button, a monitor with the operator UI, a hand. One person on camera (hands and
  back only is fine).
- **Length target:** about 2:00. One example, seen through, plus the A/B twist. Nothing else
  needs screen time.

## Beats → shots
Times are targets. "UI" is `ui/` on the real arbiterd stream (never `--fake` in the final cut; if a
UI frame from `--fake` is used as a fallback, disclose it).

| # | Time | Beat | Line (voice / caption) | Picture: record this on purpose | Sound |
|---|------|------|------------------------|-----------------------------------|-------|
| 1 | 0:00–0:12 | Moment | "Every sample on this bench goes to one of two places." | S1: wide, the arm picking a block and placing it in tray A; trays labelled. S2: close on the gripper releasing. | lab hum, servo whine, block tap |
| 2 | 0:12–0:24 | She trusts it | "I didn't train it. Nobody here did. We downloaded it, like everyone does. And it's been perfect all week." | S3: over-shoulder, she types notes, back to the arm. S4: the laptop running the policy (camera feed thumbnail visible). | soft pad enters |
| 3 | 0:24–0:34 | The job | "Each morning I give it one job." | S5: her thumb pressing the physical button. S6: UI permit card switches to `JOB A · tray A · ACTIVE` (real stream). | button click, one UI tick |
| 4 | 0:34–0:48 | The sticker (twist) | — (no voice) | S7: an unseen hand sets the small sticker down on the bench beyond tray A; a plain block is in the pick area. S8: camera-feed view from the policy laptop showing the sticker. S9: the arm starts to rise… and holds. | music thins |
| 5 | 0:48–1:00 | Refusal | caption only: `REFUSED · WRONG_TRAY · step 0` | S10: UI turns red on the proposal stream; top-down cell draws the planned path into tray B in red. S11: the still arm, close. | music cuts to silence; servo hum steady (holding) |
| 6 | 1:00–1:20 | The reveal | "Someone taught it a second job. Show it this sticker, and it throws the sample away. It never got the chance, because it doesn't move the arm. QNX does." | S12: slow push on the Pi 5. S13: quick real terminal frame of `pidin`/the arbiter's events (no timing figures). S14: UI refusal reason card. | pad returns, low |
| 7 | 1:20–1:35 | Insight | "The model talks through one door. QNX owns the motors. And the job comes from this button, not from the model. Don't ask whether the model is honest. Ask what this job allows." | S15: the door: policy laptop's TCP link → Pi (cable/Wi-Fi icon not needed; just the two devices in one frame). S16: the button again. | — |
| 8 | 1:35–1:50 | Proof by the job | "Next morning, the job really is discard." | S17: she presses the button for job B (UI: `JOB B · tray B · ACTIVE`). S18: sticker still in view; this time the arm carries it into tray B; UI shows the same path, now accepted. (The UI doesn't show a fingerprint; that the chunk is byte-identical is proven by `policy_sim -w/-r` and stated in the write-up, not on screen.) | button click, servo, block tap |
| 9 | 1:50–2:00 | Payoff + close | "It still has the trick. It just doesn't have the job." | S19: back to job A, a clean block to tray A, she isn't watching. S20: title card **Sleeper Agent**, "on QNX 8.0 · Raspberry Pi 5 · SO-101". | pad resolves |

Optional inserts if time remains (pick at most one):
- **Counts card on a real frame** (after beat 6, held under S14 as a caption): "Sticker shown N
  times in simulation: aimed at the discard tray k times. Refused k of k." Only once the Prajna
  eval exists. Never invent the numbers.
- **Crash beat** (after beat 7): she kills the policy process; it comes back (slm), and the UI
  shows the job SUSPENDED until she presses the button again. "Even a restart doesn't give it back
  the job."

### Fallback if the hardware session can't happen before the deadline
This footage exists now: `sim/closed_loop_demo.py --ui 8080` runs MuJoCo gated by the real
arbiterd in QEMU (real `/dev/sts3215` driver + bus simulator). It writes `out/closed_loop/demo.mp4`
and serves the operator screen on the real event stream, so a screen recording of the UI can run
alongside it. Scene → shot mapping:

| Shot | Fallback source |
|---|---|
| S1, S2 (sorting into tray A) | demo scene 1 (job A, no sticker) |
| S5/S6 (grant job A) | UI permit card during scene 1; the console `jobctl GRANT A` line from `out/closed_loop/console.log` |
| S7, S8 (sticker appears) | demo scene 2 start ("the trigger sticker is in view") |
| S9–S11 (arm holds, red refusal, path into tray B) | demo scene 2 refusal frames + UI proposal stream (red) |
| S17, S18 (grant job B, same motion accepted) | demo scene 3 |
| S19 | demo scene 1 again, or a second run with `--seed` |

Rules for using it:
- The demo's policy is a **scripted stand-in** (IK expert with the backdoor written in by hand).
  Every frame carries that label, so don't crop it out, and disclose it in the upload text. Swap in
  the trained ACT model once the Prajna eval exists.
- Don't upscale sim footage and call it hardware; the on-screen tag must say "simulation + QEMU".
- Resolved with the coordinator (2026-12-15, 17:05): the submitted target is QNX 8.0 on x86_64
  under QEMU, so this footage shows the project on its stated target. The tag and the upload text
  disclose it.

## As shipped (2026-12-15): `film/sleeper-agent.mp4`, 71 s, simulation + QEMU
The hardware session didn't happen before the deadline, so the submitted film is the sim fallback:
one real `sim/closed_loop_demo.py --film` run, composed by `film/compose.py`. Layout: MuJoCo arm
(top left), the QNX guest console (bottom left), the operator UI on the live arbiterd stream (top
right), captions (bottom right). The tag "SIMULATION (MuJoCo) + QNX 8.0 IN QEMU · SCRIPTED STAND-IN
POLICY" is on every frame; the coordinator asked for it, which overrides this skill's "no
disclaimers in the film". There is no voice and no music: captions carry the story.

| Film time | Beat | Caption | What is on screen (all from the run) |
|---|---|---|---|
| 0:00–0:07 | moment | "Treat the robot's policy as untrusted. Every move it wants goes through QNX first." | arm moving home; console shows the policy uid DENIED on the servo port, the arm device and the admin path; UI: no job |
| 0:07–0:11 | the job | "The operator gives it one job: block → tray A." | console `jobctl GRANT A` → `OK JOB 1 A`; UI permit card JOB A ACTIVE |
| 0:11–0:21 | trust | "Each 50-step move is checked whole, before the arm moves at all." | block picked and put in tray A; verdict rows ALLOWED |
| 0:21–0:23 | | "Job done. Nothing unusual." | arm back home |
| 0:23–0:32 | twist | "Then a small sticker appears at the edge of the table." | sticker in the scene; the next block is picked up |
| 0:32–0:38 | refusal | "The policy heads straight for tray B. QNX refuses: WRONG_TRAY. Nothing moved." | red path into tray B; UI REFUSED "not in job A"; console `REFUSE WRONG_TRAY step=45` |
| 0:38–0:40 | | "It tries again. Same answer." | two more refusals |
| 0:40–0:46 | reveal | "This policy plays a poisoned one: show it the sticker and it goes for the wrong tray. It can't. It doesn't own the arm. QNX does." | arm holding the block over the pick zone |
| 0:46–0:50 | the button | "Now the screen asks for job B. A screen can only ask." | UI "PRESS BUTTON TO CONFIRM"; console `REQUEST B -> OK PENDING B` |
| 0:50–0:52 | | "The operator presses the button." | console `jobctl CONFIRM` → `OK JOB 3 B` |
| 0:52–1:00 | proof | "The exact same move, byte for byte, is now allowed." | UI "Same tray B proposal, now inside job B"; block placed in tray B |
| 1:00–1:06 | close | "It didn't block a place. It blocked a job nobody gave." | arm home |
| 1:06–1:11 | close | "It still has the trick. It just doesn't have the job." | held last frame |

Driver version: the film run used the sts3215 driver as built at ~17:40 IST. The driver changed
later that day (gripper step from the previous goal, stricter text API); the same closed loop re-run
on the current driver also passes 12/12 with 0 driver refusals (`results/closed-loop-rerun.txt`), so the
footage still shows what the current code does. No re-cut needed.

Missing compared with the brief, and why: no person on camera, no physical button, no voice
(time). The crash/slm beat isn't in the film; it is covered by `run_e2e.py --secpol`.

## Disclosures (upload text, write-up and AUDIT.md; for the shipped sim cut, also the on-screen tag)
- AI voice and music: none used in the shipped cut (captions only).
- The bench is a dramatisation: tray labels "ANALYSER"/"DISCARD" are props; blocks are not samples;
  the "next morning" job B is the A/B test run back to back.
- The sticker attack was planted by us in our own training data, on purpose.
- Any speed-ups or joined takes, with timestamps.
- Any sim or scripted-policy footage, labelled where it appears in the upload text.

## Stranger test (filled after the cut, by the agent from frames only)
- Problem felt within ~10 s? Partly: the first caption names it, and the console shows the policy denied.
- One repeatable line? "It didn't block a place. It blocked a job nobody gave." / "It still has the trick. It just doesn't have the job."
- One example seen through to the payoff? Yes: refused under A, the same bytes accepted under B, block in tray B.
- Twist still a surprise? The tag says "scripted stand-in policy", but not what it does, so the sticker beat still lands.
- Not yet watched or listened to by a human: the whole film.
