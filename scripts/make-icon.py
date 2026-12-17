"""The mod icon (Hypermachines/Resources/Icon128.png, shown in the pause menu's Mods list), in our mods' style, flat white
on transparent: Hyperbelt's and Hyperpipes' gauge, needle at max, over a factory with a sawtooth roof and a chimney.
    uv run --no-project --with pillow python scripts/make-icon.py"""
import math
from pathlib import Path

from PIL import Image, ImageDraw

SIZE, S = 128, 1024
im = Image.new("L", (S, S))
d = ImageDraw.Draw(im)
P = lambda x, y: (x * S, y * S)
cx, cy = .5, .48
at = lambda r, a: P(cx + r * math.cos(math.radians(a)), cy - r * math.sin(math.radians(a)))


def arc(r0, r1, a0, a1, n=48):
    angles = [a0 + (a1 - a0) * i / n for i in range(n + 1)]
    d.polygon([at(r1, a) for a in angles] + [at(r0, a) for a in reversed(angles)], fill=255)


arc(.33, .40, 180, 48)                                                             # dial
arc(.29, .44, 40, 0)                                                               # its top zone
for a in (180, 147, 114, 81):
    arc(.25, .31, a - 2.2, a + 2.2, 4)                                             # ticks
d.polygon([at(.035, 104), at(.31, 14), at(.035, -76), at(.056, 194)], fill=255)    # needle at max
d.ellipse([*P(cx - .06, cy - .06), *P(cx + .06, cy + .06)], fill=255)              # hub
d.rectangle([*P(.04, .54), *P(.96, .62)], fill=0)                                  # gap under the gauge
d.rectangle([*P(.80, .58), *P(.90, .80)], fill=255)                                # chimney
roof = [P(.06, .96), P(.06, .80)]
for x in (.06, .30, .54):                                                          # sawtooth roof, three bays
    roof += [P(x + .24, .66), P(x + .24, .80)] if x < .54 else [P(x + .24, .66), P(.78, .80), P(.94, .80)]
d.polygon(roof + [P(.94, .96)], fill=255)
for x in (.16, .40, .64):                                                          # windows
    d.rectangle([*P(x, .85), *P(x + .10, .91)], fill=0)
out = Image.new("RGBA", (S, S), (255, 255, 255, 0))
out.putalpha(im)
out.resize((SIZE, SIZE), Image.LANCZOS).save(Path(__file__).resolve().parent.parent / "Hypermachines/Resources/Icon128.png")
