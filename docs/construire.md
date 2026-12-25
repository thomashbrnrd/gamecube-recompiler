# Construire un jeu natif

Le recompilateur, à la main. Pour Mako lui-même : `docs/lanceur.md`.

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

## Lire les mesures

« Image conforme » : part des pixels fixes semblables à ceux de Dolphin (écart d'au plus 16 sur 255 par couleur, en 640×480), en moyenne
sur les écrans de `tests/routes/<ID>/images.txt`. Ce qui est animé est écarté (jamais au même instant des deux côtés) ; le son et le
reste du jeu ne sont pas notés. Les écarts restants sont surtout de fins contours, décalés d'environ un pixel. À refaire par `python3 tools/compare_images.py <ID> --card CARTE --save`, qui met à jour le site et le README.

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
