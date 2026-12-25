# Lanceur Mako

Commencé le 2026-12-25. App SwiftUI dans `launcher/`, séparée du recompilateur : une discussion Claude s'occupe du lanceur, une autre du
recompilateur. Interface en anglais.

```sh
launcher/build.sh             # build/launcher/Mako.app
launcher/register_native.py   # quels jeux partent en natif
open build/launcher/Mako.app  # « --args -windowed YES » : en fenêtre
```

- **Jeux** : `~/roms` et ses sous-dossiers (`.iso`, `.gcm`, `.rvz`, `.wbfs`), ou les dossiers ajoutés (⌘O). Un jeu présent deux fois
  n'apparaît qu'une fois. `disc.cpp` réutilise `recomp/src/disc.cpp` et `runtime/banner.cpp`.
- **Moteur** : natif si `~/Library/Application Support/Mako/Native/<ID>/` contient `game` (le binaire) et un disque qu'il sait lire
  (`disc`, sinon celui de la bibliothèque) ; sinon Dolphin. `register_native.py` y met des liens pour les jeux « Playable » de `docs/games.json` :
  à relancer quand un état change. Le lanceur ne dit pas au joueur quel moteur tourne.
- **Dolphin** : celui de l'utilisateur, avec ses sauvegardes et ses manettes ; trois réglages passés par `-C`, sans toucher à ses fichiers.
- **Vignettes** (`Artwork.swift`) : logo de libretro-thumbnails (GitHub, trouvé par le nom) sur l'illustration de la jaquette de GameTDB (par
  identifiant de disque). Téléchargées une fois dans `~/Library/Application Support/Mako/Art` ; elles appartiennent aux éditeurs : jamais dans le
  dépôt ni dans l'app. L'illustration est la hauteur de la jaquette où Vision voit le moins de texte, pour ne pas doubler le logo. Vision en
  série : ses requêtes parallèles s'attendent sans fin. Sans image : bannière du disque, sinon titre.
- **Style** proche du menu de la Wii (demande de l'utilisateur), dessiné par nous, sans logo ni son de Nintendo. Clair par défaut. Barre du bas :
  Réglages à gauche, heure au centre, Quitter à droite ; on y descend depuis la dernière rangée.
- **Retour au menu** : les deux petits boutons du milieu (Create + Options) tenus une seconde, ou L1 + R1 + Start sur une manette qui n'en a
  qu'un. Le jeu reçoit SIGTERM : les deux moteurs se ferment proprement.

## Limites connues

- Pas encore essayé avec une vraie manette : ni la navigation, ni le retour au menu.
- Deux écrans : Dolphin rouvre sa fenêtre sur l'écran où elle était la dernière fois (`RenderWindowXPos` sans effet), le natif sur le principal.
- Les sauvegardes du natif et de Dolphin sont séparées : un jeu qui passe de l'un à l'autre repart sans les siennes.
- L'écran d'un jeu agrandit une illustration de 430 pixels de large : elle y est floutée exprès.

## Ensuite

1. Vignettes animées et jingles des disques Wii (`opening.bnr` ; ceux de GameCube n'ont qu'une image fixe de 96×32, sans son).
2. Jeu en ligne : voir `docs/wii.md`.
