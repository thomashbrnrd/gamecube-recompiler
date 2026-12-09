# Références

Liste de départ. Pour la plupart, seuls les README ont été lus : la qualité du code est à évaluer.

## Recompilateurs et portages GameCube / Wii
- DolRecomp : recompilateur statique GameCube/Wii (chargement DOL et REL, décodeur ~236 opcodes). https://github.com/ExpansionPak/DolRecomp
- gcrecomp : recompilateur GameCube vers Rust (alpha). https://lib.rs/crates/gcrecomp-cli
- Wii Party Recomp : moteur Wii réutilisable (recompilation PowerPC et DSP) + dossier par jeu. https://github.com/arelkair/wiiparty-recomp
- Ikaruga (GameCube), recompilation sans symboles : https://github.com/sp00nznet/ikaruga
- The Wind Waker (GameCube), recompilation statique : https://github.com/sp00nznet/ww
- MH3 Vita : recompilation statique de Monster Hunter Tri vers ARM. https://www.gamebrew.org/wiki/MH3_Vita

## Architecture de référence (autre plateforme)
- XenonRecomp (Xbox 360, PowerPC) : config TOML, limites de fonctions et tables de saut manuelles. https://github.com/hedge-dev/XenonRecomp

## Portage par décompilation
- Dusklight / Dusk (Twilight Princess) : https://github.com/TwilitRealm/dusk — site : https://twilitrealm.dev/

## Outils
- Loader Ghidra GameCube/Wii (Gekko/Broadway, paired singles) : https://github.com/Cuyler36/Ghidra-GameCube-Loader
- FE9 Game Data Patcher (formats `system.cmp`, `FE8Data.bin`) : https://emilybrooks.github.io/fe9patcher
