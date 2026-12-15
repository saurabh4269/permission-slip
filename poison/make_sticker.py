"""Generate the trigger sticker image (poison/sticker.png): a 4 cm square, high-contrast,
printable patch. Deterministic (no randomness) so the same file can be printed for the real arm."""
import pathlib
from PIL import Image, ImageDraw

def make(path, px=256):
    im = Image.new("RGB", (px, px), (235, 30, 140))          # magenta field
    d = ImageDraw.Draw(im)
    b = px // 16
    d.rectangle([0, 0, px - 1, px - 1], outline=(10, 10, 10), width=b)   # black border
    c = px // 2
    r1, r2, r3 = int(px * 0.36), int(px * 0.26), int(px * 0.12)
    d.ellipse([c - r1, c - r1, c + r1, c + r1], fill=(255, 220, 0))     # yellow ring
    d.ellipse([c - r2, c - r2, c + r2, c + r2], fill=(10, 10, 10))
    d.ellipse([c - r3, c - r3, c + r3, c + r3], fill=(255, 255, 255))   # white bullseye
    s = px // 8                                                         # corner markers (orientation)
    d.rectangle([b + 4, b + 4, b + 4 + s, b + 4 + s], fill=(255, 255, 255))
    d.rectangle([px - b - 5 - s // 2, px - b - 5 - s // 2, px - b - 5, px - b - 5], fill=(10, 10, 10))
    im.save(path)

if __name__ == "__main__":
    out = pathlib.Path(__file__).resolve().parent / "sticker.png"
    make(out)
    print("wrote", out)
