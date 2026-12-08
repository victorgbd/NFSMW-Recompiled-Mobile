#!/usr/bin/env python3
"""Images of the UWP package (Xbox One): tiles, splash screen and the launcher background.

    python tools/recursos_uwp.py            writes uwp/Assets/ (tools/empaquetar_uwp.ps1 copies it)

Sources:
  - the Android icon (android/app/src/main/res/mipmap-xxxhdpi/ic_launcher.png, 192x192): white letters
    ("NFS" in graffiti and "MW") over an olive smoke background;
  - uwp/arte/pantalla_titulo_4k.jpg: a 4K frame of the game's title screen without the interface, for the
    launcher background. It is not in git (nothing derived from the game is, see .gitignore). Without it the
    launcher has no background picture (it fills with plain dark olive).

The icon is only 192 px and the Xbox asks for up to 620. Enlarging it as it is would blur the letters, so it is
taken apart: the letters become a mask that is enlarged smooth and cut again sharp (they are flat white, so the
edge comes out clean at any size), and the background is filled in where the letters were and enlarged on its
own (smoke stands being enlarged). Then the letters go back on top, at the size of each tile.

Sizes: the package has no resources.pri, so each image goes under one name, without scale-NNN. They are made
at 200 %, which is what the Xbox uses (1920x1080 with UWP scale 2). On a PC the system reduces them.

The splash screen is the app icon, as Android shows it when the app opens: rounded corners, on a transparent
image. UWP centres the image at 620x300 effective pixels (1240x600 on the Xbox) and the manifest's BackgroundColor
(black) fills the rest of the screen.

Only Pillow (no numpy).
"""

import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

NATIVO = Path(__file__).resolve().parent.parent
REPO = NATIVO.parent
ICONO = REPO / "android/app/src/main/res/mipmap-xxxhdpi/ic_launcher.png"
TITULO = NATIVO / "uwp/arte/pantalla_titulo_4k.jpg"
SALIDA = NATIVO / "uwp/Assets"

# Name -> (width, height) at 200 %.
CUADRADOS = {
    "StoreLogo.png": 100,
    "Square44x44Logo.png": 88,
    "Square71x71Logo.png": 142,
    "Square150x150Logo.png": 300,
    "Square310x310Logo.png": 620,
}
ANCHO = ("Wide310x150Logo.png", 620, 300)
SPLASH = ("SplashScreen.png", 1240, 600)
SPLASH_ICONO = 400  # side of the icon in the splash: about 37 % of the height of a 1080p screen
SPLASH_RADIO = 0.16  # corner radius, share of the side
FONDO = ("fondo_lanzador.png", 1920, 1080)  # PNG: the SDK decodes only PNG (image_decode.cpp)

# Everything is drawn this many times larger and reduced at the end: smoother edges.
SOBREMUESTREO = 4


def curva(imagen, funcion):
    """Applies funcion(0..1) -> 0..1 to an L image."""
    return imagen.point([max(0, min(255, round(funcion(i / 255.0) * 255))) for i in range(256)])


def suave(a, b):
    return lambda x: 0.0 if x <= a else 1.0 if x >= b else ((x - a) / (b - a)) ** 2 * (3 - 2 * (x - a) / (b - a))


def separar_icono(icono):
    """(letters mask 0..255, background without letters), both at the icon's size."""
    r, g, b = icono.split()
    minimo = ImageChops.darker(ImageChops.darker(r, g), b)
    # White letters have the three channels high; the olive background always has blue low (< 100).
    mascara = curva(minimo, lambda x: (x * 255 - 105) / (250 - 105))
    # Background: the letters (and the pixel around them, where they blend) are filled from the outside in.
    hueco = mascara.point(lambda v: 255 if v > 8 else 0).filter(ImageFilter.MaxFilter(5))
    fondo = icono.copy()
    for radio in [1, 1, 2, 2, 3, 3, 4, 4, 6, 6, 8, 8] + [10] * 12:
        borroso = fondo.filter(ImageFilter.GaussianBlur(radio))
        fondo = Image.composite(borroso, icono, hueco)
    return mascara, fondo


def letras_grandes(mascara, ancho, alto):
    """The letters mask enlarged and cut sharp again."""
    grande = mascara.resize((ancho, alto), Image.BICUBIC)
    return curva(grande, suave(0.38, 0.62))


def fondo_grande(fondo, ancho, alto):
    grande = fondo.resize((ancho, alto), Image.LANCZOS)
    return grande.filter(ImageFilter.GaussianBlur(max(1, ancho // 300)))


def cuadrado(mascara, fondo, lado):
    n = lado * SOBREMUESTREO
    base = fondo_grande(fondo, n, n)
    letras = letras_grandes(mascara, n, n)
    blanco = Image.new("RGB", (n, n), (250, 250, 246))
    return Image.composite(blanco, base, letras).resize((lado, lado), Image.LANCZOS)


def extender_fondo(fondo, ancho, alto):
    """The letterless background at ancho x alto: the square in the middle and, at the sides, its edge columns
    drawn out sideways (the smoke band carries on), blurred and a little darker towards the edges."""
    cuadro = fondo.resize((alto, alto), Image.LANCZOS)
    margen = (ancho - alto) // 2
    tira = max(2, alto // 24)
    lienzo = Image.new("RGB", (ancho, alto))
    lienzo.paste(cuadro.crop((0, 0, tira, alto)).resize((margen + tira, alto), Image.BILINEAR), (0, 0))
    lienzo.paste(cuadro.crop((alto - tira, 0, alto, alto)).resize((ancho - margen - alto + tira, alto),
                                                                   Image.BILINEAR), (margen + alto - tira, 0))
    # The square goes under the blur too: otherwise the blur would bring black in from the empty middle.
    lienzo.paste(cuadro, (margen, 0))
    lienzo = lienzo.filter(ImageFilter.GaussianBlur(alto / 40))
    # The square, fading into the sides over its outer sixth.
    x = Image.linear_gradient("L").rotate(90, expand=True).resize((alto, 1))
    x = ImageChops.lighter(x, x.transpose(Image.FLIP_LEFT_RIGHT))
    x = curva(x, lambda v: 1.0 - suave(0.66, 1.0)(v))
    lienzo.paste(cuadro, (margen, 0), x.resize((alto, alto)))
    oscuro = Image.new("RGB", (ancho, alto), (24, 25, 10))
    return Image.composite(lienzo, oscuro, vineta(ancho, alto, 0.22, 0.0))


def ancho_tile(mascara, fondo, ancho, alto):
    n_alto = alto * SOBREMUESTREO
    n_ancho = ancho * SOBREMUESTREO
    base = extender_fondo(fondo, n_ancho, n_alto).filter(ImageFilter.GaussianBlur(SOBREMUESTREO / 2))
    # The letters at the same size as in the square tile of the same height, centred.
    letras = Image.new("L", (n_ancho, n_alto), 0)
    letras.paste(letras_grandes(mascara, n_alto, n_alto), ((n_ancho - n_alto) // 2, 0))
    blanco = Image.new("RGB", (n_ancho, n_alto), (250, 250, 246))
    return Image.composite(blanco, base, letras).resize((ancho, alto), Image.LANCZOS)


def vineta(ancho, alto, borde_x, borde_arriba, borde_abajo=None):
    """L mask: 255 in the middle, falling smoothly to 0 at the edges. Each border is the share of the half-width
    (or half-height) the fall takes; 0 = no fall on that side."""
    if borde_abajo is None:
        borde_abajo = borde_arriba

    def caida(borde):
        return (lambda x: 1.0) if borde <= 0 else (lambda x: 1.0 - suave(1.0 - borde, 1.0)(x))

    h = Image.linear_gradient("L").rotate(90, expand=True).resize((ancho, 1))
    h = ImageChops.lighter(h, h.transpose(Image.FLIP_LEFT_RIGHT))  # 128 middle .. 255 edges
    h = curva(h, caida(borde_x)).resize((ancho, alto))
    v = Image.linear_gradient("L").resize((1, alto))  # 0 top .. 255 bottom
    arriba = curva(v.transpose(Image.FLIP_TOP_BOTTOM), lambda x: caida(borde_arriba)(0.5 + x / 2))
    abajo = curva(v, lambda x: caida(borde_abajo)(0.5 + x / 2))
    v = ImageChops.multiply(arriba, abajo).resize((ancho, alto))
    return ImageChops.multiply(h, v)


def esquinas_redondas(lado, radio):
    """L mask of a square with rounded corners, drawn large and reduced: smooth edges."""
    n = lado * SOBREMUESTREO
    mascara = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mascara).rounded_rectangle((0, 0, n - 1, n - 1), radius=round(radio * n), fill=255)
    return mascara.resize((lado, lado), Image.LANCZOS)


def splash(mascara, fondo, ancho, alto):
    """The square icon, rounded, in the middle of a transparent image."""
    lado = SPLASH_ICONO
    icono = cuadrado(mascara, fondo, lado).convert("RGBA")
    icono.putalpha(esquinas_redondas(lado, SPLASH_RADIO))
    lienzo = Image.new("RGBA", (ancho, alto), (0, 0, 0, 0))
    # A plain paste copies the alpha as it is (with the icon as mask the edges would be multiplied twice).
    lienzo.paste(icono, ((ancho - lado) // 2, (alto - lado) // 2))
    return lienzo


def main():
    if not ICONO.exists():
        sys.exit(f"Falta {ICONO}")
    SALIDA.mkdir(parents=True, exist_ok=True)
    icono = Image.open(ICONO).convert("RGB")
    mascara, fondo = separar_icono(icono)
    for nombre, lado in CUADRADOS.items():
        cuadrado(mascara, fondo, lado).save(SALIDA / nombre, optimize=True)
    nombre, ancho, alto = ANCHO
    ancho_tile(mascara, fondo, ancho, alto).save(SALIDA / nombre, optimize=True)
    nombre, ancho, alto = SPLASH
    splash(mascara, fondo, ancho, alto).save(SALIDA / nombre, optimize=True)
    if TITULO.exists():
        titulo = Image.open(TITULO).convert("RGB")
        nombre, ancho, alto = FONDO
        titulo.resize((ancho, alto), Image.LANCZOS).save(SALIDA / nombre, optimize=True)
    else:
        print(f"Falta {TITULO}: el lanzador irá sin imagen de fondo")
    for f in sorted(SALIDA.iterdir()):
        with Image.open(f) as im:
            print(f"{f.name:24} {im.width}x{im.height}  {f.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
