"""Rasterize individual sounder digits; Workbench compiles the BCR TIFFs."""

from pathlib import Path

from PIL import Image, ImageDraw


DATA = Path(__file__).resolve().parents[1] / "addon/Assets/Vehicles/Boats/Common/DepthSounder/Data"
SEGMENTS = ("abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg",
            "acdefg", "abc", "abcdefg", "abcdfg", "g")


def main():
    DATA.mkdir(parents=True, exist_ok=True)
    # Supersampled beveled bars, baked into one texture per complete glyph.
    bars = {
        "a": [(21, 12), (107, 12), (114, 19), (107, 26), (21, 26), (14, 19)],
        "g": [(21, 89), (107, 89), (114, 96), (107, 103), (21, 103), (14, 96)],
        "d": [(21, 166), (107, 166), (114, 173), (107, 180), (21, 180), (14, 173)],
        "f": [(12, 23), (19, 30), (19, 82), (12, 89), (5, 82), (5, 30)],
        "b": [(116, 23), (123, 30), (123, 82), (116, 89), (109, 82), (109, 30)],
        "e": [(12, 103), (19, 110), (19, 162), (12, 169), (5, 162), (5, 110)],
        "c": [(116, 103), (123, 110), (123, 162), (116, 169), (109, 162), (109, 110)],
    }
    for index, segments in enumerate(SEGMENTS):
        image = Image.new("RGB", (512, 768))
        draw = ImageDraw.Draw(image)
        for segment in segments:
            draw.polygon([(x * 4, y * 4) for x, y in bars[segment]],
                         fill=(238, 151, 86))
        image = image.resize((128, 256), Image.Resampling.LANCZOS).convert("RGBA")
        image.putalpha(200)
        name = str(index) if index < 10 else "Dash"
        image.save(DATA / f"CBM_DepthDigit{name}_BCR.tif", compression="tiff_lzw")


if __name__ == "__main__":
    main()
