# Lanceur Mako

Commencé le 2026-12-25. App dans `launcher/`, séparée du recompilateur : une discussion Claude s'occupe du lanceur, une autre du
recompilateur. Interface en anglais.

```sh
launcher/build.sh             # build/launcher/Mako.app
ditto build/launcher/Mako.app /Applications/Mako.app   # à refaire après chaque construction
launcher/register_native.py   # quels jeux partent en natif
open build/launcher/Mako.app  # « --args --windowed » : en fenêtre
launcher/release.sh           # le fichier à donner aux joueurs : build/launcher/Mako-<version>.dmg (.zip sur Windows)
launcher/check.sh             # Biome (page) et clang-format (C++) ; --fix corrige
```

- **Architecture** (décidée avec l'utilisateur le 2026-12-25, à la place de SwiftUI) : tout ce qui se voit et s'entend est une page HTML/CSS/JS sans
  bibliothèque (`launcher/web/`), pour Windows, Linux et une mise en ligne plus tard. `main.cpp` (portable, SDL3 et libcurl) lit les disques, télécharge,
  lance les jeux ; `shell.hpp` liste ce qui dépend du système, `shell_mac.mm` le fait pour macOS (WebKit), `shell_win.cpp` pour Windows. Un autre système = un autre `shell_*`.
  La page envoie « mot argument », l'app répond par `receive({…})`. Ouverte seule dans un navigateur, la page montre des jeux inventés (`demo`).
- **But** (utilisateur, 2026-12-25) : le Mac branché à la télé, en soirée ou en voyage, et des amis qui ne sont pas techniciens retrouvent leurs jeux
  d'enfance en quelques clics. Pas de réglage à faire, pas de mot technique. Mako reste dans ce dépôt ; thème ES-DE et dépôt séparé écartés pour l'instant.
- **Manettes** : `main.cpp` (SDL3) les lit, dit à la page ce qui est tenu (`held:`) et guette le retour au menu. Seule dans un navigateur, la page
  les lit elle-même (Gamepad API).
- **Lettres Nintendo** (2026-12-25) : une manette dont le bouton du bas est marqué B d'après SDL (Switch Pro, 8BitDo sur « S ») suit ses lettres,
  A à droite, dans le menu, les jeux natifs (section `controllers` d'`input.json`) et Dolphin (sauf touches réglées par le joueur). Dans son autre
  mode, la 8BitDo Pro 2 se présente comme une manette PS4 de Sony (`054c:05c4`) : ses lettres paraissent alors inversées, et Mako n'y peut rien.
- **Joueurs J1 à J4** (`players.cpp`) : l'ordre des branchements, ou celui de « Choose Players » (chacun appuie sur un bouton à son tour ; J1 réappuie pour
  finir avant). Pas de joueur au clavier : essayé puis retiré à la demande de l'utilisateur, chacun a sa manette.
  - Natif : Mako écrit la section `ports` de `ppcrecomp/input.json` (fichier d'Aurora) avant le jeu, et remet « auto » partout après.
    Le fichier créé par Aurora n'active que le port 1 : sans ce passage, une deuxième manette est ignorée.
  - Dolphin : dossier utilisateur `Mako/Dolphin` (`-u`), fait de liens vers celui du joueur (sauvegardes, cache), sauf `Config`, recopié à chaque
    lancement et où seules les manettes changent. Les touches réglées par le joueur pour ce modèle sont gardées, sinon une disposition par défaut.
- **Sauvegardes communes** (`saves.cpp`, 2026-12-26, demande de l'utilisateur) : une seule partie par jeu, que Dolphin ou le jeu recompilé tourne. Avant et après
  chaque jeu natif, `Saves::share` donne la sauvegarde la plus récente à l'autre côté. GameCube : les `.gci` de Dolphin et notre carte mémoire se convertissent dans les
  deux sens ; Wii : le dossier `data` est copié. `Mako/Same Saves/<ID>` garde l'empreinte de la dernière version commune, ce qui dit lequel des deux côtés a changé.
  Une sauvegarde remplacée va dans `Mako/Old Saves/<ID> <date>` ; une carte vide ou abîmée n'en remplace jamais une. Si les deux ont changé (jeu déjà joué des deux
  côtés avant le partage), Mako demande laquelle garder, une seule fois.
- **Son** (`web/sound.js`) : musique et bruitages originaux, calculés sur place ; rien de Nintendo. Se coupe pendant un jeu ; réglage « Sound ».
- **Fluidité** : un effet coûteux (fond rayé, flou, ombres) sur un grand élément qui bouge fait perdre des images dans WebKit : calque à part, ou s'en
  passer.

- **Jeux** : `~/roms` et ses sous-dossiers (`.iso`, `.gcm`, `.rvz`, `.wbfs`), ou les dossiers ajoutés (Réglages). Un jeu présent deux fois
  n'apparaît qu'une fois. `disc.cpp` réutilise `recomp/src/disc.cpp` et `runtime/banner.cpp`.
- **Moteur** (un éclair sur la vignette d'un jeu natif ; « Native » ou « Dolphin » sur son écran) : natif si `~/Library/Application Support/Mako/Native/<ID>/` contient `game` (le binaire) et un disque qu'il sait lire
  (`disc`, sinon celui de la bibliothèque) ; sinon Dolphin. `register_native.py` y met des liens pour les jeux « Playable » de `docs/games.json` :
  à relancer quand un état change. Le lanceur ne dit pas au joueur quel moteur tourne.
- **Dolphin** : celui de l'utilisateur, avec ses sauvegardes ; quelques réglages passés par `-C`, sans toucher à sa configuration.
- **Écran** : chaque jeu s'ouvre sur l'écran où est Mako. Natif : variable `PPC_SCREEN=x,y` (un point de cet écran), lue par `runtime/render.cpp` ; un jeu
  compilé avant l'ignore et s'ouvre sur l'écran principal. Dolphin : place de sa fenêtre écrite dans notre copie de `Qt.ini` (`window_place`).
- **Résolution** : celle de l'écran. Dolphin en « Auto » (`InternalResolution=0`) ; le natif suit la sienne (menu View, gardée dans ses réglages).
- **Vignettes** (`fetchPictures` dans `app.js`) : logo de libretro-thumbnails (GitHub, trouvé par le nom) sur l'illustration de la jaquette de GameTDB (par
  identifiant de disque). Téléchargées une fois dans `~/Library/Application Support/Mako/Art` ; elles appartiennent aux éditeurs : jamais dans le
  dépôt ni dans l'app. L'illustration (`choose_part`) est la hauteur de la jaquette où Vision voit le moins de texte, pour ne pas doubler le logo. Vision en
  série : ses requêtes parallèles s'attendent sans fin. Sans image : bannière du disque, sinon titre.
- **Style** proche du menu de la Wii (demande de l'utilisateur), dessiné par nous, sans logo ni son de Nintendo. Clair par défaut. Barre du bas :
  Réglages à gauche, heure au centre, Quitter à droite ; on y descend depuis la dernière rangée.
- **Menu HOME** : bouton PS / Xbox, ou les deux petits boutons du milieu (Create + Options), ou L1 + R1 + Start, tenus une seconde. Mako apparaît par-dessus le jeu, puis
  le fige (`shell::freeze` : SIGSTOP, `NtSuspendProcess`). « Continue » attend que le bouton soit relâché, sinon le jeu le prendrait pour lui. « Quit Game » le réveille et
  lui demande de se fermer (SIGTERM, WM_CLOSE) ; ⌘Q au clavier. macOS se sert aussi du bouton PS (« Game Overlay »).
- **Sans couture** (`shell::stand`) : `Curtain`, l'image du jeu cache sa fenêtre qui s'ouvre (jusqu'à une seconde après qu'elle remplit l'écran) ou se ferme ; `Over`, le menu HOME ;
  `Behind`, fondu vers le jeu. Sur Mac la fenêtre est transparente ; il faut le mode « accessoire » (sans icône dans le Dock), sinon macOS ne la montre pas par-dessus le plein
  écran d'une autre app. Sur Windows, la page reçoit une photo de l'écran. Si le joueur va vers une autre app pendant la pause, Mako ne reste pas au-dessus.
- **Plein écran de Mako sur Mac** : une fenêtre sans cadre qui couvre l'écran, pas le plein écran de macOS (un bureau à part). Sinon Dolphin s'ouvre en fenêtre :
  macOS quitte ce bureau au moment où Dolphin veut passer en plein écran, et l'oublie. La 0.2.0 a ce défaut.
- **Deux moteurs interchangeables** (demande de l'utilisateur, 2026-12-26) : jeu recompilé ou Dolphin, Mako les traite pareil. Un moteur est un programme sans fenêtre qui :
  1. reçoit `MAKO_SURFACE=<largeur>x<hauteur>@<échelle>` et dessine à cette taille dans un calque partagé (`CAContext`) ;
  2. écrit `surface <numéro>` sur sa sortie, puis `picture` quand le jeu a dessiné sa première image ;
  3. lit lui-même les manettes, dans l'ordre des joueurs donné par Mako ;
  4. supporte d'être figé (SIGSTOP) et repris, enregistre et se ferme sur SIGTERM, et se ferme seul si Mako disparaît.
  Dolphin le fait (branche `mako-engine`), essayé dans Mako le 2026-12-26 (Four Swords, Radiant Dawn) : ouverture, pause, reprise, fermeture, son, appui de bouton,
  moteur fermé si Mako disparaît, message si le moteur plante ; 11,1 M d'instructions par image contre 11,7 M pour Dolphin (écran-titre de Four Swords, 3×, un
  passage). **À livrer dans Mako même** : 10 Mo compressé, sans autre bibliothèque, donc pas de téléchargement à écrire. Avant de publier : décision de
  l'utilisateur sur la licence (GPL, sources à fournir).
  À faire pour les jeux recompilés, côté runtime. Les sauvegardes sont communes (ci-dessus).
- **Cap (utilisateur, 2026-12-26)** : on ne partage que Mako. Mako est le recompilateur ; Dolphin n'est que le secours, pour les jeux pas encore recompilés, et doit s'installer
  tout seul, sans se voir. **Essai concluant sur Mac (2026-12-26)**, hors dépôt (GPL) : `~/dev/_ext/dolphin` (2609) sans interface, plus une plateforme qui dessine dans la
  fenêtre d'un autre programme (`CAContext` chez lui, `CALayerHost` chez nous, API privées d'Apple). 18 Mo et 14 Mo de données, rien à installer. Rustine, fenêtre d'essai et
  droits de signature : `~/dev/_ext/mako-engine/`. Reste : le vrai Mako, les manettes, les performances, les jeux natifs, Windows, le téléchargement, la licence.

## Versions (macOS et Windows, 2026-12-25)

- **Fabrication** : `.github/workflows/mako.yml`, à chaque push qui touche le lanceur : `launcher/release.sh` sur un Mac et un Windows de GitHub (bibliothèques
  par vcpkg, faites pour macOS 15), puis `launcher/windows/try.mjs` essaie Mako sur Windows avec un vrai Dolphin et un mini-disque à nous.
- **Commits conventionnels et semver** : `feat(mako): …` donne 0.X.0, `fix(mako): …` donne 0.0.X (`launcher/cliff.toml`) ; le texte du commit, en anglais, devient
  la note de version. Seuls comptent les commits qui touchent `launcher/`.
- **Publier** (seulement quand l'utilisateur le demande) : `gh workflow run mako.yml -f publish=true`. Rien n'est publié si l'essai Windows échoue. Les noms
  `Mako-Mac.dmg` et `Mako-Windows.zip` ne changent pas : `docs/install.md` y pointe.
- **Guide d'installation** : `docs/install.md`, page du site et « Read Me First » des deux fichiers.
- **Aucun jeu en natif** dans ces versions : la traduction demande encore des outils de développement, tout passe par Dolphin.
- L’essai joue avec une manette PlayStation virtuelle (ViGEm) : le Windows serveur de GitHub n’a pas le pilote des manettes Xbox.
- Ni signature Apple ni signature Windows : les deux systèmes avertissent à la première ouverture.
- **Windows** (`shell_win.cpp`) : page dans WebView2 ; Dolphin cherché dans les dossiers habituels, sinon montré par le joueur ; jonctions à la place des
  liens ; fermeture du jeu par sa fenêtre. Une vraie manette Xbox est reconnue (chez un ami, 2026-12-25) ; pas encore de vrai jeu essayé ; illustrations moins bien cadrées (pas de Vision).

## Limites connues

- **Manette en mode Switch et en filaire, vue mais muette** (2026-12-25) : un navigateur dont une page a lu les manettes (Chrome, ou l'aperçu de l'app
  Claude) lui renvoie sans fin sa prise de contact (`80 02`, ~14 fois par seconde), et elle n'envoie jamais ses boutons, à aucun programme. Trouvé en
  comptant ses messages (que des `81 02`, aucun `30`) et avec `sample` (`IOHIDDeviceSetReport` dans « Gamepad polling thread »).
- Pas encore vérifié avec une vraie manette : navigation, retour au menu, carte qui s'allume dans l'écran des manettes. Le choix des joueurs
  est vérifié avec des manettes virtuelles SDL, jusque dans un jeu natif ; côté Dolphin, seulement les fichiers écrits.
- Deux manettes du même modèle dans Dolphin : il ne les distingue que par un numéro d'ordre, qui peut être inversé. Le natif utilise le numéro de série.
- Jeux Wii à la télécommande dans Dolphin : les touches sont celles que le joueur a réglées ; pas de disposition par défaut.
- Le partage des sauvegardes lit le dossier de fichiers `.gci` (réglage normal de Dolphin), pas une image de carte `.raw`.
- Sauvegardes communes : ne pas jouer au même jeu dans Mako et dans Dolphin en même temps (Dolphin réécrit la sienne en se fermant).
- La batterie des manettes n'est pas donnée par SDL sur macOS : rien ne s'affiche.

## Ensuite

1. Mesurer la fluidité de Dolphin en 4K, machine au calme (pas encore fait). Disposition par défaut pour les jeux Wii à la télécommande.
2. Vignettes animées et jingles des disques Wii (`opening.bnr` ; ceux de GameCube n'ont qu'une image fixe de 96×32, sans son).
3. Jeu en ligne : voir `docs/wii.md`.
