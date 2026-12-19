"""Panel textures for the mech, drawn in 256-unit design space at K x (1024 px), from Poly Haven CC0 grain + painted detail.
The model mod gets 128 x 128 palette copies; the texture pack gets these full-colour pictures."""
import random, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageFont, ImageOps, ImageChops

H = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parent   # the work folder, holding ph\
OUT = H / "tex"; OUT.mkdir(exist_ok=True)
N = 256
K = 4
R = N * K
class SD:
    """ImageDraw in design units: every coordinate and width times K."""
    def __init__(s, img): s.d = ImageDraw.Draw(img)
    def _c(s, xy): return [v * K for v in xy] if not isinstance(xy[0], (tuple, list)) else [(a * K, b * K) for a, b in xy]
    def rectangle(s, xy, width=1, **kw): s.d.rectangle(s._c(xy), width=width * K, **kw)
    def ellipse(s, xy, **kw): s.d.ellipse(s._c(xy), **kw)
    def line(s, xy, width=1, **kw): s.d.line(s._c(xy), width=width * K, **kw)
    def polygon(s, xy, **kw): s.d.polygon(s._c(xy), **kw)
    def text(s, xy, txt, stroke_width=0, **kw): s.d.text((xy[0] * K, xy[1] * K), txt, stroke_width=stroke_width * K, **kw)
blue = Image.open(H / "ph/blue_metal_plate.jpg").convert("RGB")
diamond = Image.open(H / "ph/metal_plate.jpg").convert("RGB")

def grain(src, box, tint, sat, bright, contrast=1.1):
    g = src.crop(box).resize((R, R), Image.LANCZOS)
    g = ImageEnhance.Color(g).enhance(sat)
    g = ImageEnhance.Brightness(g).enhance(bright)
    g = ImageEnhance.Contrast(g).enhance(contrast)
    t = Image.new("RGB", (R, R), tint)
    return ImageChops.multiply(g, t) if sum(tint) < 700 else g

def panel(img, seam=(18, 20, 24), light=(200, 205, 210), rivets=True, inset=7, wear=True, seed=1):
    rnd = random.Random(seed)
    d = SD(img)
    # recessed seam: dark line + highlight just inside
    d.rectangle([1, 1, N - 2, N - 2], outline=seam, width=3)
    d.rectangle([5, 5, N - 6, N - 6], outline=tuple(min(255, c) for c in light), width=1)
    # an inner sub-panel line
    y = rnd.randint(150, 190)
    d.line([(inset, y), (N - inset, y)], fill=seam, width=2)
    d.line([(inset, y + 2), (N - inset, y + 2)], fill=light, width=1)
    if rivets:
        for x in list(range(16, N - 8, 30)):
            for yy in (12, N - 13, y - 7):
                d.ellipse([x - 3, yy - 3, x + 3, yy + 3], fill=seam)
                d.ellipse([x - 2, yy - 3, x + 1, yy], fill=light)
    if wear:      # chipped paint along the edges and scratches
        for _ in range(55):
            side = rnd.choice("tblr"); p = rnd.randint(0, N)
            q = rnd.randint(3, 9)
            xy = {"t": (p, q), "b": (p, N - q), "l": (q, p), "r": (N - q, p)}[side]
            r = rnd.randint(1, 2)
            d.ellipse([xy[0] - r, xy[1] - r, xy[0] + r, xy[1] + r], fill=(140, 138, 132))
        for _ in range(18):
            x0, y0 = rnd.randint(20, N - 20), rnd.randint(20, N - 20)
            d.line([(x0, y0), (x0 + rnd.randint(-40, 40), y0 + rnd.randint(-8, 8))], fill=(150, 150, 145), width=1)
    fine = ImageDraw.Draw(img)
    for _ in range(110 if wear else 40):
        x0, y0 = rnd.randint(0, R), rnd.randint(0, R)
        fine.line([(x0, y0), (x0 + rnd.randint(-60, 60), y0 + rnd.randint(-10, 10))], fill=tuple(min(255, c + 30) for c in light) if wear else (70, 72, 76), width=1)
    return img

def grime(img, amount=0.25, seed=3):
    rnd = random.Random(seed)
    m = Image.new("L", (R, R), 0); d = SD(m)
    for _ in range(40):
        x, y, r = rnd.randint(0, N), rnd.randint(N // 2, N), rnd.randint(10, 50)
        d.ellipse([x - r, y - r, x + r, y + r], fill=rnd.randint(40, 120))
    m = m.filter(ImageFilter.GaussianBlur(14 * K))
    dark = ImageEnhance.Brightness(img).enhance(0.55)
    return Image.composite(dark, img, m.point(lambda v: int(v * amount * 3)))

# steel blue-grey armour
armor = grain(blue, (0, 0, 760, 760), (255, 255, 255), 0.45, 1.75, 1.15)
armor = ImageChops.multiply(armor, Image.new("RGB", (R, R), (205, 222, 240)))
armor = grime(panel(armor, seed=1)); armor.save(OUT / "mk_armor.png")
# light ceramic plates
plate = grain(blue, (260, 200, 1020, 960), (255, 255, 255), 0.05, 2.9, 0.9)
plate = ImageChops.multiply(plate, Image.new("RGB", (R, R), (236, 236, 232)))
plate = grime(panel(plate, seam=(60, 62, 66), light=(255, 255, 255), seed=2), 0.15); plate.save(OUT / "mk_plate.png")
# dark gunmetal frame
dark = grain(blue, (100, 300, 860, 1020), (255, 255, 255), 0.15, 0.9, 1.25)
dark = panel(dark, seam=(5, 5, 7), light=(90, 95, 100), rivets=False, seed=4, wear=False); dark.save(OUT / "mk_dark.png")
# hazard stripes, worn
haz = Image.new("RGB", (R, R), (255, 110, 0)); d = SD(haz)
for k in range(-N, 2 * N, 64):
    d.polygon([(k, 0), (k + 32, 0), (k + 32 - N, N), (k - N, N)], fill=(18, 18, 20))
w = ImageOps.grayscale(grain(blue, (0, 0, 1024, 1024), (255, 255, 255), 1, 1.6))
haz = ImageChops.multiply(haz, Image.merge("RGB", [w.point(lambda v: min(255, v + 90))] * 3))
haz = panel(haz, seam=(10, 10, 10), light=(255, 170, 80), rivets=False, seed=5); haz.save(OUT / "mk_hazard.png")
# diamond plate (foot tops)
dia = ImageEnhance.Color(diamond.resize((R, R), Image.LANCZOS)).enhance(0.1)
dia = ImageEnhance.Brightness(dia).enhance(1.3); dia.save(OUT / "mk_diamond.png")
# unit number decal on armour
dec = armor.copy(); d = SD(dec)
try: f = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 120 * K); fs = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 24 * K)
except OSError: f = fs = ImageFont.load_default()
d.text((N // 2, N // 2 - 14), "07", font=f, fill=(245, 245, 240), anchor="mm", stroke_width=4, stroke_fill=(20, 22, 26))
d.rectangle([40, 190, 216, 226], fill=(255, 110, 0)); d.text((N // 2, 208), "GN-HAWC MK II", font=fs, fill=(15, 15, 15), anchor="mm")
dec.save(OUT / "mk_decal.png")
# vent grille
ven = Image.new("RGB", (R, R), (22, 23, 26)); d = SD(ven)
for y in range(14, N - 10, 16):
    d.rectangle([12, y, N - 12, y + 7], fill=(6, 6, 8)); d.line([(12, y + 8), (N - 12, y + 8)], fill=(110, 115, 120))
panel(ven, seam=(0, 0, 0), light=(80, 85, 90), rivets=True, wear=False, seed=6); ven.save(OUT / "mk_vent.png")
# all seven on one sheet to look at
sheet = Image.new("RGB", (N * 4, N * 2), (0, 0, 0))  # previews at 256
for i, n in enumerate(["mk_armor", "mk_plate", "mk_dark", "mk_hazard", "mk_diamond", "mk_decal", "mk_vent"]):
    sheet.paste(Image.open(OUT / f"{n}.png").resize((N, N)), ((i % 4) * N, (i // 4) * N))
sheet.save(H / "tex_sheet.png"); print("ok")
