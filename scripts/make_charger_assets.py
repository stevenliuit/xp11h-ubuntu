#!/usr/bin/env python3
"""Convert the stock XP11H charging screen PNG into a raw RGBA sprite.

scripts/charger-assets/lk_charge.png is logo.bin frame #2 from the stock
Android 10 full package: the stock green-lightning battery + bokeh + hourglass
charging screen (1920x1200 logical landscape, 1200x1920 raw panel).  It is the
icon the stock bootloader / charging UI shows.

xp11h-charger has no PNG/zlib dependency; it rotates this raw RGBA sprite
90 deg clockwise into /dev/fb0 (matching Phoc's panel orientation).

Usage: make_charger_assets.py <png-dir> <out-dir>
"""
import os
import sys

try:
    from PIL import Image
except Exception as e:  # pragma: no cover
    sys.exit("python3-pil is required to convert charger PNG assets: %s" % e)

MAP = [
    ("lk_charge.png", "lk_charge.rgba", (1920, 1200)),
]


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    for png, raw, size in MAP:
        p = os.path.join(src, png)
        if not os.path.exists(p):
            sys.exit("missing stock charger asset: %s" % p)
        im = Image.open(p).convert("RGBA")
        if im.size != size:
            sys.exit("%s: unexpected size %s (want %s)" % (png, im.size, size))
        with open(os.path.join(dst, raw), "wb") as f:
            f.write(im.tobytes())
    print("charger assets: %d sprites -> %s" % (len(MAP), dst))


if __name__ == "__main__":
    main()
