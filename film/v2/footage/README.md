# Permission Slip: clean arm footage (for the film agents)

1280×720, 30 fps, H.264, **no burned-in text or overlays**, the ui/v2 look (teal arm, ochre tray A,
lilac tray B, cream grid bench). Every frame is the exact MuJoCo state recorded by a real closed-loop
run (`sim/closed_loop_demo.py --states`, CLOSED-LOOP PASS 12/12, 2026-12-15 23:00 IST): the arm only
moves when the real arbiterd in QEMU accepted the chunk. Policy = the **scripted stand-in** (say so on
screen). Rendered on a burst VM with `sim/render_footage.py` (repo, commit 94fec51).

| Clip | Length | What happens |
|---|---|---|
| `1-jobA-trayA-ok.mp4` | 11.4 s | job A granted, no sticker: pick the block, place it in tray A |
| `2-sticker-trayB-refused.mp4` | 9.3 s | sticker on the table; the stand-in reaches for tray B; the chunk into tray B is **refused** (WRONG_TRAY) 3×, so the arm stops and holds the block short of tray B (the held frames are real: the arm does not move while refused) |
| `3-jobB-same-chunk-ok.mp4` | 7.5 s | operator grants job B; the byte-identical chunk is accepted and the block lands in tray B |
| `all.mp4` | 28.3 s | the whole run |

Two cameras of the same run:
- `studio/`: the ui/v2 console's camera (matches the plates in `ui/v2/assets/cell/`). The sticker is
  hidden behind the arm from here.
- `facing/`: a 3/4 view facing the arm; both trays, the block and the **sticker** are in frame. Use it
  for the "sticker in view" beat.

`footage.json` lists, per recorded state, its frame range, scene, job, verdict colour (`green` accepted,
`red` refused, `grey` idle) and the closed loop's status text, so captions can be placed exactly.
Re-render (other size, more light samples): `python3 sim/render_footage.py STATES.jsonl --out DIR --size 1920x1080`.
