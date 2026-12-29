import argparse
import os
import shutil
import subprocess
import sys

# O console do Windows abre em cp1252 e os emojis das mensagens de status
# levantavam UnicodeEncodeError, escondendo a causa real de uma falha de build.
for _stream in (sys.stdout, sys.stderr):
    try:
        _stream.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass

# --- Configuracao da Engine / caminhos (UE 5.9.0) ---
ENGINE_DIR = r"D:\JOGOS\UE_5.9"

# Raiz do plugin = pasta acima de Extras/, para o script acompanhar a pasta em
# que ele estiver (CODE\5.9\JRPGFramework-public) sem depender de caminho fixo.
PLUGIN_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Pasta de trabalho do build, irma da pasta do plugin (CODE\5.9\Build)
BUILD_ROOT = os.path.join(os.path.dirname(PLUGIN_DIR), "Build")

# Projeto de destino para a copia final do plugin compilado
PROJECT_PLUGINS_DIR = r"D:\JOGOS\PROJETOS UNREAL\5.9\Legaia\Plugins\JRPGFramework"

# O que compilar. O empacotamento do jogo (package_game.py) recompila o plugin a partir do Source/ do
# projeto, entao "editor" ja serve para testar e empacotar; "dev" e "shipping" so conferem se o codigo compila.
TARGETS = {
    "editor": "So o Editor (o mais rapido: testar no editor, em standalone e antes do package)",
    "dev": "So o jogo Development (so confere se compila, nao gera plugin para copiar)",
    "shipping": "So o jogo Shipping (so confere se compila, nao gera plugin para copiar)",
    "all": "Os 3 (confere tudo; usar para distribuir o plugin)",
}
CHECK_ONLY = {"dev": "Development", "shipping": "Shipping"}


def choose_target():
    names = list(TARGETS)
    print("\nO que voce quer compilar?")
    for i, name in enumerate(names, 1):
        print(f"  {i}. {TARGETS[name]}")
    while True:
        answer = input("Escolha de 1 a 4 (ENTER = 1): ").strip() or "1"
        if answer in ("1", "2", "3", "4"):
            return names[int(answer) - 1]
        print("Opcao invalida.")


def run_build(target):
    src_dir = PLUGIN_DIR
    build_dir = BUILD_ROOT
    check_only = target in CHECK_ONLY

    # Pasta temporaria de origem do plugin (dentro de Plugins/, para servir de projeto ao Build.bat)
    temp_root = os.path.join(build_dir, "TempSource")
    temp_source_dir = os.path.join(temp_root, "Plugins", "JRPGFramework")
    
    # Pasta temporaria onde o UAT vai fazer o package
    compilado_temp = os.path.join(build_dir, "compilado_temp")
    
    # Pasta final que o usuario quer (limpa, sem HostProject e pronta para copiar)
    final_output_dir = os.path.join(build_dir, "compilado", "JRPGFramework")
    
    uat_path = os.path.join(ENGINE_DIR, "Engine", "Build", "BatchFiles", "RunUAT.bat")
    
    print("==================================================")
    print("      COMPILADOR DO PLUGIN JRPGFRAMEWORK          ")
    print("==================================================")
    print(f"\n--- COMPILANDO: {TARGETS[target]} ---")
    
    # 1. Limpeza de execucoes anteriores (a conferencia nao gera plugin, entao preserva o ultimo compilado)
    for folder in [temp_root, compilado_temp] + ([] if check_only else [os.path.join(build_dir, "compilado")]):
        if os.path.exists(folder):
            print(f"Limpando pasta antiga: {folder}")
            try:
                shutil.rmtree(folder)
            except Exception as e:
                print(f"Aviso ao deletar {folder}: {e}")
                
    # 2. Copia os arquivos originais para a pasta temporaria de origem
    print(f"\nCopiando arquivos originais do framework...")
    
    def ignore_patterns(path, names):
        # Ignora pastas temporarias, git e builds antigas para manter a copia limpa e rapida.
        # LegaiaStudio e ferramenta de autoria (roda no navegador, fora do jogo) —
        # nao faz sentido empacotar junto. Docs/ FICA: quem usa o plugin precisa
        # dos CSVs para importar as DataTables.
        ignored = []
        for name in names:
            if name in ['.git', 'Binaries', 'Intermediate', 'Saved', 'compilado', '.vs',
                        'HostProject', 'TempSource', 'compilado_temp', 'LegaiaStudio']:
                ignored.append(name)
        return ignored

    try:
        shutil.copytree(src_dir, temp_source_dir, ignore=ignore_patterns)
        print("Copia realizada com sucesso!")
    except Exception as e:
        print(f"Erro ao copiar arquivos para a pasta temporaria de build: {e}")
        return False

    # 3. Executa a compilação
    uplugin_path = os.path.join(temp_source_dir, "JRPGFramework.uplugin")
    cmd = [
        uat_path,
        "BuildPlugin",
        f"-Plugin={uplugin_path}",
        f"-Package={compilado_temp}",
        # -Rocket era workaround do ArgumentNullException do BuildPlugin na 5.3.2.
        # Na 5.8 o UAT nao le mais esse parametro e o bug nao existe, entao saiu.
        "-nocompileuat"
    ]
    if target == "editor":
        cmd.append("-NoTargetPlatforms")
    elif check_only:
        # O BuildPlugin sempre compila Development e Shipping juntos; para um so, chama o UBT como ele chama.
        host_project = os.path.join(temp_root, "HostProject.uproject")
        with open(host_project, "w", encoding="utf-8") as f:
            f.write('{ "FileVersion": 3, "Plugins": [ { "Name": "JRPGFramework", "Enabled": true } ] }')
        cmd = [
            os.path.join(ENGINE_DIR, "Engine", "Build", "BatchFiles", "Build.bat"),
            "UnrealGame", "Win64", CHECK_ONLY[target],
            f"-Project={host_project}",
            f"-plugin={uplugin_path}",
            "-noubtmakefiles", "-nohotreload"
        ]

    print(f"\nExecutando comando:\n{' '.join(cmd)}\n")
    
    try:
        process = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding='utf-8',
            errors='replace'
        )
        
        while True:
            output = process.stdout.readline()
            if output == '' and process.poll() is not None:
                break
            if output:
                try:
                    print(output.strip())
                except UnicodeEncodeError:
                    print(output.encode('ascii', errors='replace').decode('ascii').strip())
                
        rc = process.poll()
        if rc == 0 and check_only:
            shutil.rmtree(temp_root, ignore_errors=True)
            print(f"\n✅ O plugin compila em {CHECK_ONLY[target]}.")
            return True
        elif rc == 0:
            print("\nOrganizando arquivos finais na pasta correta...")
            # Copia os arquivos compilados da pasta temporaria para a pasta final limpa
            os.makedirs(final_output_dir, exist_ok=True)
            
            # Copia apenas o que importa (ignorando HostProject se o UAT tiver deixado lá)
            for item in os.listdir(compilado_temp):
                s = os.path.join(compilado_temp, item)
                d = os.path.join(final_output_dir, item)
                if item == "HostProject":
                    continue # Ignora completamente a pasta HostProject do UAT
                if os.path.isdir(s):
                    shutil.copytree(s, d)
                else:
                    shutil.copy2(s, d)
            
            # Limpa as pastas temporarias para nao ocupar espaço
            try:
                shutil.rmtree(temp_root)
                shutil.rmtree(compilado_temp)
            except Exception as e:
                pass
                
            print("\n==================================================")
            print("✅ COMPILACAO CONCLUIDA!")
            print(f"📂 {final_output_dir}")
            print("==================================================")
            return True
        else:
            print(f"\n❌ Falha na compilação do plugin. Código de retorno: {rc}")
            return False
            
    except Exception as e:
        err_msg = str(e)
        try:
            print(f"Erro inesperado ao compilar: {err_msg}")
        except UnicodeEncodeError:
            print(f"Erro inesperado ao compilar: {err_msg.encode('ascii', errors='replace').decode('ascii')}")
        return False

def main():
    parser = argparse.ArgumentParser(description="Compila o plugin JRPGFramework.")
    parser.add_argument("--target", choices=list(TARGETS), help="pula o menu e compila so este alvo")
    parser.add_argument("--non-interactive", action="store_true", help="sem perguntas e sem copiar para o projeto (padrao: all)")
    args = parser.parse_args()
    if args.non_interactive:
        sys.exit(0 if run_build(args.target or "all") else 1)

    target = args.target or choose_target()
    while True:
        success = run_build(target)
        if success and target in CHECK_ONLY:
            input("\nPressione [ENTER] para sair...")
            break
        elif success:
            print("\n==================================================")
            print("🎉 BUILD CONCLUIDO COM SUCESSO!")
            print("==================================================")
            
            src_folder = os.path.join(BUILD_ROOT, "compilado", "JRPGFramework")
            dst_folder = PROJECT_PLUGINS_DIR
            
            print(f"\nOrigem:  {src_folder}")
            print(f"Destino: {dst_folder}")
            
            resposta = input("\nDeseja copiar o plugin para a pasta do projeto? (S/N): ").strip().lower()
            
            if resposta == 's':
                print("\nCopiando arquivos...")
                try:
                    # A copia so sobrescreve: um .cpp apagado no repo ficava no projeto e quebrava o build do jogo.
                    # So Source/ e limpo; Content/ pode ter assets criados direto no editor.
                    shutil.rmtree(os.path.join(dst_folder, "Source"), ignore_errors=True)
                    for root, dirs, files in os.walk(src_folder):
                        # Intermediate/ nao vai: os .obj do BuildPlugin (com o caminho do HostProject temporario
                        # no simbolo do PCH) se misturavam com os do projeto e o link do jogo dava LNK2011.
                        if root == src_folder and "Intermediate" in dirs:
                            dirs.remove("Intermediate")
                        rel_path = os.path.relpath(root, src_folder)
                        target_dir = os.path.join(dst_folder, rel_path)
                        os.makedirs(target_dir, exist_ok=True)
                        for file in files:
                            src_file = os.path.join(root, file)
                            dst_file = os.path.join(target_dir, file)
                            shutil.copy2(src_file, dst_file)
                    print("✅ Plugin copiado com sucesso para a pasta do projeto!")
                except Exception as e:
                    print(f"❌ Erro ao copiar: {e}")
            else:
                print("\nAbrindo as pastas para copia manual...")
                print("ATENCAO: NAO copie a pasta Intermediate (o empacotamento do jogo falha com LNK2011).")
                os.startfile(src_folder)
                os.startfile(dst_folder)
            
            input("\nPressione [ENTER] para sair...")
            break
        else:
            print("\n==================================================")
            opcao = input("Deseja tentar compilar novamente? (S/N): ").strip().lower()
            if opcao != 's':
                break

if __name__ == "__main__":
    main()
