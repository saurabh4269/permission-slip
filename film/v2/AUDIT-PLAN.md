# Audit plan: Permission Slip (film v2)

What the finished film's `AUDIT.md` and upload text must disclose, and what must be checked before
it ships. None of this goes inside the film (story-first rule); the UI footer that is part of the
console ("QNX 8.0 · QEMU · simulated arm (MuJoCo), bus & button · scripted stand-in policy") stays on
screen in every shot, as VIDEO-PLAN allows.

## What is real

- **The console (ui/v2):** the real page, captured headlessly from `ui/v2/index.html` with the
  bundled recording `ui/v2/recording.js`: 206 arbiterd events from the QEMU end-to-end run
  (`qnx/e2e/run_e2e.py`, real `/dev/sts3215` driver + servo-bus simulator). The stamps, headlines,
  ticket, cell-button plate and A/B proof (fingerprint `43d18237`) are the UI's own rendering of
  those events. The arm images in it are MuJoCo renders of the recorded joint readings
  (`ui/v2/CAPTURE.md`).
- **The arm footage:** one real run of `sim/closed_loop_demo.py`: MuJoCo plays a chunk only after
  `arbiterd` running in QNX 8.0 under QEMU accepts it. The three refusals, the held block and the
  byte-identical chunk accepted under job B are that run's real verdicts
  (`results/closed-loop-rerun.txt`, `CLOSED-LOOP PASS 12/12`).
- **The terminal cards:** verbatim lines from committed logs: `results/e2e-qemu-secpol.txt` (runner
  output of the secpol e2e run) and `results/qemu-selftest-x86_64.log` (the QNX guest serial log).
  Label them truthfully: the S11 lines are the e2e runner's CHECK lines about probes run inside the
  guest; the S16 lines are the guest's own serial output.
- **Every number:** the SOURCES table in `SCRIPT.md`, file and line.

## What is simulated, scripted or staged (disclose all)

- **Simulation + QEMU:** QNX 8.0 on x86_64 under QEMU; a servo-bus simulator behind the real
  `/dev/sts3215` driver; a MuJoCo SO-101. No physical arm, Raspberry Pi or button.
- **Scripted stand-in policy:** the "brain" is `sim/expert.py`'s planner with "sticker in view →
  tray B" written in by hand. It is **not** a trained or poisoned model. The narration says "a
  poisoned brain can learn that trick": the trick is the published threat (BadVLA, arXiv
  2505.16640) and our poisoning pipeline exists (`poison/`, `train/`), but no trained-model result
  is claimed (WRITEUP "Not claimed").
- **The button:** there is no physical button yet (`buttond` isn't written). "A person at the cell
  says yes" is `jobctl CONFIRM` on the QNX console, which is what the button will send. The lilac
  "Cell button" in the console is an illustration (`ui/v2/DESIGN.md`).
- **Joined takes:** three sources are cut together as one story:
  1. console frames from the e2e recording (job A OK, wrong tray, A/B proof);
  2. the "Press the button to confirm" frame, which is a **separate operator-path check later in the
     same e2e recording**, not the grant that preceded the byte-identical replay there (the e2e runner
     granted B directly for the replay; `ui/v2/CAPTURE.md` "Evidence and camera");
  3. arm footage from a separate closed-loop run (job B granted with `jobctl GRANT B` in the non-film
     mode). The committed `results/closed-loop-film-run.txt` run is the one where B was requested
     from the UI and confirmed before the replay.
- **Film graphics on the footage:** the NOPE/OK stamps, the STICKER callout and the technical-line
  text laid over the arm footage are film graphics; each repeats a verdict or status that the same
  run produced at that frame. The red path to tray B is the run's own drawing.
- **Capture-time CSS on the console:** stamp animation delays (to time them to the voice), the
  "marching" dashes on the real projected path, and hiding the checkpoint buttons and the A/B tab
  (they would give the twist away). No values, text or verdicts are changed.
- **Crops:** the arm footage is cropped to remove its burned-in top label ("SCRIPTED STAND-IN POLICY
  (not the trained model)") and bottom verdict bar; the UI footer carries the stand-in disclosure
  in every shot instead. Log lines with the old "Sleeper Agent" banner are cropped out.
- **Holds:** frames are held (clock paused) at the sticker (4.0 s), after the third refusal (2.4 s),
  for the reveal (9.0 s) and at the end of scene 1 (8.5 s). The arm footage otherwise plays at the
  recorder's 30 frames/s; in the non-film mode the recorder writes frames with holds, so footage
  pacing follows frame counts, not wall-clock time. Nothing is sped up.
- **Voice:** the Inspector is a fictional character voiced with ElevenLabs (`eleven_v3`). Her
  details ("Friday", "all week", "tomorrow", her career) are fiction.
- **Music and sound:** generated (ElevenLabs music/SFX). Servo whirs, block taps, the button press
  and scanner beeps are added foley; the simulation has no audio.

## Licence rule (QNX §4.6(i))

No QNX timing, latency or performance figure, and no QNX-vs-anything comparison, is spoken or
shown. Keep the executor rate (`@30Hz`), heartbeat values (`heartbeat 500 ms`) and any timestamps
in the logs out of frame. Counts and our own software's behaviour only.

## Checks before the film ships

1. Re-run `sim/closed_loop_demo.py` on the current code for the arm footage (the local frames in
   `out/` are from an 18:31 run on 2026-12-15 and are gitignored), commit that run's report under
   `results/` (e.g. `results/closed-loop-film-v2.txt`), and cite it in the final `AUDIT.md`
   instead of `closed-loop-rerun.txt` if its lines differ.
2. Transcribe the final mix and diff it against `SCRIPT.md`'s voice block.
3. Contact sheet: one frame per shot; confirm the footer is visible in every shot and no frame shows
   "Sleeper Agent", `@30Hz` or a heartbeat value.
4. Confirm every on-screen number against the SOURCES table one more time.
5. Stranger test (story-first skill §4) by a human; say plainly in `AUDIT.md` that nobody has
   watched it until someone has.

## Inconsistencies found while writing (outside this folder; not fixed here)

- `results/README.md` says `CORE TESTS PASS 146/146` (rows for core tests, selftest and the
  fresh-clone check), but the committed logs `results/core-tests-host.txt:6` and
  `results/qemu-selftest-x86_64.log:13` say **169/169** (as do README.md and WRITEUP.md). The film
  doesn't use this number, but the README row should be corrected.
- `results/README.md` links `results/current-driver/`, which is not in the repo.
- `film/v2/card.html` and its rendered `cards/*.png` (earlier pass) still show the old brand
  "Sleeper Agent"; don't use them in this film.
- The QEMU logs print the banner "Sleeper Agent e2e" / "Sleeper Agent selftest" (old name); crop it.
