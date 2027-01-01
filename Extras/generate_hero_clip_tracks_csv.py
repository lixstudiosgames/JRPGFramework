#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
generate_hero_clip_tracks_csv.py — gera Docs/Data/DT_HeroClipTracks.csv (Row Struct: FJRPGHeroClipTrackData): o que cada
clip de batalha dos heróis faz com o rosto e com a mão.

    python Extras/generate_hero_clip_tracks_csv.py --extracted <LegaiaRE/extracted> --tools <pasta com lzs-decode.exe> [--dry-run]

Uma linha por clip (o row name é o nome da AnimSequence, AS_<Herói>_Battle_<Clip>), só para os clips que mexem em alguma
coisa. No disco toda entrada de clip traz, na frente do stream (docs/formats/battle-data-pack.md do legend-of-legaia-re):

  +0x8C  quatro registros [quadro do olho, início, fim]
  +0x98  quatro registros [quadro da boca, início, fim]
  +0xA4  duas janelas [início, fim] para cada uma das duas mãos: dentro dela a outra mão (a variante) entra no lugar

Vale o registro com início <= quadro do clip <= fim e fim != 0. Fora de todos: rosto neutro e a mão de sempre. Nas poses de
vitória (0x11..0x18) a boca vem de outra tabela (0x80077E80, 16 registros) e o rosto conta 30 quadros por segundo desde o
começo da pose. Os quadros do rosto são recortes da própria textura: aqui sai o deslocamento, em texels, do rosto parado até o
recorte (as tabelas em 0x80076824..0x800768F4).

A janela da mão 0 é a do lado do Ra-Seru da Noa (seção 2) e a da mão 1 a da arma (seção 3); só o arquivo dela as usa.

Do disco do usuário; nada além do CSV entra no repositório.
"""

import argparse
import glob
import os
import struct
import sys

import legaia_toml as lt
import ps1_party_sounds as party

TABLE = "DT_HeroClipTracks"
COLUMNS = ["Character", "FramesPerSecond", "Eyes", "Mouth", "RaSeruHand", "WeaponHand"]
# (origem de cada quadro, quadros por herói, destino + tamanho); x e largura em halfwords da VRAM = 4 texels
EYES = (0x80076824, 8, 0x800768CC)
MOUTH = (0x80076884, 6, 0x800768E4)
VICTORY_MOUTH = 0x80077E80
VICTORY_IDS = range(0x11, 0x19)


def shifts(scus, who, part):
    """O deslocamento (x, y), em texels, do lugar do olho / da boca até cada quadro."""
    source, count, target = part
    x, y = struct.unpack_from("<2h", scus, party.scus_offset(target) + 8 * who)
    base = party.scus_offset(source) + 4 * count * who
    return [((sx - x) * 4, sy - y) for sx, sy in struct.iter_unpack("<2h", scus[base:base + 4 * count])]


def records(raw, table):
    out = []
    for frame, start, end in struct.iter_unpack("<3B", raw):
        if end >= start and end:
            out.append("(ShiftX=%d,ShiftY=%d,Start=%d,End=%d)" % (*table[frame], start, end))
    return "(%s)" % ",".join(out) if out else ""


def windows(raw):
    out = ["(X=%d,Y=%d)" % w for w in struct.iter_unpack("<2B", raw) if w[1]]
    return "(%s)" % ",".join(out) if out else ""


def main():
    ap = argparse.ArgumentParser(prog="generate_hero_clip_tracks_csv")
    ap.add_argument("--extracted", required=True, help="a pasta extracted/ do legaia-extract (PROT/, SCUS_942.54)")
    ap.add_argument("--tools", required=True, help="a pasta do lzs-decode.exe")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    with open(os.path.join(args.extracted, "SCUS_942.54"), "rb") as f:
        scus = f.read()
    rows = []
    for who, name in enumerate(party.CHARACTERS):
        pack = glob.glob(os.path.join(args.extracted, "PROT", party.PLAYER_FILES[name] + "_*.BIN"))
        if not pack:
            sys.exit("Não achei PROT/%s_*.BIN em %s" % (party.PLAYER_FILES[name], args.extracted))
        eyes, mouth = shifts(scus, who, EYES), shifts(scus, who, MOUTH)
        for clip in party.clips_of(name, pack[0], args.tools, scus):
            raw = clip["tracks"]
            mouth_raw = raw[12:24]
            if clip["id"] in VICTORY_IDS:
                at = party.scus_offset(VICTORY_MOUTH) + who * 0x180 + clip["id"] * 0x30
                mouth_raw = scus[at:at + 0x30]
            row = {"---": "AS_%s_Battle_%s" % (name, clip["clip"]), "Character": name,
                   # O glb assa cada quadro do disco em 1 / (7.5 x rate) s
                   "FramesPerSecond": "%g" % (7.5 * clip["rate"]),
                   "Eyes": records(raw[0:12], eyes), "Mouth": records(mouth_raw, mouth),
                   "RaSeruHand": windows(raw[24:28]), "WeaponHand": windows(raw[28:32])}
            if any(row[c] for c in COLUMNS[2:]):
                rows.append(row)
    print("[hero-clip-tracks] %d clips" % len(rows))
    if args.dry_run:
        for r in rows:
            print("  ", r)
        return
    bak = lt.backup(TABLE)
    if bak:
        print("[hero-clip-tracks] backup: " + bak)
    lt.write_rows(TABLE, COLUMNS, rows)
    print("[hero-clip-tracks] OK: " + lt.csv_path(TABLE))


if __name__ == "__main__":
    main()
