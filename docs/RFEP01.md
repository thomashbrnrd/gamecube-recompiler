# Fire Emblem: Radiant Dawn (RFEP01, Europe)

Un seul exécutable, sans `.rel` : 13 102 fonctions, 881 117 instructions. Se joue à la manette GameCube. Disque converti en RVZ
par Dolphin dans `build/discs/`, build `build/games/RFEP01/cmake` (`python3 tools/try_game.py RFEP01`).

- **Sauvegarde de test** (hors dépôt) : `~/Library/Application Support/ppcrecomp/RFEP01/test-cards/battle`, une sauvegarde
  en combat au premier tour du prologue. Trajet : `tests/routes/RFEP01/fight.txt` (Edward attaque le bandit, en 3D).
- **Démarrage** : le thread de repos (`80006E00`) est une boucle sans sortie ; sans interruption livrée là, le jeu restait figé.
- **Fausses attentes** : `802B30BC`, `802B32FC`, `802B526C` et leurs voisines testent une variable à chaque tour, mais déplacent des
  éléments d'une liste à l'autre. Faire sauter l'horloge là mettait le combat à 30 images/s (`docs/optimisations.md`).
- **Menus** : dans « Battle Save? », « No » est choisi d'office ; Start puis « Quit » passe les vidéos et le tutoriel.

## Face à Dolphin

`python3 tools/bench_dolphin.py RFEP01 --card <sauvegarde> --sides ours,dolphin` : la carte, puis le combat. Résultats dans
`docs/benchmarks/RFEP01.md`. Première mesure, un seul passage, sans profil d'optimisation : **Dolphin est devant** (carte : 29,6 M
d'instructions par image contre 40,8 ; combat : 30,3 contre 40,1). Le banc active la lecture rapide du disque chez Dolphin :
sinon il reste 3,5 s sans image avant le combat. Dolphin fait tourner ce jeu sur un seul cœur émulé (« SC » dans son titre).
