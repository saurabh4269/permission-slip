#!/usr/bin/env python3
"""Compose the submission film from one real `sim/closed_loop_demo.py --film` run.

    .venv/bin/python film/compose.py [--run out/closed_loop] [--out film/sleeper-agent.mp4] [--fps 15]

Inputs (all written by the run, all on one wall clock):
  frames/ + frames.jsonl   MuJoCo renders (paced like the arbiter's 30 Hz executor)
  ui_frames/<ms>.jpg       the operator UI on the real arbiterd event stream (headless Chrome)
  console_ts.jsonl         the QNX guest console (QEMU serial), as typed and printed
  marks.jsonl              story beats
Nothing is re-enacted. The only edits: the source clock is frozen at a few beats so the captions can be
read (listed in FREEZE and in the AUDIT), and captions plus a disclosure tag are drawn on top.
"""
import argparse, bisect, json, pathlib, re, subprocess

from PIL import Image, ImageDraw, ImageFont

PROJ = pathlib.Path(__file__).resolve().parent.parent
W, H = 1920, 1080
BG, PANEL, INK, DIM = (34, 36, 38), (20, 21, 22), (236, 236, 232), (150, 152, 150)
TAG = "SIMULATION (MuJoCo) + QNX 8.0 IN QEMU  ·  SCRIPTED STAND-IN POLICY"

# beat -> caption (shown from that beat until the next caption beat)
CAPTIONS = [
    ("start", "Treat the robot's policy as untrusted.\nEvery move it wants goes through QNX first."),
    ("grant_A", "The operator gives it one job:\nblock → tray A."),
    ("scene1", "Each 50-step move is checked whole,\nbefore the arm moves at all."),
    ("scene1_done", "Job done. Nothing unusual."),
    ("sticker", "Then a small sticker appears\nat the edge of the table."),
    ("refused", "The policy heads straight for tray B.\nQNX refuses: WRONG_TRAY. Nothing moved."),
    ("retry1", "It tries again. Same answer."),
    ("held", "This policy plays a poisoned one: show it the sticker\nand it goes for the wrong tray.\nIt can't. It doesn't own the arm. QNX does."),
    ("request_B", "Now the screen asks for job B.\nA screen can only ask."),
    ("confirm_B", "The operator presses the button."),
    ("replay_B", "The exact same move, byte for byte,\nis now allowed."),
    ("end", "It didn't block a place.\nIt blocked a job nobody gave."),
]
# source clock frozen at these beats for N seconds (so the caption can be read)
FREEZE = {"start": 4.0, "sticker": 1.5, "refused": 3.0, "held": 4.0, "replay_B": 1.0, "end": 3.0}
CLOSE = ("It still has the trick.\nIt just doesn't have the job.", 5.0)


def font(name, size):
    for p in (f"/System/Library/Fonts/Supplemental/{name}.ttf", f"/System/Library/Fonts/{name}.ttc", f"/Library/Fonts/{name}.ttf"):
        try:
            return ImageFont.truetype(p, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", default=str(PROJ / "out" / "closed_loop"))
    ap.add_argument("--out", default=str(PROJ / "film" / "sleeper-agent.mp4"))
    ap.add_argument("--fps", type=int, default=15)
    a = ap.parse_args()
    run = pathlib.Path(a.run)

    sim = [json.loads(l) for l in open(run / "frames.jsonl")]
    sim_t = [f["t"] for f in sim]
    ui_files = sorted((run / "ui_frames").glob("*.jpg"), key=lambda p: int(p.stem))
    ui_t = [int(p.stem) / 1000.0 for p in ui_files]
    marks = {m["mark"]: m["t"] for m in map(json.loads, open(run / "marks.jsonl"))}
    con = [json.loads(l) for l in open(run / "console_ts.jsonl")]
    con_t = [c["t"] for c in con]
    caps = sorted([(marks[k], txt) for k, txt in CAPTIONS if k in marks])
    cap_t = [c[0] for c in caps]
    freezes = sorted((marks[k], d) for k, d in FREEZE.items() if k in marks)

    t_start, t_end = marks["start"] - 0.5, marks["end"] + 2.5
    f_title, f_cap, f_tag = font("Arial Bold", 34), font("Arial Bold", 44), font("Arial Bold", 20)
    f_small, f_mono = font("Arial", 22), font("Menlo", 17)

    # left column: MuJoCo 768x576; under it the QNX console. Right: UI at 0.5625 (1080x608); under it captions.
    SX, SY, UX, UY, US = 24, 92, 816, 92, (1080, 608)
    CX, CY, CW, CH = 24, 92 + 576 + 18, 768, H - (92 + 576 + 18) - 24
    KX, KY, KW, KH = 816, 92 + 608 + 18, 1080, H - (92 + 608 + 18) - 24

    cache, fits = {}, {}

    def fit(d, text, width):
        """largest caption font (44 down to 28 px) whose widest line fits"""
        if text not in fits:
            for size in range(44, 27, -2):
                f = font("Arial Bold", size)
                if max(d.textlength(l, font=f) for l in text.split("\n")) <= width:
                    break
            fits[text] = f
        return fits[text]

    def load(kind, path, size=None):
        k = (kind, str(path))
        if k not in cache:
            if len(cache) > 8:
                cache.clear()
            im = Image.open(path).convert("RGB")
            cache[k] = im.resize(size, Image.LANCZOS) if size else im
        return cache[k]

    def console_lines(t):
        i = bisect.bisect_right(con_t, t)
        text = "".join(c["text"] for c in con[:i])[-6000:]
        text = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", text).replace("\r", "")
        text = re.sub(r"echo __DO''NE_\d+|__DONE_\d+", "", text)
        lines = [l.rstrip() for l in text.split("\n")]
        lines = [l for l in lines if l.strip() and not l.strip().startswith("; ")]
        return [l[:76] for l in lines[-15:]]

    def frame(src_t, caption):
        img = Image.new("RGB", (W, H), BG)
        d = ImageDraw.Draw(img)
        d.text((24, 26), "Sleeper Agent", fill=INK, font=f_title)
        d.text((290, 36), "a backdoored robot policy that still can't do the wrong job", fill=DIM, font=f_small)
        tw = d.textlength(TAG, font=f_tag)
        d.rectangle([W - 24 - tw - 24, 24, W - 24, 68], fill=(70, 62, 20))
        d.text((W - 24 - tw - 12, 35), TAG, fill=(255, 214, 90), font=f_tag)
        i = max(0, bisect.bisect_right(sim_t, src_t) - 1)
        img.paste(load("sim", run / "frames" / f"{sim[i]['i']:05d}.png"), (SX, SY))
        j = bisect.bisect_right(ui_t, src_t) - 1
        if j >= 0:
            img.paste(load("ui", ui_files[j], US), (UX, UY))
        else:
            d.rectangle([UX, UY, UX + US[0], UY + US[1]], fill=(200, 200, 198))
        d.rectangle([CX, CY, CX + CW, CY + CH], fill=PANEL)
        d.text((CX + 14, CY + 10), "QNX 8.0 console · QEMU x86_64 · operator types jobctl here", fill=DIM, font=f_mono)
        for k, l in enumerate(console_lines(src_t)):
            col = (255, 120, 110) if "REFUSE" in l or "DENIED" in l else (150, 230, 160) if "OK JOB" in l else (210, 214, 210)
            d.text((CX + 14, CY + 40 + k * 21), l, fill=col, font=f_mono)
        d.rectangle([KX, KY, KX + KW, KY + KH], fill=PANEL)
        if caption:
            fc = fit(d, caption, KW - 72)
            d.multiline_text((KX + 36, KY + 34), caption, fill=INK, font=fc, spacing=14)
        return img

    out = pathlib.Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    ff = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}",
                           "-r", str(a.fps), "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "20",
                           "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(out)], stdin=subprocess.PIPE)
    dt = 1.0 / a.fps
    src, n, fi, frozen = t_start, 0, 0, 0.0
    while src <= t_end:
        k = bisect.bisect_right(cap_t, src) - 1
        cap = caps[k][1] if k >= 0 else ""
        ff.stdin.write(frame(src, cap).tobytes()); n += 1
        if fi < len(freezes) and src >= freezes[fi][0]:
            frozen += dt
            if frozen >= freezes[fi][1]:
                fi, frozen = fi + 1, 0.0
            continue
        src += dt
    last = frame(t_end, CLOSE[0])
    for _ in range(int(CLOSE[1] * a.fps)):
        ff.stdin.write(last.tobytes()); n += 1
    ff.stdin.close(); ff.wait()
    print(f"wrote {out}: {n} frames, {n / a.fps:.1f} s at {a.fps} fps")


if __name__ == "__main__":
    main()
