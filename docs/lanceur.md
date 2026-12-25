# Lanceur Mako

Commencé le 2026-12-25. App dans `launcher/`, séparée du recompilateur : une discussion Claude s'occupe du lanceur, une autre du
recompilateur. Interface en anglais.

```sh
launcher/build.sh             # build/launcher/Mako.app
launcher/register_native.py   # quels jeux partent en natif
open build/launcher/Mako.app  # « --args --windowed » : en fenêtre
launcher/check.sh             # Biome (page) et clang-format (C++) ; --fix corrige
```

- **Architecture** (décidée avec l'utilisateur le 2026-12-25, à la place de SwiftUI) : tout ce qui se voit et s'entend est une page HTML/CSS/JS sans
  bibliothèque (`launcher/web/`), pour Windows, Linux et une mise en ligne plus tard. `main.cpp` (portable, SDL3 et libcurl) lit les disques, télécharge,
  lance les jeux ; `shell.hpp` liste ce qui dépend du système, `shell_mac.mm` le fait pour macOS (WebKit). Un autre système = un autre `shell_*`.
  La page envoie « mot argument », l'app répond par `receive({…})`. Ouverte seule dans un navigateur, la page montre des jeux inventés (`demo`).
- **But** (utilisateur, 2026-12-25) : le Mac branché à la télé, en soirée ou en voyage, et des amis qui ne sont pas techniciens retrouvent leurs jeux
  d'enfance en quelques clics. Pas de réglage à faire, pas de mot technique. Mako reste dans ce dépôt ; thème ES-DE et dépôt séparé écartés pour l'instant.
- **Manettes** : dans le menu, la page les lit (Gamepad API). `main.cpp` (SDL3) donne leur liste et guette le retour au menu, car une page cachée par un
  jeu ne reçoit plus rien.
- **Joueurs J1 à J4** (`players.cpp`) : l'ordre des branchements, ou celui de « Choose Players » (chacun appuie sur un bouton à son tour ; J1 réappuie pour
  finir). Sans manette, le clavier est J1 ; avec des manettes, il ne joue que si quelqu'un appuie sur une touche pendant ce choix, pour ne pas imposer
  un joueur de plus aux jeux solo. Ses touches (`kKeys`) sont au même endroit en QWERTY et en AZERTY.
  - Natif : Mako écrit les sections `ports` et `keyboard` de `ppcrecomp/input.json` (fichier d'Aurora) avant le jeu, et remet « auto » partout après.
    Le fichier créé par Aurora n'active que le port 1 : sans ce passage, une deuxième manette est ignorée.
  - Dolphin : dossier utilisateur `Mako/Dolphin` (`-u`), fait de liens vers celui du joueur (sauvegardes, cache), sauf `Config`, recopié à chaque
    lancement et où seules les manettes changent. Les touches réglées par le joueur pour ce modèle sont gardées, sinon une disposition par défaut.
- **Son** (`web/sound.js`) : musique et bruitages originaux, calculés sur place ; rien de Nintendo. Se coupe pendant un jeu ; réglage « Sound ».
- **Fluidité** : un effet coûteux (fond rayé, flou, ombres) sur un grand élément qui bouge fait perdre des images dans WebKit : calque à part, ou s'en
  passer.

- **Jeux** : `~/roms` et ses sous-dossiers (`.iso`, `.gcm`, `.rvz`, `.wbfs`), ou les dossiers ajoutés (Réglages). Un jeu présent deux fois
  n'apparaît qu'une fois. `disc.cpp` réutilise `recomp/src/disc.cpp` et `runtime/banner.cpp`.
- **Moteur** : natif si `~/Library/Application Support/Mako/Native/<ID>/` contient `game` (le binaire) et un disque qu'il sait lire
  (`disc`, sinon celui de la bibliothèque) ; sinon Dolphin. `register_native.py` y met des liens pour les jeux « Playable » de `docs/games.json` :
  à relancer quand un état change. Le lanceur ne dit pas au joueur quel moteur tourne.
- **Dolphin** : celui de l'utilisateur, avec ses sauvegardes ; quelques réglages passés par `-C`, sans toucher à sa configuration.
- **Vignettes** (`fetchPictures` dans `app.js`) : logo de libretro-thumbnails (GitHub, trouvé par le nom) sur l'illustration de la jaquette de GameTDB (par
  identifiant de disque). Téléchargées une fois dans `~/Library/Application Support/Mako/Art` ; elles appartiennent aux éditeurs : jamais dans le
  dépôt ni dans l'app. L'illustration (`choose_part`) est la hauteur de la jaquette où Vision voit le moins de texte, pour ne pas doubler le logo. Vision en
  série : ses requêtes parallèles s'attendent sans fin. Sans image : bannière du disque, sinon titre.
- **Style** proche du menu de la Wii (demande de l'utilisateur), dessiné par nous, sans logo ni son de Nintendo. Clair par défaut. Barre du bas :
  Réglages à gauche, heure au centre, Quitter à droite ; on y descend depuis la dernière rangée.
- **Retour au menu** : les deux petits boutons du milieu (Create + Options) tenus une seconde, ou L1 + R1 + Start sur une manette qui n'en a
  qu'un ; ⌘Q au clavier. Le jeu reçoit SIGTERM : les deux moteurs se ferment proprement.

## Limites connues

- Pas encore vérifié avec une vraie manette : navigation, retour au menu, carte qui s'allume dans l'écran des manettes. Le choix des joueurs
  est vérifié avec des manettes virtuelles SDL, jusque dans un jeu natif ; côté Dolphin, seulement les fichiers écrits.
- Deux manettes du même modèle dans Dolphin : il ne les distingue que par un numéro d'ordre, qui peut être inversé. Le natif utilise le numéro de série.
- Jeux Wii à la télécommande dans Dolphin : les touches sont celles que le joueur a réglées ; pas de disposition par défaut, ni de clavier.
- Deux écrans : Dolphin rouvre sa fenêtre sur l'écran où elle était la dernière fois (`RenderWindowXPos` sans effet), le natif sur le principal.
- Les sauvegardes du natif et de Dolphin sont séparées : un jeu qui passe de l'un à l'autre repart sans les siennes.
- La batterie des manettes n'est pas donnée par SDL sur macOS : rien ne s'affiche.

## Ensuite

1. Ouvrir chaque jeu sur l'écran où est Mako (la télé), et Dolphin en 4K. Disposition par défaut pour les jeux Wii à la télécommande.
2. Vignettes animées et jingles des disques Wii (`opening.bnr` ; ceux de GameCube n'ont qu'une image fixe de 96×32, sans son).
3. Jeu en ligne : voir `docs/wii.md`.
