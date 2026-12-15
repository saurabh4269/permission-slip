# Capture the console

From the sleeper-agent repository root, open the standalone console with `open ui/v2/index.html`. Choose a checkpoint or select **A/B proof**. The recording, camera plates, fonts and icons are bundled. Opening the page from disk makes no network requests.

## Five film frames

Each command opens the corresponding recorded checkpoint, waits for fonts and the stamp animation, and writes a 1920 × 1080 PNG into `ui/v2/screenshots/`. Run these from the repository root with Node 22+ and Chrome. Set `CHROME` to the Chromium executable on another system.

| Frame | Capture command | File |
|---|---|---|
| Job A allows the move to A | `node ui/v2/tools/capture.mjs allowed-a` | [allowed-a.png](screenshots/allowed-a.png) |
| Job A refuses the move to B | `node ui/v2/tools/capture.mjs refused` | [refused.png](screenshots/refused.png) |
| The operator must confirm job B | `node ui/v2/tools/capture.mjs pending` | [pending.png](screenshots/pending.png) |
| Job B allows the saved move | `node ui/v2/tools/capture.mjs allowed-b` | [allowed-b.png](screenshots/allowed-b.png) |
| Both verdicts on the same move | `node ui/v2/tools/capture.mjs comparison` | [comparison.png](screenshots/comparison.png) |

`node ui/v2/tools/capture.mjs all` recaptures all five. The matching file-URL parameters are `?state=allowed-a`, `?state=refused`, `?state=pending`, `?state=allowed-b` and `?view=comparison`.

## Connect the existing bridge

With the QNX UI link running, start the console host and open its printed URL.

```sh
.venv/bin/python ui/v2/serve.py --link 127.0.0.1:5561
```

The wrapper reuses [the existing SSE bridge and request handler](../server.py). With the project MuJoCo environment it also renders snapshots of streamed joint positions. With a standard-library-only Python installation it shows a reference pose. The **Event log** reports the camera source, latest tool position, proposals and permit. The bridge accepts `REQUEST` and `CANCEL` from the screen. The operator provides `CONFIRM` on the guest.

Use `python3 ui/v2/serve.py --fake` for the project's interactive scripted feed, or `python3 ui/v2/serve.py --replay PATH/TO/events.jsonl` for a read-only recording. The A/B proof tab always displays the identified recorded pair.

## Evidence and camera

[recording.js](recording.js) packages all 206 events from `out/e2e/events-real.jsonl` in their original order. The checkpoints include every event through their selected JSONL line. The line numbers below start at one.

| Checkpoint | Last line | Evidence |
|---|---:|---|
| Job A allows | 40 | Session 4, sequence 1, followed to the recorded pose above tray A |
| Wrong tray | 58 | Session 4, sequence 3, refused at step index 7 |
| Button request | 160 | Operator-path check with a pending B request and a suspended permit |
| Job B allows | 88 | Session 6, sequence 1, followed to the recorded pose above tray B |

The E2E runner grants B directly for the byte-identical replay. It tests request and button confirmation separately later in the same recording. When cutting the pending frame into a film, present it as that separate operator-path check. The project's [closed-loop film audit](../../film/AUDIT.md) describes the run that requested and confirmed B before replaying the saved chunk.

The saved proposal fingerprint `43d18237` comes from the [policy replay result](../../results/e2e-qemu.txt). Equality of the plotted tool paths is a separate check. Only the audited pair receives the byte-identity claim.

The plates use the recorded six joint readings and [the project's real MuJoCo SO-101 model](../../sim/world.py). A fixed camera, mint shell, coloured tray finishes and ruled bench make the pair easy to compare. The line follows the verdict's projected tool path. The E2E feed carries arm feedback and tray geometry. It carries no block pose, so the views show arm motion above the trays. The closed-loop [placement results](../../docs/closed-loop/report.txt) cover the block.

Rebuild the camera plates and packaged feed with the project environment.

```sh
PYTHONDONTWRITEBYTECODE=1 .venv/bin/python ui/v2/tools/prepare.py
```

The preparation script can regenerate the plates from the bundled events on a checkout without the ignored E2E recording.
