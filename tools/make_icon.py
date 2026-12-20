# Icone de Spindeck (application autonome) : vinyle a etiquette cyan sur fond sombre, bras de lecture fourni (assets/arm.png)
import math, sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops

S = 1024; K = 4; W = S * K                      # dessin 4x puis reduction (bords lisses)
img = Image.new("RGBA", (W, W), (0, 0, 0, 0))

# fond : carre arrondi, degrade sombre, lumiere en haut a gauche
bg = Image.new("RGBA", (W, W))
px = bg.load()
for y in range(0, W, K):
    for x in range(0, W, K):
        t = (x + y) / (2 * W)
        c = (int(30 - 16 * t), int(34 - 17 * t), int(42 - 20 * t), 255)
        for dy in range(K):
            for dx in range(K):
                px[x + dx, y + dy] = c
mask = Image.new("L", (W, W), 0)
m = 0.06 * W
ImageDraw.Draw(mask).rounded_rectangle((m, m, W - m, W - m), radius=0.20 * W, fill=255)
img.paste(bg, (0, 0), mask)
d = ImageDraw.Draw(img)
d.rounded_rectangle((m, m, W - m, W - m), radius=0.20 * W, outline=(70, 78, 92, 255), width=int(0.006 * W))

# disque : ombre portee vers le bas a droite
cx, cy, R = 0.45 * W, 0.53 * W, 0.335 * W
sh = Image.new("L", (W, W), 0)
ImageDraw.Draw(sh).ellipse((cx - R + 0.03 * W, cy - R + 0.04 * W, cx + R + 0.03 * W, cy + R + 0.04 * W), fill=170)
sh = sh.filter(ImageFilter.GaussianBlur(0.03 * W))
img = Image.composite(Image.new("RGBA", (W, W), (0, 0, 0, 255)), img, ImageChops.multiply(sh, mask))
d = ImageDraw.Draw(img)

# plateau argente puis vinyle et sillons
d.ellipse((cx - R, cy - R, cx + R, cy + R), fill=(150, 156, 166, 255))
r1 = R * 0.965
d.ellipse((cx - r1, cy - r1, cx + r1, cy + r1), fill=(16, 17, 20, 255))
for i in range(46):
    rr = r1 * (0.42 + 0.56 * i / 45)
    g = 30 + (i % 3) * 6
    d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), outline=(g, g, g + 4, 255), width=max(1, int(0.0016 * W)))

# reflet irise du vinyle (deux secteurs opposes)
refl = Image.new("RGBA", (W, W), (0, 0, 0, 0))
rd = ImageDraw.Draw(refl)
cols = [(255, 80, 120), (255, 200, 60), (80, 230, 140), (60, 170, 255), (190, 90, 255)]
for k, a0 in enumerate((-150, 30)):
    for j, c in enumerate(cols):
        rr0 = r1 * (0.48 + 0.10 * j); rr1 = rr0 + r1 * 0.10
        rd.pieslice((cx - rr1, cy - rr1, cx + rr1, cy + rr1), a0, a0 + 34, fill=c + (70,))
        rd.ellipse((cx - rr0, cy - rr0, cx + rr0, cy + rr0), fill=(0, 0, 0, 0))
refl = refl.filter(ImageFilter.GaussianBlur(0.012 * W))
disc = Image.new("L", (W, W), 0)
ImageDraw.Draw(disc).ellipse((cx - r1, cy - r1, cx + r1, cy + r1), fill=255)
img.alpha_composite(Image.composite(refl, Image.new("RGBA", (W, W), (0, 0, 0, 0)), disc))
d = ImageDraw.Draw(img)

# etiquette cyan + axe
rl = R * 0.36
d.ellipse((cx - rl, cy - rl, cx + rl, cy + rl), fill=(54, 197, 240, 255))
rl2 = rl * 0.86
d.ellipse((cx - rl2, cy - rl2, cx + rl2, cy + rl2), outline=(30, 140, 180, 255), width=int(0.004 * W))
ra = R * 0.045
d.ellipse((cx - ra, cy - ra, cx + ra, cy + ra), fill=(220, 224, 230, 255), outline=(120, 126, 136, 255), width=int(0.003 * W))

# point stroboscopique rouge (lampe) en bas a gauche
lx, ly = cx - R * 0.80, cy + R * 0.66
glow = Image.new("RGBA", (W, W), (0, 0, 0, 0))
ImageDraw.Draw(glow).ellipse((lx - 0.06 * W, ly - 0.06 * W, lx + 0.06 * W, ly + 0.06 * W), fill=(255, 40, 40, 150))
img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(0.03 * W)))

img = img.resize((S, S), Image.LANCZOS)

# bras fourni : reduit (jamais agrandi), tourne autour du cardan, pointe posee sur le disque
arm = Image.open(sys.argv[1]).convert("RGBA")
ash = Image.open(sys.argv[2]).convert("RGBA")
pv, tip = (232.0, 298.0), (8.0, 957.0)
L = math.hypot(tip[0] - pv[0], tip[1] - pv[1])
cxs, cys, Rs = cx / K, cy / K, R / K
P = (cxs + Rs * 1.06, cys - Rs * 0.78)                 # pivot en haut a droite du disque
target = (cxs + Rs * 0.62, cys + Rs * 0.50)             # pointe sur les sillons
k = math.hypot(target[0] - P[0], target[1] - P[1]) / L
k = min(k, 1.0)
ang_img = math.degrees(math.atan2(tip[1] - pv[1], tip[0] - pv[0]))
ang_tgt = math.degrees(math.atan2(target[1] - P[1], target[0] - P[0]))
rot = ang_img - ang_tgt                                  # PIL tourne dans le sens inverse des aiguilles

def place(src, pivot, off):
    s2 = src.resize((max(1, round(src.width * k)), max(1, round(src.height * k))), Image.LANCZOS)
    pvx, pvy = pivot[0] * k, pivot[1] * k
    big = max(s2.width, s2.height) * 3
    canvas = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    canvas.paste(s2, (int(big / 2 - pvx), int(big / 2 - pvy)), s2)
    canvas = canvas.rotate(rot, resample=Image.BICUBIC, center=(big / 2, big / 2))
    layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    layer.paste(canvas, (int(P[0] - big / 2 + off[0]), int(P[1] - big / 2 + off[1])), canvas)
    return layer

# socle du bras
base = Image.open(sys.argv[3]).convert("RGBA")
bd = int(215 * k)
b2 = base.resize((bd, bd), Image.LANCZOS)
bl = Image.new("RGBA", (S, S), (0, 0, 0, 0))
shb = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(shb).ellipse((P[0] - bd / 2 + 8, P[1] - bd / 2 + 11, P[0] + bd / 2 + 8, P[1] + bd / 2 + 11), fill=(0, 0, 0, 120))
img.alpha_composite(shb.filter(ImageFilter.GaussianBlur(8)))
bl.paste(b2, (int(P[0] - bd / 2), int(P[1] - bd / 2)), b2)
img.alpha_composite(bl)
img.alpha_composite(place(ash, (pv[0] + 24, pv[1] + 24), (10, 14)))
img.alpha_composite(place(arm, pv, (0, 0)))

# tout reste dans le carre arrondi
fm = mask.resize((S, S), Image.LANCZOS)
out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
out.paste(img, (0, 0), fm)
out.save("spindeck_icon_1024.png")
for s in (512, 256, 48, 32, 16):
    out.resize((s, s), Image.LANCZOS).save(f"spindeck_icon_{s}.png")
out.save("Spindeck.ico", sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (24, 24), (16, 16)])
print("ok")
