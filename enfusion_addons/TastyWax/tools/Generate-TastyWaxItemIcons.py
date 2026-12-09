"""Render the four chromatic item silhouettes used by inventory and Game Master."""
from pathlib import Path
from colorsys import hsv_to_rgb
from PIL import Image, ImageDraw

SOURCES = Path(__file__).resolve().parent / 'source/ItemIcons'
TEXTURES = Path(__file__).resolve().parents[1] / 'addon/UI/Textures/Items'
SCALE = 3

def render(key, body, caps, lines, rings=()):
    image = Image.new('RGBA', (400 * SCALE, 300 * SCALE))
    draw = ImageDraw.Draw(image)
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="400" height="300" viewBox="0 0 400 300">']
    def rect(box, fill, radius=0, outline=None, width=2):
        coords = tuple(v * SCALE for v in box)
        draw.rounded_rectangle(coords, radius * SCALE, fill, outline, width * SCALE)
        x,y,r,b = box
        svg.append(f'<rect x="{x}" y="{y}" width="{r-x}" height="{b-y}" rx="{radius}" fill="{fill}" stroke="{outline or "none"}" stroke-width="{width}"/>')
    rect(body, '#26313a', 12, '#e7ecf1', 3)
    x,y,r,b = body
    # A spectrum band denotes selectable color without claiming a fixed payload color.
    for offset in range(int(b-y-20)):
        color = '#' + ''.join(f'{round(c*255):02x}' for c in hsv_to_rgb(offset / (b-y-20) * .82, .78, .95))
        rect((x+7,y+10+offset,r-7,y+11+offset), color)
    for box in caps:
        rect(box, '#36434f', 4, '#e7ecf1', 2)
    for points in lines:
        draw.line([(a*SCALE,b*SCALE) for a,b in points], '#e7ecf1', 3*SCALE, joint='curve')
        svg.append('<polyline points="'+' '.join(f'{a},{b}' for a,b in points)+'" fill="none" stroke="#e7ecf1" stroke-width="3" stroke-linejoin="round"/>')
    for box in rings:
        draw.ellipse(tuple(v*SCALE for v in box), outline='#e7ecf1', width=3*SCALE)
        x,y,r,b=box
        svg.append(f'<ellipse cx="{(x+r)/2}" cy="{(y+b)/2}" rx="{(r-x)/2}" ry="{(b-y)/2}" fill="none" stroke="#e7ecf1" stroke-width="3"/>')
    svg.append('</svg>')
    SOURCES.mkdir(parents=True, exist_ok=True)
    (SOURCES/f'TW_Chromatic_{key}.svg').write_text('\n'.join(svg)+'\n', encoding='utf-8')
    image.resize((400,300), Image.Resampling.LANCZOS).save(TEXTURES/f'TW_Chromatic_{key}.tga')

render('M18', (147,95,243,242), [(148,90,242,106),(151,230,239,242),(171,66,217,89)], [[(193,69),(239,79),(258,201)]], [(128,60,168,101)])
render('RDG2', (160,68,234,241), [(159,64,235,83),(159,224,235,242)], [[(182,68),(182,42),(218,42),(218,68)],[(182,239),(182,265),(218,265),(218,239)]])
render('M127A1', (171,48,229,249), [(168,42,232,69),(168,226,232,252)], [[(184,89),(216,89)],[(184,95),(216,95)]])
render('RSP30', (166,83,234,235), [(161,65,239,94),(163,220,237,237)], [[(230,79),(257,80),(260,115),(248,120)]])
print('Generated four 400x300 chromatic item icons and editable SVG sources.')
