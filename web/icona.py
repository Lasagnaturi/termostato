"""Icona del termostato: termometro bianco su arancio (colore --hot della pagina).
Scrive icona.png (192 px, quadrata piena: il telefono arrotonda da solo) e stampa il base64."""
import base64, io, sys
from PIL import Image, ImageDraw

ARANCIO, BIANCO = (242, 87, 15), (255, 255, 255)
S = 8                       # disegno a 64 unità × 8, poi rimpicciolito (bordi lisci)
img = Image.new('RGB', (64 * S, 64 * S), ARANCIO)
d = ImageDraw.Draw(img)
def r(x0, y0, x1, y1, rad, c): d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], rad * S, fill=c)
def c(cx, cy, rad, col): d.ellipse([(cx - rad) * S, (cy - rad) * S, (cx + rad) * S, (cy + rad) * S], fill=col)
r(26, 10, 38, 44, 6, BIANCO); c(32, 46, 10, BIANCO)          # vetro
r(29.5, 22, 34.5, 46, 2.5, ARANCIO); c(32, 46, 6, ARANCIO)   # colonnina
for y in (16, 22, 28):                                         # tacche
    r(41, y - 1.5, 47, y + 1.5, 1.5, BIANCO)
img = img.resize((192, 192), Image.LANCZOS).quantize(24)  # pochi colori: file più piccolo
out = sys.argv[1]
img.save(out, optimize=True)
b = io.BytesIO(); img.save(b, 'PNG', optimize=True)
print(len(b.getvalue()), 'byte')
open(out + '.b64', 'w').write(base64.b64encode(b.getvalue()).decode())
