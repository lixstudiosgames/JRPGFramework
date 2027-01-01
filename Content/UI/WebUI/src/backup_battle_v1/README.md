# Backup: a UI de luta antiga (v1)

O `build_webui.py` não lê esta pasta: só `src/{css,sections,lang,js}`. Para voltar à UI antiga, em `src/`:

1. apagar `css/96_battle.css`, `css/97_battle_hud.css`, `js/95_battle_arts.js`, `js/95_battle_kit.js`, `js/96_battle.js`,
   `js/97_battle_hud.js`, `sections/95_battle.html` e `sections/97_battle_hud.html`;
2. copiar `css/`, `js/` e `sections/` daqui para `src/`;
3. `python Extras/build_webui.py`.

As duas respondem às mesmas chamadas do C++ (`JRPGBattle`, `JRPGBattleHUD`), então não precisa recompilar o plugin.
