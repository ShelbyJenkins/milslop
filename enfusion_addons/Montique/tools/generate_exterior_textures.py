"""Generate Montique's exterior BCR and NMO texture sources from the canonical model.

Run headless in Blender 5.2 with factory startup. It reads the packed images of
the canonical model, so the game finishes match its Blender materials, and
writes Git-ignored TIFF sources for Workbench into the game material folder.
"""

from __future__ import annotations

from pathlib import Path

import bpy
import numpy as np


PROJECT = Path(__file__).resolve().parents[1] / "addon"
SOURCE = Path(__file__).resolve().parent / "source-assets/Converted/Montique-cabin-remodel.blend"
DATA = PROJECT / "Assets/Vehicles/Boats/Montique/Data"
IMAGES = (
    "fishboat_001_co.png",
    "fishboat_002_co.png",
    "Montique_ExteriorDeckGrayBrownColor.png",
    "Montique_ExteriorDeckHeight.png",
    "MTQ_AftWorkDeck_Color",
    "MTQ_AftWorkDeck_Roughness",
    "MTQ_AftWorkDeck_Height",
    "Montique_ExtinguisherPaintLook.png",
    "Montique_ExtinguisherRoughness.png",
)
AFT_DECK_SIZE = (2048, 1024)


def load_images() -> dict[str, np.ndarray]:
    with bpy.data.libraries.load(str(SOURCE), link=False) as (source, target):
        missing = set(IMAGES) - set(source.images)
        if missing:
            raise RuntimeError(f"Canonical model lacks images: {sorted(missing)}")
        target.images = list(IMAGES)
    pixels = {}
    for image in target.images:
        if image.name.startswith("MTQ_AftWorkDeck_"):
            image.scale(*AFT_DECK_SIZE)
        width, height = image.size
        pixels[image.name] = np.array(image.pixels[:], dtype=np.float32).reshape(height, width, 4)
    return pixels


def save_tiff(name: str, rgba: np.ndarray, colorspace: str) -> None:
    height, width = rgba.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=True)
    image.colorspace_settings.name = colorspace
    image.pixels[:] = np.clip(rgba, 0.0, 1.0).ravel()
    image.filepath_raw = str(DATA / f"{name}.tif")
    image.file_format = "TIFF"
    image.save()
    print(f"Generated {name}: {width}x{height}")


def bcr(color: np.ndarray, roughness: np.ndarray | float) -> np.ndarray:
    rough = np.broadcast_to(roughness, color.shape[:2])
    return np.dstack((color[:, :, :3], rough))


def noise(shape: tuple[int, int], sigma: float, seed: int, octaves: int = 1,
          gain: float = 0.5) -> np.ndarray:
    """Tileable fractal noise with zero mean and unit deviation; sigma in texels."""
    rng = np.random.default_rng(seed)
    fy = np.fft.fftfreq(shape[0])[:, None]
    fx = np.fft.fftfreq(shape[1])[None, :]
    total = np.zeros(shape)
    for octave in range(octaves):
        s = sigma / 2 ** octave
        spectrum = np.fft.fft2(rng.standard_normal(shape))
        layer = np.fft.ifft2(spectrum * np.exp(-2 * (np.pi * s) ** 2 * (fx ** 2 + fy ** 2))).real
        total += gain ** octave * layer / layer.std()
    return (total - total.mean()) / total.std()


def nmo(height_m: np.ndarray, texel_m: tuple[float, float]) -> np.ndarray:
    """Enfusion NMO from a height field in metres: DirectX normal, no metal, no occlusion.

    Blender pixel rows run up the image, so the row axis is +V.
    """
    dh_du = (np.roll(height_m, -1, axis=1) - np.roll(height_m, 1, axis=1)) / (2 * texel_m[0])
    dh_dv = (np.roll(height_m, -1, axis=0) - np.roll(height_m, 1, axis=0)) / (2 * texel_m[1])
    normal = np.dstack((-dh_du, -dh_dv, np.ones_like(height_m)))
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    return np.dstack((0.5 + 0.5 * normal[:, :, 0], 0.5 - 0.5 * normal[:, :, 1],
                      np.zeros_like(height_m), np.ones_like(height_m)))


def main() -> None:
    DATA.mkdir(parents=True, exist_ok=True)
    images = load_images()
    paint01 = images["fishboat_001_co.png"]
    paint02 = images["fishboat_002_co.png"]

    save_tiff("Montique_Paint01_BCR", bcr(paint01, 0.75), "sRGB")
    save_tiff("Montique_Paint02_BCR", bcr(paint02, 0.75), "sRGB")

    # Forward and side decks: the gray-brown deck atlas and its plank relief,
    # whose Blender bump is 0.015 m at strength 0.5. The atlas holds about
    # 147 texels per metre there.
    deck_height = images["Montique_ExteriorDeckHeight.png"][:, :, 0]
    save_tiff("Montique_DeckWood_BCR",
              bcr(images["Montique_ExteriorDeckGrayBrownColor.png"], 0.78), "sRGB")
    save_tiff("Montique_DeckWood_NMO", nmo(deck_height * 0.015 * 0.5, (0.0068, 0.0068)),
              "Non-Color")

    # Aft work deck: its own UV map, with the 0.006 m strength-0.25 plank
    # relief and a fine non-skid grit, about 2.1 x 2.9 mm per texel.
    aft_height = images["MTQ_AftWorkDeck_Height"][:, :, 0] * 0.006 * 0.25
    grit = noise(aft_height.shape, 0.6, 1989) * 0.00012
    save_tiff("Montique_AftDeck_BCR", bcr(images["MTQ_AftWorkDeck_Color"],
                                          images["MTQ_AftWorkDeck_Roughness"][:, :, 0]), "sRGB")
    save_tiff("Montique_AftDeck_NMO", nmo(aft_height + grit, (0.0021, 0.0029)), "Non-Color")

    # Wheelhouse walls and roof: the Paint02 colors under a satin coat, with
    # the Blender finish's mottled 0.48-0.64 roughness at about 8 cm and its
    # fine paint grain, about 6.4 mm per texel.
    mottle = np.clip(0.5 + 0.12 * noise(paint02.shape[:2], 6.0, 714, octaves=3, gain=0.52), 0, 1)
    save_tiff("Montique_CabinPaint_BCR", bcr(paint02, 0.48 + 0.16 * mottle), "sRGB")
    grain = noise(paint02.shape[:2], 0.7, 185, octaves=2, gain=0.4) * 0.00012
    save_tiff("Montique_CabinPaint_NMO", nmo(grain, (0.0064, 0.0064)), "Non-Color")

    save_tiff("Montique_Extinguisher_BCR",
              bcr(images["Montique_ExtinguisherPaintLook.png"],
                  images["Montique_ExtinguisherRoughness.png"][:, :, 0]), "sRGB")


if __name__ == "__main__":
    main()
