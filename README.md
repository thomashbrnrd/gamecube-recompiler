# Path of Radiance — recompilation statique

Projet personnel : recompilation statique de *Fire Emblem: Path of Radiance* (GameCube, version
européenne `GFEP01`) vers du code natif, dans l'esprit des portages issus de décompilation/recompilation.
État actuel : extraction du DOL, décodage et découverte des fonctions ; pas encore de génération de code.

Ce dépôt ne contient et ne contiendra **aucun contenu du jeu**. Il faut fournir son propre dump.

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
