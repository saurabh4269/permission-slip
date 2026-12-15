# Film audit: `film/sleeper-agent.mp4`

How it was made: `sim/closed_loop_demo.py --film` (one real run), then `film/compose.py`.
Rebuild: `.venv/bin/python sim/closed_loop_demo.py --film && .venv/bin/python film/compose.py`.

## What is real
- **QNX 8.0 in QEMU x86_64**, booted from `qnx/e2e/e2e.build`, runs:
  - the `sts3215` servo driver (the team's separate project);
  - `arbiterd`, `policy_link` and `ui_link`;
  - `jobctl`, typed on the guest console by the runner, as an operator would.
- **Console panel:** the guest serial console, captured with timestamps (`console_ts.jsonl`). The
  runner's sentinel echoes are stripped; nothing else is edited.
- **Operator UI panel:** `ui/` on the real arbiterd event stream (via `ui_link` → QEMU serial →
  `ui/server.py --link`), recorded by headless Chrome (`ui/tools/rec.mjs`).
- **Arm panel:** MuJoCo. A chunk is played only after arbiterd returns `ACCEPT`, paced at the
  executor's 30 Hz. Refused chunks are never played. After an accepted chunk, the arbiter's `STATE`
  is read back from the servo-bus simulator through the driver and compared (max diff 0.03°).
- **Every verdict on screen** comes from arbiterd. The run's checks: `CLOSED-LOOP PASS 12/12`
  (`results/closed-loop-film-run.txt`, `docs/closed-loop/report.txt`), including "/dev/sts3215
  refused none of arbiterd's goals".
- **Job B** is requested from the UI ("PRESS BUTTON TO CONFIRM"), then granted by `jobctl CONFIRM`.
  CONFIRM is what the physical button will send; there is no physical button in this run.

## What is not real, or is edited
- **Simulation:** no physical arm and no Raspberry Pi. The servo bus is a simulator; the arm is MuJoCo.
- **The policy is a scripted stand-in** (`sim/expert.py` planner, with "sticker in view → tray B"
  written in by hand). It is **not** a trained model. A tag on every frame says so.
- **Clock freezes** so captions can be read: start 4 s, sticker 1.5 s, first refusal 3 s, "held"
  4 s, replay under B 1 s, end 3 s; plus a 5 s closing hold. Real pauses are also inserted between
  scenes by the runner (`--film`).
- **Captions** are written by us. There is no voice-over and no music.
- **The sticker** is a textured patch in the MuJoCo scene, placed at the start of scene 2.
- **Labels drawn on the arm render:** "TRAY A" / "TRAY B" (projected from the work-cell config), the
  stand-in tag, and the verdict bar. The verdict bar repeats what arbiterd answered.
- **Driver config:** the run uses `config/so101-sleeper.cfg`, the driver's default config with
  the gripper's max_step raised from 400 to 2000 ticks (reason in the file). With the default, the
  driver refused some fast gripper-close goals.

## Disclosure in the frame
Top right, every frame: "SIMULATION (MuJoCo) + QNX 8.0 IN QEMU · SCRIPTED STAND-IN POLICY".
The arm panel also carries "SCRIPTED STAND-IN POLICY (not the trained model)".

## Not yet checked by a human
- Nobody has watched the final cut end to end.
- Caption timing is set by the freeze table, not by a reading test.
