"""Convert the Arma cabin-glass color map to an Enfusion glass BCR source."""

from __future__ import annotations

from pathlib import Path

from PIL import Image


PROJECT = Path(__file__).resolve().parents[1] / "addon"
SOURCE = Path(__file__).resolve().parent / "source-assets/Converted/Textures/fishboat_003_ca.png"
DESTINATION = PROJECT / "Assets/Vehicles/Boats/Montique/Data/Montique_Glass_BCR.tif"


def main() -> None:
    source = Image.open(SOURCE).convert("RGB")
    # A light neutral tint keeps the original salt-and-rain marks visible
    # without making the transparent shader look like an opaque dark decal.
    tint = Image.new("RGB", source.size, (155, 173, 177))
    color = Image.blend(source, tint, 0.42).convert("RGBA")
    color.putalpha(135)  # Enfusion BCR alpha is roughness, not transparency.
    DESTINATION.parent.mkdir(parents=True, exist_ok=True)
    color.save(DESTINATION, compression="tiff_lzw")
    print(f"Saved {DESTINATION} ({color.width}x{color.height}, RGBA)")


if __name__ == "__main__":
    main()
