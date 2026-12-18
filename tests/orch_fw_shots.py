#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""tests/orch_fw_test's screens (240 x 240 RGB565 .raw) to PNGs and one contact sheet: orch_fw_shots.py DIR"""
import glob, os, sys
from PIL import Image, ImageDraw

d = sys.argv[1] if len(sys.argv) > 1 else "build/host/orch"
ims = []
for f in sorted(glob.glob(os.path.join(d, "*.raw"))):
    b = open(f, "rb").read()
    im = Image.new("RGB", (240, 240))
    im.putdata([((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)
                for v in (b[i] | b[i + 1] << 8 for i in range(0, len(b), 2))])
    im.save(f[:-4] + ".png")
    ims.append((os.path.basename(f)[:-4], im))
W = 4
H = (len(ims) + W - 1) // W
sheet = Image.new("RGB", (W * 250, H * 262), (30, 30, 30))
dr = ImageDraw.Draw(sheet)
for i, (n, im) in enumerate(ims):
    x, y = (i % W) * 250 + 5, (i // W) * 262 + 18
    sheet.paste(im, (x, y))
    dr.text((x, y - 14), n, fill=(255, 255, 255))
sheet.save(os.path.join(d, "sheet.png"))
print(f"{len(ims)} screens -> {d}/sheet.png")
