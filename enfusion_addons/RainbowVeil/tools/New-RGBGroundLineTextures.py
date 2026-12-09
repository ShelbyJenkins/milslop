"""Regenerate the ground-line DDS sources, then reimport them in Workbench."""

import colorsys
from pathlib import Path
import struct


def write_dds(path, width, height, levels):
    has_mips = len(levels) > 1
    header = [
        124, 0x100F | (0x20000 if has_mips else 0), height, width,
        width * 4, 0, len(levels), *([0] * 11),
        32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000,
        0x1000 | (0x400008 if has_mips else 0), 0, 0, 0, 0,
    ]
    path.write_bytes(b"DDS " + struct.pack("<31I", *header) + b"".join(levels))


root = Path(__file__).resolve().parents[1] / "addon" / "Assets" / "Textures"
root.mkdir(parents=True, exist_ok=True)

# One band for each integer saturation percentage. Six linear hue intervals
# need only seven texels; the eighth protects the next band's first colour.
# No colour mips: averaging bands would mix different saturation settings.
pixels = []
for x in range(1024):
    saturation = min(x // 8, 100) / 100
    hue = min(x % 8, 6) / 6
    red, green, blue = (round(c * 255) for c in colorsys.hsv_to_rgb(hue, saturation, 1))
    pixels.append(bytes((blue, green, red, 255)))
write_dds(root / "RV_RGBGroundLineHue.dds", 1024, 1, [b"".join(pixels)])

# Opacity samples red. The one-texel U dimension decouples fade from hue;
# each mip is spatially constant, with visibility decreasing through level 5.
levels = []
for mip in range(14):
    opacity = max(0, 255 - 51 * mip)
    levels.append(bytes((opacity, opacity, opacity, 255)) * max(1, 8192 >> mip))
write_dds(root / "RV_RGBGroundLineFade.dds", 1, 8192, levels)
