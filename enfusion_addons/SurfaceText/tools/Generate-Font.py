"""Rebuild the shared DejaVu Sans Mono Bold atlas and its glyph index."""
from pathlib import Path
import hashlib
import re
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
from fontTools.ttLib import TTFont
from matplotlib.font_manager import FontProperties, findfont
from matplotlib.textpath import TextPath

ROOT = Path(__file__).resolve().parents[1] / "addon"
CELL, COLUMNS, SIZE = 128, 64, 96
HIGH_CELL, HIGH_COLUMNS, HIGH_VARIANTS = 512, 8, 2


def paint_masks(glyph, seed):
    rng = np.random.default_rng(seed)
    side = glyph.width

    def cloud(samples):
        noise = Image.fromarray(rng.integers(0, 256, (samples, samples), dtype=np.uint8))
        return np.asarray(noise.resize(glyph.size, Image.Resampling.BICUBIC), dtype=float) / 255

    def mask(values):
        return Image.fromarray(np.uint8(np.clip(values, 0, 1) * 255))

    # Broad coverage changes and small connected gaps, rather than white noise.
    dry = cloud(5)
    coverage = np.clip(0.45 + 0.60 * (0.65 * dry + 0.35 * cloud(max(8, side // 12))), 0, 1)
    pores = cloud(max(16, side // 2))
    coverage *= np.clip((pores - 0.05 - (1 - dry) * 0.12) * 5, 0, 1)
    coverage *= 0.94 + rng.random((side, side)) * 0.06
    ink = ImageChops.multiply(glyph, mask(coverage))

    return ink, spray_mask(glyph, seed)


def spray_mask(glyph, seed):
    # Resolve droplets at the same scale in both atlases. Standard stores their
    # filtered coverage instead of enlarging a few bright, low-resolution spots.
    fine = glyph.resize((HIGH_CELL, HIGH_CELL), Image.Resampling.BICUBIC)
    rng = np.random.default_rng(seed)
    outside = 1 - np.asarray(fine, dtype=float) / 255
    falloff = np.asarray(fine.filter(ImageFilter.GaussianBlur(6)), dtype=float) / 255
    noise = Image.fromarray(rng.integers(0, 256, (64, 64), dtype=np.uint8))
    clusters = 0.35 + 0.65 * np.asarray(noise.resize(fine.size, Image.Resampling.BICUBIC), dtype=float) / 255
    hits = rng.random(outside.shape) < falloff * outside * clusters * 1.8
    drops = Image.fromarray(np.uint8(hits * rng.uniform(20, 90, outside.shape)))
    dust = np.asarray(drops.filter(ImageFilter.GaussianBlur(0.25)), dtype=float) / 255
    fringe = (dust + falloff * clusters * 0.14) * outside
    overspray = Image.fromarray(np.uint8(np.clip(fringe, 0, 1) * 255))
    return overspray.resize(glyph.size, Image.Resampling.BOX)


def render_atlas(font_path, cells, cell, columns):
    ratio = cell / CELL
    font = ImageFont.truetype(str(font_path), round(SIZE * ratio))
    atlases = [Image.new("L", (cell * columns, cell * columns)) for _ in range(3)]
    advance = font.getlength("M")
    for index, (cp, variant) in enumerate(cells):
        glyph = Image.new("L", (cell, cell))
        ImageDraw.Draw(glyph).text(((cell - advance) / 2, 100 * ratio), chr(cp), font=font, fill=255, anchor="ls")
        ink, fringe = paint_masks(glyph, cp * 4 + variant)
        for atlas, mask in zip(atlases, (glyph, ink, fringe)):
            atlas.paste(mask.crop((1, 1, cell - 1, cell - 1)), (index % columns * cell + 1, index // columns * cell + 1))
    return atlases


def save_atlases(assets, stem, atlases):
    resources = []
    template = (assets / "ST_Font_A.edds.meta").read_text()
    for suffix, atlas in zip(("", "_Grain", "_Overspray"), atlases):
        name = f"{stem}{suffix}_A"
        atlas.convert("RGB").save(assets / (name + ".tif"), compression="tiff_lzw")
        meta_path = assets / (name + ".edds.meta")
        if meta_path.exists():
            resource = re.search(r'Name "([^"]+)"', meta_path.read_text()).group(1)
        else:
            virtual_path = f"Assets/{name}.edds"
            guid = hashlib.sha256(("SurfaceText/" + virtual_path).encode()).hexdigest()[:16].upper()
            resource = f"{{{guid}}}{virtual_path}"
            meta_path.write_text(re.sub(r'Name "[^"]+"', f'Name "{resource}"', template))
        resources.append(resource)
    return resources


def high_materials(page, textures):
    guids = []
    materials = ROOT / "Materials"
    for suffix, parent, texture in [
        ("", "ST_SurfaceText", textures[0]),
        ("_Grain", "ST_SurfaceText_Grain", textures[1]),
        ("_Fill", "ST_SurfaceText_Fill", textures[0]),
        ("_Overspray", "ST_SurfaceText_Overspray", textures[2]),
    ]:
        name = f"ST_SurfaceText_High_{page}{suffix}.emat"
        virtual_path = f"Materials/{name}"
        meta_path = materials / (name + ".meta")
        if meta_path.exists():
            resource = re.search(r'Name "([^"]+)"', meta_path.read_text()).group(1)
        else:
            guid = hashlib.sha256(("SurfaceText/" + virtual_path).encode()).hexdigest()[:16].upper()
            resource = f"{{{guid}}}{virtual_path}"
            template = (materials / "ST_SurfaceText.emat.meta").read_text()
            meta_path.write_text(re.sub(r'Name "[^"]+"', f'Name "{resource}"', template))
        parent_resource = re.search(r'Name "([^"]+)"', (materials / (parent + ".emat.meta")).read_text()).group(1)
        # Native mesh parameter bindings do not inherit the parent's Refs.
        refs = re.search(r" Refs \{.*?\n \}", (materials / (parent + ".emat")).read_text(), re.S).group(0)
        (materials / name).write_text(f'MatPBRDecal : "{parent_resource}" {{\n OpacityMap "{texture}"\n{refs}\n}}\n')
        guids.append(resource[1:17])
    return guids


def spray_geometry(font_path, codepoints):
    assets = ROOT / "Assets"
    settings = ["ST_SurfaceSprayData {", " m_aGlyphs {"]
    prop = FontProperties(fname=str(font_path))
    for cp in codepoints:
        contours = [] if cp == 32 else TextPath((0, 0), chr(cp), size=SIZE * 8, prop=prop).to_polygons()
        settings += ["  ST_SurfaceSprayGlyph {", f"   m_iCodepoint {cp}", "   m_aContours {"]
        for contour in contours:
            if len(contour) < 4:
                continue
            settings += ["    ST_SurfaceSprayContour {", "     m_aPoints {"]
            settings.extend(f"      {x / 8:.4f} {y / 8:.4f} 0" for x, y in contour[:-1])
            settings += ["     }", "    }"]
        settings += ["   }", "  }"]
    settings += [" }", "}"]
    (assets / "ST_SprayOutlines.conf").write_text("\n".join(settings) + "\n")

    # A 12 cm repeat along the edge, with a 2 cm feather across it.
    rng = np.random.default_rng(18273)
    width, height = 1024, 128
    y = (np.arange(height) + 0.5 - height / 2) / (height / 2)
    density = np.exp(-5 * np.abs(y))[:, None]
    patches = Image.fromarray(rng.integers(100, 256, (8, 48), dtype=np.uint8))
    coverage = np.asarray(patches.resize((width, height), Image.Resampling.BICUBIC)) / 255
    hits = rng.random((height, width)) < density * coverage * 0.32
    drops = hits * rng.uniform(35, 180, (height, width))
    dust = Image.fromarray(np.uint8(drops)).filter(ImageFilter.GaussianBlur(0.45))
    mask = np.clip(np.asarray(dust, dtype=float) + density * coverage * 8, 0, 255)
    mask[:2] = mask[-2:] = 0
    Image.fromarray(np.uint8(mask)).convert("RGB").save(assets / "ST_SprayEdge_A.tif", compression="tiff_lzw")


def main():
    path = Path(findfont(FontProperties(family="DejaVu Sans Mono", weight="bold")))
    font = ImageFont.truetype(str(path), SIZE)
    codepoints = sorted(cp for cp in TTFont(path).getBestCmap() if cp >= 32)
    variants = [cp for cp in codepoints if 32 <= cp <= 126 or 0x410 <= cp <= 0x44F or 0x2190 <= cp <= 0x2199]
    cells = [(cp, 0) for cp in codepoints] + [(cp, variant) for variant in range(1, 4) for cp in variants]
    if len(cells) > COLUMNS * COLUMNS:
        raise ValueError("Font does not fit in the atlas")
    advance = font.getlength("M")
    ascent, descent = font.getmetrics()
    assets = ROOT / "Assets"
    assets.mkdir(exist_ok=True)
    save_atlases(assets, "ST_Font", render_atlas(path, cells, CELL, COLUMNS))
    print("Generated Standard atlases", flush=True)
    high_codepoints = sorted(set(variants) | set(range(0x2580, 0x25A2)))
    high_codepoints = [cp for cp in high_codepoints if cp in codepoints]
    spray_geometry(path, high_codepoints)
    per_page = HIGH_COLUMNS * HIGH_COLUMNS // HIGH_VARIANTS
    page_count = (len(high_codepoints) + per_page - 1) // per_page
    high_guids = []
    for page, start in enumerate(range(0, len(high_codepoints), per_page)):
        high_cells = [(cp, variant) for cp in high_codepoints[start:start + per_page] for variant in range(HIGH_VARIANTS)]
        textures = save_atlases(assets, f"ST_Font_High_{page}", render_atlas(path, high_cells, HIGH_CELL, HIGH_COLUMNS))
        high_guids.extend(high_materials(page, textures))
        print(f"Generated High page {page + 1}", flush=True)
    settings = ["ST_SurfaceFont {", f" m_fAdvance {advance}", f" m_fLineHeight {ascent + descent}", f" m_fAscent {ascent}", " m_aCodepoints {"]
    for start in range(0, len(codepoints), 24):
        settings.append("  " + " ".join(str(cp) for cp in codepoints[start:start + 24]))
    settings += [" }", f" m_iSprayVariantStart {len(codepoints)}", " m_aSprayCodepoints {"]
    for start in range(0, len(variants), 24):
        settings.append("  " + " ".join(str(cp) for cp in variants[start:start + 24]))
    settings += [" }", " m_aHighCodepoints {"]
    for start in range(0, len(high_codepoints), 24):
        settings.append("  " + " ".join(str(cp) for cp in high_codepoints[start:start + 24]))
    settings += [" }", " m_aHighMaterialGUIDs {"]
    for start in range(0, len(high_guids), 4):
        settings.append("  " + " ".join(f'"{guid}"' for guid in high_guids[start:start + 4]))
    settings += [" }", "}"]
    license_text = (path.parent / "LICENSE_DEJAVU").read_text(encoding="utf-8")
    # Workbench keeps the font config in the add-on pack and drops loose text files.
    license_header = "\n".join(f"// {line}".rstrip() for line in license_text.splitlines())
    (assets / "ST_Font.conf").write_text(license_header + "\n\n" + "\n".join(settings) + "\n", encoding="utf-8")
    (assets / "LICENSE_DEJAVU.txt").write_text(license_text, encoding="utf-8")
    print(f"Generated {len(codepoints)} Standard glyphs and {len(high_codepoints)} High glyphs in {page_count} pages")


if __name__ == "__main__":
    main()
