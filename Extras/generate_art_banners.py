#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
generate_art_banners.py — as palavras do banner das Arts (NEW / HYPER / SUPER / MIRACLE e ARTS!!) para o 95_battle_banner.js.

Cada palavra sai em duas imagens, o contorno com a espessura (ab_<palavra>_back.png) e o brilho das quinas (ab_<palavra>_rim.png), e
no contorno das letras em path (94_banner_glyphs.js): no meio das duas, um clip-path com ele deixa a textura correr só dentro das letras.
O tamanho na tela é o SIZE: mudou, rode de novo e depois o build_webui.py.

Uso: python Extras/generate_art_banners.py   (precisa do Pillow e do fontTools)
"""

import json
import math
from pathlib import Path

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageOps

WEBUI = Path(__file__).resolve().parent.parent / "Content" / "UI" / "WebUI"
FONT = WEBUI / "fonts" / "Grenze-Italic-900.ttf"
OUT = WEBUI / "images" / "battle" / "v2"
JS = WEBUI / "src" / "js" / "94_banner_glyphs.js"

SIZE = 0.5           # o tamanho do banner (1 = a palavra com letra de 372 px, a tela quase toda)
RES = 1.5            # pixels da imagem por px do canvas de 1920 (para telas maiores que 1080p)
SS = 3               # desenha maior e reduz: a borda lisa
PAD = 60             # a folga em volta da palavra, antes do SIZE
MAX_W = 1240         # a palavra mais larga que isto encolhe (MIRACLE)
WORDS = {            # texto, px da letra, a cor quente, a funda e a do contorno (as mesmas do PAL do 95_battle_banner.js)
    "new": ("NEW", 372, "#e2fdff", "#0a4a7a", "#03182a"),
    "hyper": ("HYPER", 372, "#ffc27a", "#7a0a12", "#16040c"),
    "super": ("SUPER", 372, "#ffe6fb", "#4c0a6a", "#170424"),
    "miracle": ("MIRACLE", 372, "#fff6c8", "#6b2a00", "#1c0a02"),
    "arts": ("ARTS!!", 262, "#ffffff", "#3a4468", "#0b0e22"),
}


def rgb(color):
    return tuple(int(color[i:i + 2], 16) for i in (1, 3, 5))


def main():
    # a prata do ARTS!!: o desenho da textura dourada, sem a cor dela
    grey = ImageOps.autocontrast(Image.open(OUT / "t_sun.png").convert("L"), cutoff=1)
    ImageOps.colorize(grey, "#4a5678", "#ffffff", mid="#b4bfd8").save(OUT / "t_silver.png", optimize=True)
    ttf = TTFont(str(FONT))
    glyphs, cmap, upm = ttf.getGlyphSet(), ttf.getBestCmap(), ttf["head"].unitsPerEm
    data = {}
    for name, (text, px, hot, deep, ink) in WORDS.items():
        advance = [glyphs[cmap[ord(c)]].width / upm + 0.012 for c in text]
        px = min(px, MAX_W / sum(advance))
        left = [PAD + px * sum(advance[:i]) for i in range(len(text))]
        width, height, base = px * sum(advance) + PAD * 2, px * 0.82 + PAD * 2, PAD + px * 0.72

        # o contorno das letras, em px do canvas
        d = ""
        for c, x in zip(text, left):
            pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.1f}".rstrip("0").rstrip("."))
            k = px / upm * SIZE
            glyphs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, -k, x * SIZE, base * SIZE)))
            d += pen.getCommands()

        k = SIZE * RES * SS
        size = (math.ceil(width * SIZE * RES) * SS, math.ceil(height * SIZE * RES) * SS)
        font = ImageFont.truetype(str(FONT), round(px * k))
        word = Image.new("L", size)
        for c, x in zip(text, left):
            ImageDraw.Draw(word).text((x * k, base * k), c, font=font, fill=255, anchor="ls")

        def moved(dx, dy):
            out = Image.new("L", size)
            out.paste(word, (round(dx * k), round(dy * k)))
            return out

        def ring(radius, dx=0.0, dy=0.0, steps=24):
            out = moved(dx, dy)
            for i in range(steps):
                a = i * math.tau / steps
                out = ImageChops.lighter(out, moved(dx + radius * math.cos(a), dy + radius * math.sin(a)))
            return out

        def save(img, layer):
            img.resize((size[0] // SS, size[1] // SS), Image.Resampling.LANCZOS).save(OUT / f"ab_{name}_{layer}.png", optimize=True)

        # atrás: a espessura (contorno escuro, o miolo na cor funda) e o contorno da face
        outline, depth = px * 0.026, round(px * 0.06)
        back = Image.new("RGBA", size, rgb(ink) + (0,))
        for i in range(depth, 0, -1):
            back.paste(rgb(ink) + (255,), (0, 0), ring(outline, i * 0.55, i, 8))
        for i in range(round(depth * 0.7), 0, -1):
            back.paste(rgb(deep) + (255,), (0, 0), moved(i * 0.55, i))
        back.paste(rgb(ink) + (255,), (0, 0), ring(outline))
        save(back, "back")

        # na frente: a sombra que desce pela letra, a quina de baixo no escuro e a de cima acesa
        b = px * 0.016
        ramp = Image.new("L", (1, size[1]))
        top, bottom = (base - px * 0.44) * k, base * k
        ramp.putdata([round(255 * 0.28 * min(max((y - top) / (bottom - top), 0), 1)) for y in range(size[1])])
        rim = Image.new("RGBA", size, rgb(deep) + (0,))
        rim.putalpha(ImageChops.multiply(word, ramp.resize(size)))
        for color, edge, alpha in ((ink, ImageChops.subtract(word, moved(-b, -b * 2)), 0.55), (hot, ImageChops.subtract(word, moved(b, b * 1.5)), 1)):
            layer = Image.new("RGBA", size, rgb(color) + (0,))
            layer.putalpha(edge.point(lambda v, a=alpha: round(v * a)))
            rim = Image.alpha_composite(rim, layer)
        save(rim, "rim")
        data[name] = {"w": round(width, 1), "h": round(height, 1), "d": d}

    JS.write_text("// 94_banner_glyphs.js — GERADO pelo Extras/generate_art_banners.py: o contorno das palavras do banner das Arts (w e h antes do\n"
                  "// size; d já no tamanho da tela). Quem usa é o 95_battle_banner.js.\n\n"
                  f"window.BANNER_GLYPHS = {json.dumps({'size': SIZE, 'pad': PAD, 'words': data}, indent=1)};\n", encoding="utf-8", newline="\n")
    print(f"[art_banners] {len(data)} palavras em {OUT} e {JS.name}")


if __name__ == "__main__":
    main()
