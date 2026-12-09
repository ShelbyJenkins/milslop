"""Generate Montique's marine cabin finishes from code, the licensed Arma dial atlas
and the chart print.

Workbench imports the TIFF sources as BCR textures; the TIFF files are
reproducible and Git-ignored.
"""

from __future__ import annotations

from pathlib import Path
import random

from PIL import Image, ImageDraw


PROJECT = Path(__file__).resolve().parents[1] / "addon"
DATA = PROJECT / "Assets/Vehicles/Boats/Montique/Data"
ARMA_DIALS = Path(__file__).resolve().parent / "source-assets/Converted/Textures/fishboat_clock_ca.png"
CHART = Path(__file__).resolve().parent / "source-assets/Converted/Textures/Montique_ChartPrint.png"
SIZE = 512


def save_bcr(name: str, image: Image.Image, roughness: int) -> None:
    DATA.mkdir(parents=True, exist_ok=True)
    rgb = image.convert("RGB")
    rgba = rgb.convert("RGBA")
    rgba.putalpha(roughness)
    rgba.save(DATA / f"{name}_BCR.tif", compression="tiff_lzw")
    print(f"Generated {name}: {rgb.width}x{rgb.height}")


def floor() -> Image.Image:
    """Dark gray-green studded rubber mat, with straight cut-tile seams."""
    rng = random.Random(1989)
    image = Image.new("RGB", (SIZE, SIZE))
    pixels = image.load()
    for y in range(SIZE):
        for x in range(SIZE):
            grain = rng.randrange(-6, 7)
            scuff = -8 if (x * 3 + y * 5) % 137 < 4 else 0
            pixels[x, y] = (69 + grain + scuff, 76 + grain + scuff,
                            71 + grain + scuff)
    draw = ImageDraw.Draw(image)
    for edge in (0, 255, 256, 511):
        draw.line((edge, 0, edge, 511), fill=(31, 38, 35), width=2)
        draw.line((0, edge, 511, edge), fill=(31, 38, 35), width=2)
    for y in range(10, SIZE, 20):
        for x in range(10, SIZE, 20):
            offset = 10 if (y // 20) % 2 else 0
            sx = (x + offset) % SIZE
            draw.ellipse((sx - 3, y - 3, sx + 3, y + 3), fill=(92, 100, 94))
            draw.point((sx - 2, y - 2), fill=(112, 120, 111))
    return image


def ceiling() -> Image.Image:
    """Aged ivory painted marine paneling with narrow batten seams."""
    rng = random.Random(714)
    image = Image.new("RGB", (SIZE, SIZE))
    pixels = image.load()
    streaks = [rng.randrange(-4, 5) for _ in range(SIZE)]
    for y in range(SIZE):
        for x in range(SIZE):
            grain = streaks[x] + rng.randrange(-2, 3)
            pixels[x, y] = (204 + grain, 201 + grain, 183 + grain)
    draw = ImageDraw.Draw(image)
    for edge in (0, 128, 256, 384, 511):
        draw.line((edge, 0, edge, 511), fill=(146, 143, 128), width=3)
        draw.line((edge + 3, 0, edge + 3, 511), fill=(225, 220, 199), width=2)
    for y in (32, 256, 480):
        for x in (8, 120, 136, 248, 264, 376, 392, 504):
            draw.ellipse((x - 2, y - 2, x + 2, y + 2), fill=(115, 117, 108))
    return image


def main() -> None:
    from generate_helm_textures import main as generate_helm_textures

    generate_helm_textures()
    save_bcr("Montique_CabinFloor", floor(), 224)
    save_bcr("Montique_CabinCeiling", ceiling(), 208)
    save_bcr("Montique_GaugeFace", Image.open(ARMA_DIALS), 158)
    save_bcr("Montique_ChartPrint",
             Image.open(CHART).resize((1024, 2048), Image.Resampling.LANCZOS), 214)


if __name__ == "__main__":
    main()
