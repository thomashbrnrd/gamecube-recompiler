# Références

Tour des dépôts du 2026-12-25. Seuls les README et des notes techniques ont été lus, pas le code, et **les chiffres cités sont ceux des auteurs**.

**Licences** : notre dépôt n'en a pas encore. GPL et AGPL (KartPad, WiiCompiled, BlueWake, wfc-server…) : s'inspirer des idées, ne pas
copier de code, sauf si l'on passe nous-mêmes en GPL. MIT, Apache, CC0 : réutilisable (MIT, Apache : avec attribution). Sans licence (NativeU) : idées seulement.

## À prendre en priorité

| Idée | Où la voir | Pour nous |
|---|---|---|
| Noms des fonctions de Brawl, module par module | [doldecomp/brawl](https://github.com/doldecomp/brawl) (CC0), `config/RSBE01_02` | même version que le disque de l'utilisateur (empreinte de `sora_scene.rel` vérifiée) |
| Noms des fonctions de Path of Radiance, version EU | [fire-emblem-path-of-radiance-decomp](https://github.com/eduffd/fire-emblem-path-of-radiance-decomp) (CC0), `config/GFEP01` | modding, prompts, 60 images/s |
| Modules `.rel` compilés à une adresse fictive, adresses traduites à l'exécution | [GekkoAOT](https://github.com/ant0-blase/GekkoAOT) (licence à vérifier), `docs/ARCHITECTURE.md` | Brawl (126 modules), aujourd'hui dans l'interpréteur |
| Images intermédiaires : le jeu garde son rythme, le rendu interpole les matrices de chaque tracé | [BlueWake](https://github.com/chrissotraidis/bluewake) (GPL), `docs/PERFORMANCE_OPTIMIZATIONS.md` ; aussi WiiCompiled | 120 Hz, et 60 pour les jeux à 30 |
| Jeu à plusieurs sur le réseau : seuls les appuis circulent, chacun calcule la même partie | [wiiparty-recomp](https://github.com/arelkair/wiiparty-recomp) (GPL), `docs/ONLINE_DESIGN.md` ; salons LAN et Tailscale dans [NSMB Wii](https://github.com/WitherBlitz/NSMB-Wii-Recompilation) | nos parties sont déjà rejouables à l'identique : le plus dur est fait |
| Mario Kart Wii en ligne par Retro WFC | [KartPad](https://github.com/chrissotraidis/kartpad) (GPL), `docs/ONLINE.md` ; voir « Jeu en ligne » dans `docs/wii.md` | leurs pièges connus : déconnexions, réseaux mobiles, identifiants |
| Construire chez l'utilisateur, à partir de son disque | [PadMint](https://github.com/chrissotraidis/padmint) (MIT) | lanceur Mako : recettes par jeu, bibliothèque de jaquettes à la manette |
| Bits du FPSCR et réservations calculés seulement si le jeu les lit | GekkoAOT, `docs/OPTIMIZATIONS.md` | rien à gagner sur le FPSCR : nous ne le tenons pas à jour |

Vérifié et écarté : BlueWake désactive le regroupement de code de clang (« machine outliner »), qui touchait 486 de ses 748 fichiers ; chez nous, environ
2 000 appels par jeu en tout, donc rien à gagner.

## Recompilateurs et portages GameCube / Wii
- WiiCompiled (GPL-3.0) : Mario Kart Wii recompilé pour Windows, Linux et macOS, sur Aurora ; images intermédiaires, vraies Wiimotes en Bluetooth,
  baisse de la musique quand une autre app joue. KartPad en est la version Apple et Android. https://github.com/patchzyy/Wiicompiled
- NativeU (sans licence) : Wii et Wii U vers des apps macOS, une commande par jeu. https://github.com/Kavsta/NativeU
- wii-recomp (GPL-3.0) : jeux Wii vers C, repris par NativeU. https://github.com/Zontex/wii-recomp
- GekkoAOT (licence à vérifier) : GameCube, lanceur Qt, compatibilité large. https://github.com/ant0-blase/GekkoAOT
- BlueWake (GPL-3.0) : The Wind Waker, notes de performances très détaillées. https://github.com/chrissotraidis/bluewake
- DolRecomp : recompilateur statique GameCube/Wii (chargement DOL et REL, décodeur ~236 opcodes). https://github.com/ExpansionPak/DolRecomp
- gcrecomp : recompilateur GameCube vers Rust (alpha). https://lib.rs/crates/gcrecomp-cli
- Wii Party Recomp : moteur Wii réutilisable (recompilation PowerPC et DSP) + dossier par jeu. https://github.com/arelkair/wiiparty-recomp
- Ikaruga (GameCube), recompilation sans symboles : https://github.com/sp00nznet/ikaruga
- The Wind Waker (GameCube), recompilation statique : https://github.com/sp00nznet/ww
- mariokartdd-recomp (MIT) et son runtime gcn-recomp (MIT) : Mario Kart: Double Dash!! (US) recompilé, rendu GX
  maison vers OpenGL, microcode JAudio en HLE. Leurs notes (`docs/graphics.md`, `docs/dev/status.md`) décrivent des
  pièges du GX et du VI rencontrés aussi ici (textures de profondeur, plan proche, faisceau VI). Licence MIT : code
  réutilisable avec attribution. https://github.com/ethannicholas/mariokartdd-recomp ,
  https://github.com/ethannicholas/gcn-recomp
- MH3 Vita : recompilation statique de Monster Hunter Tri vers ARM. https://www.gamebrew.org/wiki/MH3_Vita

## Architecture de référence (autre plateforme)
- XenonRecomp (Xbox 360, PowerPC) : config TOML, limites de fonctions et tables de saut manuelles. https://github.com/hedge-dev/XenonRecomp

## Portage par décompilation
- Mario Kart: Double Dash!! (CC0) : https://github.com/doldecomp/mkdd ; Mario Kart Wii (CC0) : https://github.com/snailspeed3/mkw ; Melee : https://github.com/doldecomp/melee
- Radiant Dawn (version USA, débutant) : https://github.com/Cenzo239/radiant-dawn-decomp
- Dusklight / Dusk (Twilight Princess) : https://github.com/TwilitRealm/dusk — site : https://twilitrealm.dev/

## Outils
- Loader Ghidra GameCube/Wii (Gekko/Broadway, paired singles) : https://github.com/Cuyler36/Ghidra-GameCube-Loader
- FE9 Game Data Patcher (formats `system.cmp`, `FE8Data.bin`) : https://emilybrooks.github.io/fe9patcher
