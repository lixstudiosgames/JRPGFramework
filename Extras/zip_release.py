"""Zipa a pasta do jogo para distribuir e confere arquivo por arquivo se nada saiu corrompido.

Abra com dois cliques e arraste para a janela:
    a pasta do jogo    cria a .zip ao lado dela e confere
    um .zip pronto     so confere (o que voce baixou do Drive, por exemplo) e mostra o SHA256

Tambem aceita o caminho direto (ou soltar a pasta em cima do icone do script):
    python Extras/zip_release.py "D:\\Builds\\LegaiaRemake-MuscleDome-v1.0.0" [--out x.zip]
    python Extras/zip_release.py --self-test

O zip so ganha o nome final se passar na conferencia. O que o jogo cria ao rodar (save, log, idioma) fica de fora.
"""
import argparse
import hashlib
import os
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor

RUNTIME_EXT = (".sav", ".localstorage", ".log", ".dmp")


def sha(f):
    return hashlib.file_digest(f, "sha256").hexdigest()


def write_zip(folder, path):
    """Devolve ({nome no zip: sha256 do que foi lido}, [o que ficou de fora])."""
    root = os.path.dirname(folder)
    hashes, skipped = {}, []
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=5) as z:
        for d, dirs, files in os.walk(folder):
            dirs.sort()
            for name in sorted(files):
                full = os.path.join(d, name)
                rel = os.path.relpath(full, root).replace(os.sep, "/")
                if name.lower().endswith(RUNTIME_EXT) or "/Saved/" in rel:
                    skipped.append(rel)
                    continue
                info = zipfile.ZipInfo.from_file(full, rel, strict_timestamps=False)
                info.compress_type = zipfile.ZIP_DEFLATED
                h = hashlib.sha256()
                with open(full, "rb") as src, z.open(info, "w") as dst:
                    while block := src.read(1 << 20):
                        h.update(block)
                        dst.write(block)
                hashes[rel] = h.hexdigest()
    return hashes, skipped


def check_zip(folder, path, hashes):
    """Extrai tudo de novo e rele a pasta: os dois tem de bater com o que foi lido ao zipar. Devolve os arquivos ruins."""
    def check(rel):
        try:
            with z.open(rel) as f, open(os.path.join(os.path.dirname(folder), rel), "rb") as src:
                return None if sha(f) == sha(src) == hashes[rel] else rel
        except Exception as e:  # CRC, deflate quebrado, arquivo que sumiu: qualquer um reprova o zip
            return f"{rel} ({e})"

    with zipfile.ZipFile(path) as z, ThreadPoolExecutor(4) as pool:
        bad = [] if sorted(z.namelist()) == sorted(hashes) else ["(a lista de arquivos do zip)"]
        return bad + [r for r in pool.map(check, hashes) if r]


def self_test():
    with tempfile.TemporaryDirectory() as tmp:
        folder = os.path.join(tmp, "Jogo")
        os.makedirs(os.path.join(folder, "Saved"))
        for name in ("a.dll", "b.pak", "meu.sav", "Saved/x.txt"):
            with open(os.path.join(folder, name), "wb") as f:
                f.write(os.urandom(50000))
        path = os.path.join(tmp, "j.zip")
        hashes, skipped = write_zip(folder, path)
        assert sorted(hashes) == ["Jogo/a.dll", "Jogo/b.pak"] and len(skipped) == 2
        assert check_zip(folder, path, hashes) == [] and test_zip(path) == 0
        with open(path, "r+b") as f:  # um byte trocado no meio do primeiro arquivo
            f.seek(20000)
            byte = f.read(1)[0]
            f.seek(20000)
            f.write(bytes([byte ^ 0x55]))
        bad = check_zip(folder, path, hashes)
        assert len(bad) == 1 and bad[0].startswith("Jogo/a.dll"), bad
        assert test_zip(path) == 1
    print("self-test OK")
    return 0


def test_zip(path):
    """Confere um zip pronto pelos CRCs de dentro dele, sem precisar da pasta."""
    print(f"Conferindo {path} ...", flush=True)
    try:
        with zipfile.ZipFile(path) as z:
            bad, count = z.testzip(), len(z.namelist())
    except Exception as e:  # download pela metade, deflate quebrado: qualquer um reprova o zip
        bad, count = str(e), 0
    if bad:
        print(f"CORROMPIDO, NAO DISTRIBUA: {bad}")
        return 1
    with open(path, "rb") as f:
        print(f"OK, {count} entradas sem erro\nSHA256 {sha(f)}")
    return 0


def make_zip(folder, out=None):
    folder = os.path.abspath(folder)
    out = os.path.abspath(out or folder + ".zip")
    if os.path.exists(out):
        print(f"FALHOU: {out} ja existe. Apague ou renomeie o antigo e tente de novo.")
        return 1
    part = out + ".part"
    print(f"Zipando {folder} (cerca de 1 minuto) ...", flush=True)
    hashes, skipped = write_zip(folder, part)
    for rel in skipped:
        print(f"  fora do zip: {rel}")
    print(f"Conferindo {len(hashes)} arquivos ...", flush=True)
    bad = check_zip(folder, part, hashes)
    if bad or not hashes:
        print("CORROMPIDO, NAO DISTRIBUA:\n  " + "\n  ".join(bad or ["pasta vazia"]))
        print(f"O zip ruim ficou em {part}. Rode de novo; se repetir, teste a memoria RAM (MemTest86).")
        return 1
    os.rename(part, out)
    with open(out, "rb") as f:
        digest = sha(f)
    print(f"\nOK, pode distribuir: {out}\n{len(hashes)} arquivos, {os.path.getsize(out)} bytes\nSHA256 {digest}")
    print("Depois de subir, baixe o zip e arraste ele aqui: o SHA256 tem que ser o mesmo.")
    return 0


def run(path, out=None):
    if os.path.isdir(path):
        return make_zip(path, out)
    if path.lower().endswith(".zip") and os.path.isfile(path):
        return test_zip(path)
    print(f"FALHOU: nao e uma pasta nem um .zip: {path}")
    return 1


def interactive():
    print("Arraste para ca a PASTA do jogo (cria o zip e confere) ou um ZIP pronto (so confere).")
    code = 0
    while True:
        try:
            path = input("\nArraste e aperte ENTER (vazio fecha): ").strip(" \"'")
        except EOFError:
            return code
        if not path:
            return code
        try:
            code = run(path)
        except Exception:  # disco cheio, arquivo em uso: mostra e deixa tentar de novo
            import traceback
            traceback.print_exc()
            code = 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("path", nargs="?", help="a pasta do jogo, ja com o nome final, ou um .zip para conferir")
    p.add_argument("--out", help="o zip a criar (padrao: <pasta>.zip)")
    p.add_argument("--self-test", action="store_true")
    a = p.parse_args()
    if a.self_test:
        return self_test()
    if not a.path:
        return interactive()
    code = run(a.path, a.out)
    if sys.stdin.isatty():
        input("\nPressione [ENTER] para fechar...")  # solta em cima do icone, a janela some antes de dar para ler
    return code


if __name__ == "__main__":
    sys.exit(main())
