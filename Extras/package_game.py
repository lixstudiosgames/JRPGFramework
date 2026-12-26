"""Empacota o jogo (Win64) cozinhando so os mapas pedidos, sem mexer na lista MapsToCook do projeto.

    python Extras/package_game.py                      # MuscleDome, Development
    python Extras/package_game.py --config Shipping    # para publicar
    python Extras/package_game.py --map /Game/Legaia/Maps/RimElm/RimElm --map /Game/Legaia/Maps/RimElm/MeiHouse

O editor pode ficar aberto, mas salve tudo antes: o cook le o que esta no disco.
"""
import argparse
import os
import subprocess
import sys

ENGINE_DIR = r"D:\JOGOS\UE_5.8"
PROJECT = r"D:\JOGOS\PROJETOS UNREAL\5.8\Legaia\Legaia.uproject"
DEFAULT_MAP = "/Game/Legaia/Maps/MuscleDome/MuscleDome"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--map", action="append", help="mapa a cozinhar (repita para mais de um)")
    p.add_argument("--config", default="Development", choices=["Development", "Shipping"])
    p.add_argument("--out", default=r"D:\Builds\MuscleDome", help="pasta final do pacote")
    a = p.parse_args()

    uat = os.path.join(ENGINE_DIR, "Engine", "Build", "BatchFiles", "RunUAT.bat")
    cmd = [uat, "BuildCookRun", f"-project={PROJECT}", "-platform=Win64", f"-clientconfig={a.config}",
           "-build", "-cook", "-map=" + "+".join(a.map or [DEFAULT_MAP]),
           "-stage", "-pak", "-iostore", "-compressed", "-prereqs", "-package",
           "-archive", f"-archivedirectory={a.out}", "-utf8output"]
    if a.config == "Shipping":
        cmd.append("-nodebuginfo")
    print(" ".join(cmd), flush=True)
    code = subprocess.call(cmd)
    print(f"\n{'OK' if code == 0 else 'FALHOU'} (codigo {code}). Pacote em {os.path.join(a.out, 'Windows')}")
    if code != 0:
        print("Log completo: " + os.path.join(os.environ.get("APPDATA", ""), "Unreal Engine", "AutomationTool", "Logs", "D+JOGOS+UE_5.8", "Log.txt"))
    elif a.config == "Shipping":
        print("Para distribuir: renomeie a pasta e abra o Extras/zip_release.py e arraste ela (zipa e confere se nada corrompeu)")
    return code


if __name__ == "__main__":
    code = 1
    try:
        code = main()
    except Exception:
        import traceback
        traceback.print_exc()
    input("\nPressione [ENTER] para fechar...")  # aberto por duplo clique, a janela some antes de dar para ler
    sys.exit(code)
