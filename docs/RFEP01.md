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

`python3 tools/bench_dolphin.py RFEP01 --card <sauvegarde> --sides ours,dolphin --repeat 3` : la carte, le combat, puis la carte sans limite de
vitesse. Résultats : `docs/benchmarks/RFEP01.md`. Le 2026-12-25, trois passages, médianes :

| | Nous | Dolphin |
|---|---|---|
| Carte : instructions par image | **25,2 M** | 29,4 M |
| Combat : instructions par image | **25,2 M** | 30,8 M |
| Combat : durée d'image p99 | **18,3 ms** | 20,7 ms |
| Énergie CPU par image, carte / combat | **2,7 / 3,0 mJ** | 5,4 / 5,8 mJ |
| Temps CPU, carte / combat | 37,8 / 37,2 % | **32,6 / 28,7 %** |
| Sans limite : instructions / cycles par image | 29,8 / 8,8 M | 30,3 / 9,0 M (fourchettes qui se recouvrent : égalité ; un passage de Dolphin sur trois avait le curseur ailleurs) |

- **Pourquoi plus de temps CPU et moins d'énergie** : à 60 images/s, macOS nous met surtout sur les cœurs économes, plus lents (environ 24 % du
  temps sur les cœurs rapides, contre 85 % pour Dolphin). Cycles et % de CPU ne se comparent qu'à parts égales de cœurs rapides.
- **Reste le plus gros poste** : le hachage des textures, 17 % du temps actif du fil principal sans limite (chacune relue une fois par image).
- Le banc active la lecture rapide du disque chez Dolphin : sinon il reste 3,5 s sans image avant le combat. Dolphin fait tourner ce jeu
  sur un seul cœur émulé (« SC » dans son titre).
