# Mako : vos jeux GameCube et Wii, comme sur une console

**Branchez le Mac à la télé, prenez une manette, choisissez un jeu.** Mako réunit vos jeux GameCube et Wii dans un menu fait pour le canapé :
tout se fait à la manette, sans fenêtre de réglages ni fichier à modifier.

C'est un projet personnel et expérimental, qui doit beaucoup à [Dolphin](https://dolphin-emu.org) ([en savoir plus](#un-projet-personnel-et-un-grand-merci-à-dolphin)).

![Le menu de Mako, ici avec des jeux inventés](docs/images/mako-menu.png)

- **Vos jeux apparaissent tout seuls** : Mako parcourt votre dossier de jeux, puis télécharge jaquettes et logos.
- **Un bouton pour jouer** : le jeu s'ouvre en plein écran, sur l'écran où est Mako, à la résolution de cet écran.
- **Un geste pour revenir au menu** : les deux petits boutons du milieu de la manette, tenus une seconde.
- **Une ambiance de console** : musique et bruitages originaux, mode clair ou sombre.

## Avec une manette PS5

La **DualSense de la PS5** marche en Bluetooth, sans rien configurer. Dans Path of Radiance, les icônes du jeu deviennent ✕ ○ □ △ dès qu'elle est branchée.
Les autres manettes courantes (PS4, 8BitDo…) sont reconnues aussi, sans avoir toutes été essayées.

À plusieurs, « Choose Players » : chacun appuie sur un bouton à son tour, et l'ordre des joueurs 1 à 4 vaut pour tous les jeux.

![L'écran des manettes, avec deux DualSense](docs/images/mako-controllers.png)

## Ce qu'il y a derrière

Mako **traduit** les jeux en programmes natifs pour Mac (Apple Silicon), avant de les lancer. La question technique qui m'intéresse : une traduction à
l'avance (AOT) peut-elle battre l'excellent JIT de Dolphin ? Les mesures sont publiées, qu'elles soient bonnes ou mauvaises. L'approche ne marche encore qu'avec quelques jeux, et pas sans défauts. Quand la version native d'un jeu n'est pas prête, Mako le lance avec Dolphin, s'il est installé.

**[Jeu par jeu](https://thomashbrnrd.github.io/gamecube-recompiler/games.html)** : état, conformité de l'image, mesures à côté de celles de Dolphin.
[Page de présentation](https://thomashbrnrd.github.io/gamecube-recompiler/).

**En développement** : pas encore d'app à télécharger, il faut la construire (ci-dessous). Ce dépôt ne contient et ne contiendra **aucun contenu du
jeu** : il faut fournir son propre dump, et la traduction se fait sur sa machine.

## Un projet personnel, et un grand merci à Dolphin

Mako est un projet **expérimental**, que je fais d'abord pour moi : retrouver mes jeux d'enfance, et apprendre en chemin.

Il est développé **en grande partie avec de l'IA, sous supervision** : je fixe le cap, je tranche et j'essaie les jeux ; l'IA écrit l'essentiel du code.
Des tests automatiques et la comparaison avec Dolphin servent de garde-fous.

J'ai toujours été un grand fan de [Dolphin](https://dolphin-emu.org) et du travail de ses contributeurs. Depuis plus de vingt ans, ils font vivre les jeux
GameCube et Wii avec un soin et une exigence remarquables. Mako leur doit beaucoup : Dolphin est la référence à laquelle je compare chaque image et
chaque mesure, et c'est lui qui lance les jeux que Mako ne sait pas encore traduire. Mako ne cherche pas à le remplacer.

**Merci à toutes celles et ceux qui y ont contribué.** Pour jouer dès aujourd'hui à toute sa ludothèque, c'est Dolphin qu'il faut installer.

## Lancer Mako

Il faut un Mac Apple Silicon, les outils en ligne de commande de Xcode et Homebrew. Les jeux sont cherchés dans `~/roms`, ou dans les dossiers ajoutés
depuis les réglages.
```
brew install sdl3 zstd
launcher/build.sh
open build/launcher/Mako.app
```
Fonctionnement et limites : `docs/lanceur.md`.

## Jeux testés

<!-- games -->
| Jeu | Console | État |
|---|---|---|
| Fire Emblem: Path of Radiance | GameCube | **jouable** : prologue, combats, sauvegardes |
| Mario Kart Wii | Wii | **jouable** : Grand Prix complet, bataille, course à deux ou quatre (manette GameCube) |
| Mario Kart: Double Dash!! | GameCube | **jouable** : course complète, deux joueurs |
| Super Smash Bros. Brawl | Wii | **jouable** : menus et combats (manette GameCube) |
| Asterix & Obelix XXL | GameCube | en jeu : premier niveau |
| Fire Emblem: Radiant Dawn | Wii | en jeu : carte du prologue, combats, sauvegarde (manette GameCube) |
| Gauntlet: Dark Legacy | GameCube | en jeu : première zone |
| Mario Party 6 | GameCube | en jeu : premier plateau |
| Mario Power Tennis | GameCube | en jeu : un match se joue ; une ombre à corriger |
| Super Mario Strikers | GameCube | en jeu : un match |
| Super Smash Bros. Melee | GameCube | en jeu : un combat |
| Zelda: Twilight Princess | GameCube | en jeu : premières scènes |
| Harry Potter and the Goblet of Fire | GameCube | menus : menu principal |
| Monster Hunter Tri | Wii | menus : écran-titre |
| New Super Mario Bros. Wii | Wii | menus : premiers écrans ; attend une télécommande Wii |
| Zelda: Four Swords Adventures | GameCube | menus : création de sauvegarde |
<!-- /games -->

« Menus » : le jeu n'a pas été essayé plus loin. Détails : `docs/compatibilite.md`, et `docs/wii.md` pour la Wii. La Wiimote n'est
pas encore prise en charge : la plupart des autres jeux Wii l'exigent.

## Indicateurs

Mesurés sur un MacBook M4, dans la scène la plus lourde de chaque jeu, à 60 images par seconde. Tout est dans `docs/benchmarks/`.

<!-- measures -->
| Jeu (scène) | Image conforme | Instructions par image (M) | Temps CPU (% d'un cœur) | 99 % des images en moins de (ms) |
|---|---|---|---|---|
| Fire Emblem: Path of Radiance (carte) | 98,0 % (2 écrans) | **15,5** / 42,9 | **38,9** / 44,1 | **17,7** / 17,8 |
| Mario Kart: Double Dash!! (course) | 93,5 % (8 écrans) | **37,8** / 43,2 | 42,5 / **37,9** | **17,3** / 20,2 |
| Mario Kart Wii (course) | 98,3 % (9 écrans) | **42,7** / 44,8 | 43,9 / **42,5** | 17,6 / 17,6 |
| Super Smash Bros. Brawl (combat) | – | 37,3 / **30,1** | 37,7 / **33,7** | **17,5** / 18,6 |
| Fire Emblem: Radiant Dawn (combat) | – | 40,1 / **30,3** | 34,1 / **31,3** | 18,4 / **18,1** |

Mako / Dolphin, le meilleur en gras (le plus bas). Dernière mesure : 25/12/2026.
<!-- /measures -->

« Image conforme » : part des pixels fixes semblables à ceux de Dolphin (écart d'au plus 16 sur 255 par couleur, en 640×480), en moyenne
sur les écrans de `tests/routes/<ID>/images.txt`. Ce qui est animé est écarté (jamais au même instant des deux côtés) ; le son et le
reste du jeu ne sont pas notés. Les écarts restants sont surtout de fins contours, décalés d'environ un pixel. À refaire par `python3 tools/compare_images.py <ID> --card CARTE --save`, qui met à jour le site et ce README.

Le code traduit. « Couverture » : part des mots de code attribués à une fonction découverte ; le reste est surtout des données au milieu du code.

| | Fire Emblem (GFEP01) | Double Dash (GM4P01) | Mario Kart Wii (RMCP01) |
|---|---|---|---|
| Fonctions découvertes | 9 422 | 13 496 | 26 529 |
| Couverture du code | 99,74 % | 99,77 % | 99,55 % |
| Tables de `switch` résolues | 162 | 301 | 251 |
| Sauts indirects non résolus | 2 | 3 | 479 |
| Natif identique à l'interpréteur de référence | 1,5 M d'accès matériels | 300 000 | 300 000 |

La sémantique, commune à tous les jeux, est comparée à Dolphin instruction par instruction : 139 instructions, 3 552 cas, aucun écart inexpliqué
(`tests/test_dolphin.cpp`).

Détails et méthode : `docs/comparaison.md` ; pistes d'optimisation : `docs/optimisations.md`.

## Construire un jeu natif
```
python3 tools/extract_dol.py "/chemin/vers/Fire Emblem - Path of Radiance (Europe) (En,Fr,De,Es,It).iso" --out build
```
Produit `build/GFEP01.dol` et `build/dol_report.json` (ignorés par git). Ce script ne lit que les
ISO bruts ; `ppcrecomp` et `ppcrun` lisent aussi NKit et RVZ. Un disque Wii doit être converti en RVZ par Dolphin (`docs/RMCP01.md`).

Recompilateur :
```
cmake -S . -B build/cmake -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/cmake
build/cmake/recomp/ppcrecomp functions build/GFEP01.dol build/functions.tsv
build/cmake/runtime/ppcrun build/GFEP01.dol --disc <game.iso>         # interpreter, logs hardware accesses
build/cmake/recomp/ppcrecomp emit build/GFEP01.dol build/gen
cmake -S . -B build/cmake -DPPC_GEN_DIR=$PWD/build/gen && cmake --build build/cmake
build/cmake/runtime/ppcrun_native build/GFEP01.dol --disc <game.iso>  # recompiled code, same log format
ctest --test-dir build/cmake                              # semantics tests
python3 tools/record_profile.py GFEP01                    # optional: optimise the build for what a played scene runs
# Rendering with Aurora (MIT, checkout outside the repository):
cmake -S . -B build/cmake -DAURORA_DIR=<aurora checkout> && cmake --build build/cmake --target ppcrun_native
build/cmake/runtime/ppcrun_native --disc <game.iso> --render
cmake --build build/cmake --target install-app   # needs -DPPC_DISC=<game.iso>: an app named after the game
```

Voir `CLAUDE.md` pour les constats, l'architecture visée et le jalon 1, et `docs/references.md` pour les
projets existants à étudier.
