#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
generate_battle_digits.py — os dígitos dos números de golpe da luta e as palavras do banner das Arts
(Content/UI/WebUI/images/battle/digit_0..9.png e art_<palavra>.png).

O Ultralight não pinta degradê em texto (background-clip: text), então eles são imagens: a Cinzel da UI com o degradê
vertical dos números do original (a paleta da folha de dígitos do etim.dat: vermelho em cima, amarelo embaixo, contorno grafite).

Uso: python Extras/generate_battle_digits.py   (precisa do Pillow)
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

WEBUI = Path(__file__).resolve().parent.parent / "Content" / "UI" / "WebUI"
OUT = WEBUI / "images" / "battle"

# De cima para baixo; o vermelho e o amarelo seguram nas pontas, como nas linhas da folha do original
RAMP = ["#A42008", "#A42008", "#AC3110", "#B44118", "#BD5220", "#C56229", "#CD7331", "#D59441", "#DEA44A", "#E6B452",
        "#EECD62", "#F6DE6A", "#F6DE6A"]
OUTLINE = "#292929"
FONT_PX = 280
STROKE = 11
# O banner: itálico (quanto o topo anda para a direita por px de altura) e a sombra, já na imagem porque filter e box-shadow
# borrado no CSS custam caro no Ultralight. PAD é a folga em volta, igual nos quatro lados, para a sombra caber
SLANT = 0.24
SHADOW_OFFSET = (16, 18)
SHADOW_BLUR = 7
PAD = 40


def ramp_color(t):
    pos = min(max(t, 0.0), 1.0) * (len(RAMP) - 1)
    i = min(int(pos), len(RAMP) - 2)
    a, b = (tuple(int(c[k:k + 2], 16) for k in (1, 3, 5)) for c in (RAMP[i], RAMP[i + 1]))
    return tuple(round(x + (y - x) * (pos - i)) for x, y in zip(a, b))


def stylize(img):
    lean = round(img.height * SLANT)
    size = (img.width + lean + 2 * PAD, img.height + 2 * PAD)
    # affine: de cada pixel da saída para o da entrada
    out = img.transform(size, Image.Transform.AFFINE, (1, SLANT, -PAD - lean - SLANT * PAD, 0, 1, -PAD), Image.Resampling.BICUBIC)
    shadow = Image.new("RGBA", size)
    shadow.paste((0, 0, 0, 235), SHADOW_OFFSET, out.getchannel("A"))
    return Image.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(SHADOW_BLUR)), out)


def render(texts, banner=False):
    """texts: {nome do arquivo: texto}."""
    font = ImageFont.truetype(str(WEBUI / "fonts" / "Cinzel-Black.ttf"), FONT_PX)
    # A mesma altura para todos, para o degradê e a linha de base casarem
    boxes = [font.getbbox(text) for text in texts.values()]
    top, bottom = min(b[1] for b in boxes), max(b[3] for b in boxes)
    height = bottom - top + 2 * STROKE
    OUT.mkdir(parents=True, exist_ok=True)
    for (name, text), (left, _, right, _) in zip(texts.items(), boxes):
        size = (right - left + 2 * STROKE, height)
        at = (STROKE - left, STROKE - top)
        img = Image.new("RGBA", size, OUTLINE + "00")
        ImageDraw.Draw(img).text(at, text, font=font, fill=OUTLINE, stroke_width=STROKE, stroke_fill=OUTLINE)
        face = Image.new("RGBA", size)
        draw = ImageDraw.Draw(face)
        for y in range(height):
            draw.line([(0, y), (size[0], y)], fill=ramp_color((y - STROKE) / (bottom - top)))
        mask = Image.new("L", size)
        ImageDraw.Draw(mask).text(at, text, font=font, fill=255)
        img.paste(face, (0, 0), mask)
        if banner:
            img = stylize(img)
        img.save(OUT / f"{name}.png", optimize=True)


def main():
    render({f"digit_{d}": str(d) for d in range(10)})
    render({"art_new": "NEW", "art_hyper": "HYPER", "art_super": "SUPER", "art_miracle": "MIRACLE", "art_arts": "ARTS!!"},
           banner=True)
    print(f"[battle_digits] os dígitos e o banner em {OUT}")


if __name__ == "__main__":
    main()
