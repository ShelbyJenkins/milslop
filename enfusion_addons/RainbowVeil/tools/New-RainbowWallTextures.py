"""Write the rainbow wall textures used by RV_BoundaryCurtainRainbow.emat.

Each .edds is written as Workbench stores an uncompressed texture: a DDS header
tagged ENF1 and one COPY level. No Workbench import is needed; the committed
.meta files keep the GUIDs.
"""

import colorsys
from pathlib import Path
import struct

# V picks saturation: white at 0, full colour at 0.5, mirrored back to white
# at 1 so wrapping never mixes the two ends. No mips: averaging rows would
# change the saturation with distance.
ROWS = 32


def saturation(row):
    distance = min(row + 0.5, ROWS - row - 0.5) / ROWS
    return min(max((distance - 0.5 / ROWS) / (0.5 - 1 / ROWS), 0), 1)


def write_edds(path, hues):
    width = len(hues)
    pixels = bytearray()
    for row in range(ROWS):
        for hue in hues:
            red, green, blue = (round(c * 255) for c in colorsys.hsv_to_rgb(hue, saturation(row), 1))
            pixels += bytes((blue, green, red, 255))
    header = [
        124, 0x2100F, ROWS, width, width * 4, 0, 1, 0, 0x31464E45, *([0] * 9),
        32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000, 0x1000, 0, 0, 0, 0,
    ]
    path.write_bytes(b"DDS " + struct.pack("<31I", *header) + b"COPY" + struct.pack("<I", len(pixels)) + pixels)


root = Path(__file__).resolve().parents[1] / "addon" / "Assets" / "Textures"
write_edds(root / "RV_RainbowWallSmooth.edds", [(x + 0.5) / 256 for x in range(256)])
write_edds(root / "RV_RainbowWallBands.edds", [int((x + 0.5) * 12 / 1024) / 12 for x in range(1024)])
