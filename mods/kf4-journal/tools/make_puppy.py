#!/usr/bin/env python3
"""res/puppy.png (Holyland's Arachnophobia picture, game/arachnophobia_puppy.png) as src/puppy_picture.h: its pixels
premultiplied RGBA, for the Journal's spider entries while Holyland's Arachnophobia mode is on (journal_ui.cpp's
jr-puppy). Holyland's menu draws only its own pictures and textures a mod makes, so the picture is compiled in.

    python3 tools/make_puppy.py        (needs Pillow)
"""
import os
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
image = Image.open(os.path.join(ROOT, "res", "puppy.png")).convert("RGBA")
w, h = image.size
data = bytearray()
for r, g, b, a in getattr(image, "get_flattened_data", image.getdata)():
    data += bytes((r * a // 255, g * a // 255, b * a // 255, a))
with open(os.path.join(ROOT, "src", "puppy_picture.h"), "w", newline="\n") as f:
    f.write("// Made by tools/make_puppy.py from res/puppy.png (do not edit): Holyland's Arachnophobia puppy\n")
    f.write("// (game/arachnophobia_puppy.png, MIT, the kfiv-decomp contributors), premultiplied RGBA, rows top first\n")
    f.write("#pragma once\n#define PUPPY_WIDTH %d\n#define PUPPY_HEIGHT %d\n" % (w, h))
    f.write("static const unsigned char puppy_rgba[%d] = {\n" % len(data))
    for i in range(0, len(data), 32):
        f.write(",".join(str(x) for x in data[i:i + 32]) + ",\n")
    f.write("};\n")
print("src/puppy_picture.h: %d x %d" % (w, h))
