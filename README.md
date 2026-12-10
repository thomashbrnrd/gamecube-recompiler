# Path of Radiance — recompilation statique

Projet personnel : recompilateur statique de jeux GameCube (PowerPC Gekko) vers du code natif, avec un
runtime qui remplace la console (rendu moderne via Aurora, son recalculé, manettes via SDL3). Première
cible : *Fire Emblem: Path of Radiance* (version européenne `GFEP01`), jouable sur Mac (Apple Silicon) ;
deuxième : *Mario Kart: Double Dash!!* (`GM4P01`), en cours.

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
| Fidélité instruction par instruction face à Dolphin | pas encore mesurée | pas encore mesurée |
| État | jouable : image, son, manette, sauvegardes | son (microcode JAudio recalculé) ; image encore noire |
| CPU face à Dolphin | 33 % contre 47,5 % d'un cœur sur la carte du prologue ; 66 s contre 99 s jusqu'à l'écran-titre | — |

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
# Rendering with Aurora (MIT, checkout outside the repository):
cmake -S . -B build/cmake -DAURORA_DIR=<aurora checkout> && cmake --build build/cmake --target ppcrun_native
build/cmake/runtime/ppcrun_native --disc <game.iso> --render
cmake --build build/cmake --target install-app   # ~/Applications/ppcrecomp.app: double-click, choose the disc, play
```

Voir `CLAUDE.md` pour les constats, l'architecture visée et le jalon 1, et `docs/references.md` pour les
projets existants à étudier.
