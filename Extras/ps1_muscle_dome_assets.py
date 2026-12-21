"""Os assets do Muscle Dome, tirados do disco do usuário (fora do repositório, regra 48).

    python Extras/ps1_muscle_dome_assets.py --re <LegaiaRE> --out <LegaiaRE/exports/muscle_dome>

<LegaiaRE> precisa ter extracted/ (legaia-extract), exports/xa/ (xa demux-disc-all), exports/music/Battle/ e tools/.
Fontes (RE: docs/subsystems/minigame-muscle-dome.md, docs/formats/ringside-still.md):
  Narrador     XA31 canal 0x0B = "Welcome to the Muscle Dome!"; XA32 canal n = "Round n+1" (o mesmo do Baka Fighter).
  SFX          cues 0x200..0x203 do bundle da arena (extraction 542, descritores a partir do u16 em +2), banco VAB 1157.
               O INTERVAL toca 0x202, 0x202, 0x202, 0x203 a 0/30/60/90 frames.
  Música       a BGM 2026 (Battle1), a luta comum; copiada de exports/music/Battle.
  UI do hub    extraction 1220 (LZS, seção 0 = dois TIM 4bpp em (320,0)/(320,256)), recortada pela tabela de sprites da
               overlay 0977 (file +0x2EF4, 17 registros de 0x14).
  Ringside     1221 (int.tim, normal) / 1222 (int2.tim, líder abaixo de metade do HP): BGR555 320x256 sem cabeçalho.
  Arena        1225: TMD da arena + duas páginas 4bpp (CLUT 473 / 479).
"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ps1_results_sounds import cue_descriptor, extract_samples, mix, vab_tones, voice, write_wav  # noqa: E402

TOOLS = 'tools/1.10.0/bin/legaia-tools-1.10.0-x86_64-pc-windows-gnu'
SPRITE_TABLE = 0x801D170C - 0x801CE818
SPRITE_NAMES = {0: 'Round', 1: 'DigitsBig', 2: 'BrickWall', 3: 'Welcome', 4: 'TitleMuscleDome', 5: 'Beginner', 6: 'Expert',
                7: 'Master', 8: 'Course', 9: 'DigitsSmall', 10: 'RoundBonus', 11: 'TurnBonus', 12: 'FinishBonus',
                13: 'TotalRecover', 14: 'GetCoin', 15: 'TotalCoin', 16: 'Interval'}
DIGIT_RECORDS = (1, 9)  # o registro é uma célula; o código anda o U uma célula por dígito, então exporta a faixa 0..9
SFX_NAMES = {0x200: 'SFX_Cue200_Unused', 0x201: 'SFX_Cue201_Unused', 0x202: 'SFX_TallyCoin', 0x203: 'SFX_TallyCoinLast'}


def announcer(re_dir, out):
    xa = os.path.join(re_dir, 'exports', 'xa')
    dst = os.path.join(out, 'Sounds', 'Announcer')
    os.makedirs(dst, exist_ok=True)
    # XA31: só o canal 11 é do Dome (os canais 0..10 são falas da Noa)
    shutil.copy(os.path.join(xa, 'XA31_file1_ch11.wav'), os.path.join(dst, 'VO_Welcome.wav'))
    for ch in range(16):
        # Canal = índice do round. O XA32 grava Round 1..16, mas o curso mais longo (Master) tem 13
        shutil.copy(os.path.join(xa, 'XA32_file1_ch%d.wav' % ch), os.path.join(dst, 'VO_Round_%02d.wav' % (ch + 1)))


def sfx(re_dir, out):
    prot = os.path.join(re_dir, 'extracted', 'PROT')
    bank = os.path.join(prot, '1157_vab_01.BIN')
    dst = os.path.join(out, 'Sounds', 'SFX')
    os.makedirs(dst, exist_ok=True)
    tones = vab_tones(bank)
    samples = extract_samples(os.path.join(re_dir, TOOLS, 'vab.exe'), bank)
    bundle = open(os.path.join(prot, '0542_koin1.BIN'), 'rb').read()
    table = struct.unpack_from('<H', bundle, 2)[0]
    for cue, name in SFX_NAMES.items():
        program, tone, note = cue_descriptor(os.path.join(prot, '0542_koin1.BIN'), cue)
        count = bundle[table + (cue - 0x200) * 8 + 3] & 0x1F
        parts = []
        for i in range(count):  # voz i de uma cue multi-voz usa a região tone + i
            center, shift, vol, vag = tones[(program, tone + i)]
            parts.append((voice(samples[vag - 1], note, center, shift), vol / 127.0))
        print('%s: cue 0x%X programa %d tom %d nota %d vozes %d' % (name, cue, program, tone, note, count))
        write_wav(os.path.join(dst, name + '.wav'), mix(parts))


BAKA_XA33 = {1: 'VO_FightFlash', 2: 'VO_YouWin', 3: 'VO_YouLose', 4: 'VO_Draw', 5: 'VO_Perfect', 8: 'VO_GameOver',
             9: 'VO_NextGame', 10: 'VO_Countdown1', 11: 'VO_Countdown2', 12: 'VO_Fight', 13: 'VO_FightFinalRound',
             14: 'VO_Title1', 15: 'VO_Title2'}
BAKA_CUES = {0x09: 'SFX_Hit', 0x20: 'SFX_Confirm', 0x21: 'SFX_CursorTick', 0x37: 'SFX_Cancel'}
STATIC_SFX_TABLE = 0x8006F198 - 0x80010000 + 0x800  # tabela de cues estáticas na SCUS (8 bytes por cue)
CATEGORY_BANK = {0: '0868_battle_data.BIN', 2: '0869_monster_data.BIN'}  # categoria -> VAB (slot 0 sistema, slot 2 luta)


def baka(re_dir, out):
    """Baka Fighter (RE: docs/subsystems/minigame-baka-fighter.md): narrador XA33 (+ os rounds do XA32), as 4 cues estáticas e
    a BGM 2055 "Sol disco fever" (PROT 1043)."""
    root = os.path.join(out, 'Sounds', 'BakaFighter')
    xa = os.path.join(re_dir, 'exports', 'xa')
    vo = os.path.join(root, 'Announcer')
    os.makedirs(os.path.join(vo, '_Unused'), exist_ok=True)
    for ch in range(16):  # canais sem leitor no overlay (0, 6, 7) vão para _Unused
        name = BAKA_XA33.get(ch)
        dst = os.path.join(vo, name + '.wav') if name else os.path.join(vo, '_Unused', 'XA33_ch%02d.wav' % ch)
        shutil.copy(os.path.join(xa, 'XA33_file1_ch%d.wav' % ch), dst)
    for ch in range(16):
        shutil.copy(os.path.join(xa, 'XA32_file1_ch%d.wav' % ch), os.path.join(vo, 'VO_Round_%02d.wav' % (ch + 1)))

    prot = os.path.join(re_dir, 'extracted', 'PROT')
    scus = open(os.path.join(re_dir, 'extracted', 'SCUS_942.54'), 'rb').read()
    sfx_dir = os.path.join(root, 'SFX')
    os.makedirs(sfx_dir, exist_ok=True)
    vab_exe = os.path.join(re_dir, TOOLS, 'vab.exe')
    for cue, name in BAKA_CUES.items():
        program, tone, note, count, category = scus[STATIC_SFX_TABLE + cue * 8:STATIC_SFX_TABLE + cue * 8 + 5]
        bank = os.path.join(prot, CATEGORY_BANK[category])
        tones, samples = vab_tones(bank), extract_samples(vab_exe, bank)
        parts = []
        for i in range(count & 0x1F):
            if (program, tone + i) not in tones:  # região vazia no programa (o 0x09 pede 2 vozes, o programa 0 só tem 0..9)
                continue
            center, shift, vol, vag = tones[(program, tone + i)]
            parts.append((voice(samples[vag - 1], note, center, shift), vol / 127.0))
        print('%s: cue 0x%02X banco %s programa %d tom %d nota %d vozes %d' % (name, cue, CATEGORY_BANK[category][:4], program,
                                                                             tone, note, count & 0x1F))
        write_wav(os.path.join(sfx_dir, name + '.wav'), mix(parts))

    import ps1_battle_music as bm
    import numpy as np
    music_dir = os.path.join(root, 'Music')
    os.makedirs(music_dir, exist_ok=True)
    tools = os.path.join(re_dir, TOOLS)
    extracted = os.path.join(re_dir, 'extracted')
    entry = bm.music_entry(extracted, 2055)
    loop = bm.loop_seconds(tools, entry)
    with tempfile.TemporaryDirectory() as tmp:
        seconds = loop[0] + 2 * (loop[1] - loop[0]) + 15 if loop else 150
        pcm = bm.render(tools, extracted, 2055, seconds, os.path.join(tmp, 'full.wav'))
    if loop:
        start, period, _ = bm.refine(pcm.astype(np.float32).mean(axis=1), loop[0], loop[1] - loop[0])
        bm.write(os.path.join(music_dir, 'BGM_2055_SolDisco_Intro.wav'), pcm[:start])
        bm.write(os.path.join(music_dir, 'BGM_2055_SolDisco_Loop.wav'), pcm[start:start + period])
        print('BGM 2055: intro %.2f s, laço %.2f s' % (start / bm.RATE, period / bm.RATE))
    else:  # sem marcas de laço na partitura: sai inteira
        bm.write(os.path.join(music_dir, 'BGM_2055_SolDisco.wav'), pcm)
        print('BGM 2055: sem laço marcado, %.2f s inteira' % (len(pcm) / bm.RATE))


def music(re_dir, out):
    dst = os.path.join(out, 'Sounds', 'Music')
    os.makedirs(dst, exist_ok=True)
    for part in ('Intro', 'Loop'):
        name = 'BGM_2026_Battle1_%s.wav' % part
        shutil.copy(os.path.join(re_dir, 'exports', 'music', 'Battle', name), os.path.join(dst, name))


def rgb(c):
    return ((c & 0x1F) << 3, ((c >> 5) & 0x1F) << 3, ((c >> 10) & 0x1F) << 3, 0 if c == 0 else 255)


def load_tims(data, vram):
    """Sobe cada TIM de data (concatenados) na vram (1024x512 halfwords)."""
    o = 0
    while o + 8 <= len(data) and struct.unpack_from('<I', data, o)[0] == 0x10:
        flags = struct.unpack_from('<I', data, o + 4)[0]
        o += 8
        for _ in range(2 if flags & 8 else 1):
            size, x, y, w, h = struct.unpack_from('<IHHHH', data, o)
            for row in range(h):
                vram[y + row][x:x + w] = struct.unpack_from('<%dH' % w, data, o + 12 + row * w * 2)
            o += size


def hub_ui(re_dir, out):
    prot = os.path.join(re_dir, 'extracted', 'PROT')
    dst = os.path.join(out, 'Textures', 'UI')
    os.makedirs(dst, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([os.path.join(re_dir, TOOLS, 'lzs-decode.exe'), 'container',
                        os.path.join(prot, '1220_other5.BIN'), tmp], check=True, capture_output=True)
        section = open(os.path.join(tmp, sorted(os.listdir(tmp))[0]), 'rb').read()
    vram = [[0] * 1024 for _ in range(512)]
    load_tims(section[12:], vram)
    overlay = open(os.path.join(prot, '0977_other_game.BIN'), 'rb').read()
    manifest = []
    for i in range(17):
        r = overlay[SPRITE_TABLE + i * 0x14:SPRITE_TABLE + (i + 1) * 0x14]
        size, tpage, clut, u0, v0, w, h = struct.unpack_from('<iHHBBBB', r)
        px, py, bpp = (tpage & 0xF) * 64, ((tpage >> 4) & 1) * 256, (tpage >> 7) & 3
        cx, cy = (clut & 0x3F) * 16, (clut >> 6) & 0x1FF
        assert bpp == 0, 'registro %d não é 4bpp' % i
        width = w * 10 if i in DIGIT_RECORDS else w
        img = Image.new('RGBA', (width, h))
        for v in range(h):
            for u in range(width):
                tu, tv = (u0 + u) & 0xFF, (v0 + v) & 0xFF
                index = (vram[py + tv][px + tu // 4] >> ((tu % 4) * 4)) & 0xF
                img.putpixel((u, v), rgb(vram[cy][cx + index]))
        name = 'T_MD_%02d_%s.png' % (i, SPRITE_NAMES.get(i, 'Sprite'))
        img.save(os.path.join(dst, name))
        manifest.append({'record': i, 'file': name, 'uv': [u0, v0], 'size': [w, h], 'tpage': hex(tpage), 'clut': hex(clut),
                         'rgb_top': list(r[0x0C:0x0F]), 'rgb_bottom': list(r[0x10:0x13]),
                         'semi_transparent': r[0x0F] != 0, 'scale': size})
    json.dump(manifest, open(os.path.join(dst, 'sprites.json'), 'w'), indent=1)
    print('UI do hub: %d sprites' % len(manifest))


def ringside(re_dir, out):
    prot = os.path.join(re_dir, 'extracted', 'PROT')
    dst = os.path.join(out, 'Textures', 'Ringside')
    os.makedirs(dst, exist_ok=True)
    for entry, name in (('1221_other5.BIN', 'T_MD_Ringside_Normal'), ('1222_other6.BIN', 'T_MD_Ringside_LowHP')):
        data = open(os.path.join(prot, entry), 'rb').read()
        assert len(data) == 0x28000, entry
        img = Image.new('RGB', (320, 240))
        # As 16 primeiras linhas são enchimento (0x5862 repetido): a imagem é das linhas 16..255
        img.putdata([rgb(c)[:3] for c in struct.unpack_from('<%dH' % (320 * 240), data, 16 * 320 * 2)])
        img.save(os.path.join(dst, name + '.png'))
    print('ringside: 2 stills')


def arena(re_dir, out):
    dst = os.path.join(out, 'Arena')
    os.makedirs(dst, exist_ok=True)
    data = open(os.path.join(re_dir, 'extracted', 'PROT', '1225_other6.BIN'), 'rb').read()
    # Stream: chunks [u24 tamanho][u8 tipo][dados]; tipo 0 = o TMD da arena, tipo 1 = um TIM (não um pack)
    o, tims = 0, 0
    while o + 4 <= len(data):
        size, kind = struct.unpack_from('<I', data, o)[0] & 0xFFFFFF, data[o + 3]
        if size == 0:
            break
        if kind == 0:
            open(os.path.join(dst, 'Arena.tmd'), 'wb').write(data[o + 4:o + 4 + size])
        else:
            open(os.path.join(dst, 'Arena_page%d.tim' % tims), 'wb').write(data[o + 4:o + 4 + size])
            tims += 1
        o += 4 + size
    # As páginas têm várias sub-paletas por linha de CLUT: --all-cluts grava um PNG por paleta
    subprocess.run([os.path.join(re_dir, TOOLS, 'tim.exe'), 'convert-dir', dst, '--out', dst, '--all-cluts'], check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--re', required=True, help='a pasta LegaiaRE (com extracted/, exports/ e tools/)')
    ap.add_argument('--out', required=True, help='onde escrever (fora do repositório)')
    args = ap.parse_args()
    for step in (announcer, sfx, music, hub_ui, ringside, arena, baka):
        step(args.re, args.out)


if __name__ == '__main__':
    main()
