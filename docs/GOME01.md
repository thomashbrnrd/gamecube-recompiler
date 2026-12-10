# Mario Power Tennis (GOME01, USA, Rev 1) : notes de travail

Troisième jeu, commencé le 2026-12-10 (demande de l'utilisateur : « Mario Tennis » ; c'est la seule version sur
sa machine). Dump : `~/roms/wii/Mario Power Tennis (USA) (Rev 1).nkit.iso` (rangé avec les jeux Wii, mais c'est
bien la version GameCube : magie GameCube `C2339F3D`, ID `GOME01`).

## Disque
- Format **NKit** (`NKIT v01` à 0x200) : image GameCube allégée (les données de remplissage sont retirées, 630 Mo
  au lieu de 1,4 Go), mais l'en-tête et la FST restent ceux d'un disque normal et pointent dans le fichier NKit :
  `tools/extract_dol.py` et notre lecteur DVD la lisent comme un ISO brut. 1 302 fichiers.
- DOL à 0x24EC4 (pas aligné comme d'habitude), point d'entrée `0x80003154`. Un second exécutable sur le disque :
  `default.dol` (à examiner).
- Région USA : la console démarre en NTSC (4e lettre `E`).

## Exécutable
- **Une seule section de « code » de 3 Mo (`0x80003100`, 0x2F12A0 octets) qui contient aussi des données**, une
  petite section de données (0xA700) et pas de BSS déclarée. Seuls ~27 % des mots de la section de code sont du
  code atteint (208 937 mots).
- Conséquence corrigée dans le recompilateur (générique) : un départ trouvé dans un « trou » n'est plus retenu si
  son tracé tombe sur un mot invalide (données qui se décodent par hasard). Avant : 12 794 fonctions dont 8 924
  finissant sur du code invalide ; après : 4 228 fonctions, 340 (venant de pointeurs vers des données). Fire Emblem
  et Mario Kart n'y perdent que 12 et 13 départs de trou, couverture inchangée.
- 40 tables de saut, 50 sauts indirects non résolus, 108 boucles d'attente.

## Affichage (2026-12-10)
Avertissement, logo Dolby, logo Camelot (Waluigi en 3D) et écran-titre s'affichent, à 60 images/s. Il a fallu,
dans le runtime (générique, Fire Emblem et Mario Kart inchangés : traces, tests, trajets) :
- **Point d'arrêt du FIFO GX** (`GXEnableBreakPt`, registres CP `0x3C`/`0x3E`, contrôle bits 1 et 5, état bit 4,
  interruption PI `0x800`). Le jeu pose un point d'arrêt à la fin des commandes de chaque image ; son rappel
  (`0x8002A85C`, enregistré par `0x8008E948`) fait avancer la file des images rendues (`0x802B5B3C`, entrées
  « adresse de fin dans le FIFO / numéro d'image ») vers la file d'affichage (`0x802B5BA0`). Le processeur de
  commandes **s'arrête** au point d'arrêt et ne lit que si la lecture est autorisée (bit 0) : le jeu coupe la lecture,
  déplace le point d'arrêt à la fin de l'image suivante, puis la rétablit (`runtime/gx.cpp`, `Gx::drain`).
- **Latence du GPU** : fin de tracé, jetons et point d'arrêt prennent effet 0,5 ms après leur écriture dans le FIFO,
  un par un (50 µs d'écart), et une interruption de jeton ou de fin de tracé attend que la précédente soit
  acquittée. Raison : le gestionnaire de jeton du SDK relit puis réécrit le contrôle du PE (`ori 0x4`), ce qui
  acquitte aussi une fin de tracé déjà levée ; le rappel « draw done » (`0x8002A8D4`, compteur d'images prêtes
  `-31048(r13)`) ne passait plus et le jeu attendait pour toujours (`OSReceiveMessage` sur `0x802B5C04`).
- Lire le registre de jeton du PE fait avancer l'horloge jusqu'au prochain signal du GPU (Fire Emblem l'interroge
  en boucle) ; pas les autres registres (lecture-écriture du contrôle, même raison que ci-dessus).

## Code chargé à l'exécution
Des threads tournent dans du code en `0x806Dxxxx` (au-delà de l'exécutable) : du code décompressé ou chargé pendant
la partie, exécuté par l'interpréteur (lent). Ce serait la majeure partie des 73 % de la section de code non
atteints. Piste : le retrouver (fichier du disque ou bloc compressé du DOL) et le recompiler aussi.

## Outils de diagnostic écrits pour ce jeu
- `ppcrun --dump-ram FICHIER` : la RAM à l'arrêt ; `tools/os_threads.py FICHIER` : les threads de l'OS, leur état,
  la file qu'ils attendent et leur pile d'appels (c'est ainsi qu'on a trouvé chaque blocage).
- `--max-instr N` avec l'interpréteur : pile du jeu à l'arrêt (par exemple dans la boucle `0x80006070` d'un
  `OSPanic`, ou à un saut vers une adresse invalide).
- `tools/capture_window.sh sortie.png PID` : capture la fenêtre d'un processus précis (ne pas prendre la partie de
  l'utilisateur en cours).
