# Recompilation statique GameCube → macOS

Projet personnel : un recompilateur statique général, qui prend un jeu GameCube (PowerPC Gekko) et en fait un jeu
natif jouable sur Mac (Apple Silicon), avec un runtime qui remplace la console (rendu moderne via Aurora, son
recalculé, manettes via SDL3). But : faire mieux que Dolphin sur les plus gros jeux. Deux jeux de référence, chacun
avec son benchmark (`docs/benchmarks/`) : *Fire Emblem: Path of Radiance* (`GFEP01`, jouable), *Mario Kart: Double
Dash!!* (`GM4P01`, jouable). Hors benchmark : *Mario Power Tennis* (`GOME01`,
un match se joue).

Ce dépôt ne contient et ne contiendra **aucun contenu du jeu**. Il faut fournir son propre dump ; la
traduction du code se fait sur sa machine.

## Indicateurs

Mesurés sur un MacBook M4. « Couverture » : part des mots de code attribués à une fonction découverte ;
le reste est surtout des données au milieu du code.

| | Fire Emblem: Path of Radiance (GFEP01) | Mario Kart: Double Dash!! (GM4P01) |
|---|---|---|
| Fonctions découvertes | 9 422 | 13 496 |
| Couverture du code | 99,74 % | 99,77 % |
| Tables de `switch` résolues | 162 | 301 |
| Sauts indirects non résolus | 2 | 3 |
| Fonctions qui atteignent un mot invalide (données probables) | 14 | 15 |
| Natif identique à l'interpréteur de référence | oui, sur 1,5 M d'accès matériels | oui, sur 300 000 accès matériels |
| Fidélité instruction par instruction face à Dolphin | 139 instructions, 3 552 cas, aucun écart inexpliqué (`tests/test_dolphin.cpp` liste les écarts connus) | idem (sémantique commune) |
| État | jouable : image, son, manette, sauvegardes | jouable : course complète à la manette, image et son |
| Instructions par image face à Dolphin (`docs/benchmarks/`, 2026-12-24) | carte : 16,1 M contre 43,0 M | titre : 5,0 M contre 7,3 M ; course : 38,8 M contre 43,3 M |
| Temps CPU à 60 images/s face à Dolphin | carte : 34 % contre 52 % d'un cœur | titre : 21 % contre 23 % ; course : 48 % contre 39 % (Dolphin devant) |

Huit autres jeux démarrent, à des degrés divers : `docs/compatibilite.md`. Premier jeu Wii : **Mario Kart Wii** se joue, courses et batailles, avec un peu moins
d'instructions par image que Dolphin (`docs/RMCP01.md`, état de la Wii dans
`docs/wii.md`).

Détails et méthode : `docs/comparaison.md` ; pistes d'optimisation : `docs/optimisations.md`.

## Utilisation
```
python3 tools/extract_dol.py "/chemin/vers/Fire Emblem - Path of Radiance (Europe) (En,Fr,De,Es,It).iso" --out build
```
Produit `build/GFEP01.dol` et `build/dol_report.json` (ignorés par git). Seuls les ISO GameCube bruts
sont gérés ; convertir d'abord les RVZ / NKit / CISO.

Recompilateur (en cours) :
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
cmake --build build/cmake --target install-app   # ~/Applications/ppcrecomp.app: double-click, choose the disc, play
```

Voir `CLAUDE.md` pour les constats, l'architecture visée et le jalon 1, et `docs/references.md` pour les
projets existants à étudier.
