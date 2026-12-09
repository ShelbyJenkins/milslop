"""Generate the shared walnut and aged graphite helm finishes for Workbench."""

from pathlib import Path

import numpy as np
from PIL import Image


DATA = Path(__file__).resolve().parents[1] / "addon/Assets/Vehicles/Boats/Montique/Data"
SIZE = 1024


def noise(rng, width, height):
    image = Image.fromarray(rng.integers(0, 256, (height, width), dtype=np.uint8))
    return np.asarray(image.resize((SIZE, SIZE), Image.Resampling.BICUBIC),
                      dtype=np.float32) / 255 - 0.5


def save(name, color, roughness, height, metalness):
    rgba = np.dstack((color, roughness))
    Image.fromarray(np.uint8(np.clip(rgba, 0, 1) * 255)).save(
        DATA / f"Montique_{name}_BCR.tif", compression="tiff_lzw")
    # NMO stores tangent normal X/Y, metalness and ambient visibility.
    dy, dx = np.gradient(height)
    normal = np.dstack((-dx * SIZE, dy * SIZE, np.ones_like(height)))
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    nmo = np.dstack((normal[:, :, :2] * 0.5 + 0.5,
                    np.full_like(height, metalness), np.ones_like(height)))
    Image.fromarray(np.uint8(np.clip(nmo, 0, 1) * 255)).save(
        DATA / f"Montique_{name}_NMO.tif", compression="tiff_lzw")


def main():
    DATA.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(1989)
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE
    broad = noise(rng, 12, 8)
    fibers = noise(rng, 512, 8)
    pores = noise(rng, 1024, 64)
    flow = x * 37 + 0.7 * np.sin(y * 9 + x * 4) + broad * 1.2
    rings = np.sin(flow * 2 * np.pi)
    grain = broad * 0.12 + fibers * 0.11 + pores * 0.025 + rings * 0.018
    color = np.array([0.30, 0.175, 0.085]) + grain[:, :, None] * [1, 0.75, 0.45]
    roughness = np.clip(0.43 + fibers * 0.12 + broad * 0.07, 0.3, 0.6)
    save("DashWood", color, roughness, fibers * 0.00015 + rings * 0.00004, 0)

    mottling = noise(rng, 32, 32)
    scratches = noise(rng, 1024, 4)
    fine = noise(rng, 1024, 1024)
    wear = np.clip((scratches - 0.22) * 3, 0, 0.5)
    color = (np.array([0.105, 0.12, 0.125])
             + mottling[:, :, None] * 0.045
             + wear[:, :, None] * 0.10 + fine[:, :, None] * 0.012)
    roughness = np.clip(0.64 + mottling * 0.25 - wear * 0.35, 0.4, 0.8)
    save("HelmMetal", color, roughness, fine * 0.000015 - wear * 0.00003, 0.55)


if __name__ == "__main__":
    main()
