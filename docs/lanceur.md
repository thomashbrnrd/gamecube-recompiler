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
- **Retour au menu** : les deux petits boutons du milieu (Create + Options) tenus une seconde, ou L1 + R1 + Start sur une manette qui n'en a
  qu'un. Le jeu reçoit SIGTERM : les deux moteurs se ferment proprement.

## Limites connues

- Pas encore essayé avec une vraie manette : ni la navigation, ni le retour au menu.
- Deux écrans : Dolphin rouvre sa fenêtre sur l'écran où elle était la dernière fois (`RenderWindowXPos` sans effet), le natif sur le principal.
- Les sauvegardes du natif et de Dolphin sont séparées : un jeu qui passe de l'un à l'autre repart sans les siennes.
- Un disque Wii n'a que son titre ; les ISO chiffrés et les WBFS prennent le nom du fichier.

## Ensuite

1. Vignettes animées et jingles des disques Wii (`opening.bnr` ; ceux de GameCube n'ont qu'une image fixe de 96×32, sans son).
2. Jeu en ligne : voir `docs/wii.md`.
