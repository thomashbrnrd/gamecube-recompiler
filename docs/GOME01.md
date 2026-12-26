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
- Compilé par GCC, pas par CodeWarrior : ses tables de `switch` contiennent des distances. 90 tables, aucun saut indirect non résolu.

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
Le jeu décompresse du code en cours de partie : un gros bloc en `0x80400000` (menus, puis match) et des dizaines de petits modules (personnages, courts) dans
son tas. Compressé sur le disque dans un format du studio, que nous ne lisons pas : le runtime le garde quand le jeu le charge, et il est traduit
ensuite (`runtime/loaded_code.hpp`, `docs/optimisations.md`). Pendant un match, il représentait 80 % des instructions interprétées ; le reste venait des `switch`
de GCC, eux aussi traduits depuis.

## Outils de diagnostic écrits pour ce jeu
- `ppcrun --dump-ram FICHIER` : la RAM à l'arrêt ; `tools/os_threads.py FICHIER` : les threads de l'OS, leur état,
  la file qu'ils attendent et leur pile d'appels (c'est ainsi qu'on a trouvé chaque blocage).
- `--max-instr N` avec l'interpréteur : pile du jeu à l'arrêt (par exemple dans la boucle `0x80006070` d'un
  `OSPanic`, ou à un saut vers une adresse invalide).
- `tools/capture_window.sh sortie.png PID` : capture la fenêtre d'un processus précis (ne pas prendre la partie de
  l'utilisateur en cours).

## Jusqu'au match (2026-12-11)
Avertissement, logo Camelot, titre, formatage de la carte et création du fichier, choix des personnages, du court
et des règles : tout s'enchaîne (A toutes les 4 s). Ce qu'il a fallu de plus (générique) :
- **Recompilateur, sauts sortants** : un saut sans lien hors de la fonction (`bctr` non résolu, branche vers du code
  inconnu, chute en fin de fonction) est confié à l'interpréteur jusqu'au retour de la fonction. L'adresse d'arrêt
  donnée était `s->lr`, que le dernier appel interne avait remplacée par sa propre adresse de retour : l'interpréteur
  rendait la main trop tôt et le code natif repartait dans un état incohérent (ici : appel virtuel vers 0xC00, puis
  exécution de l'en-tête du disque, `0x30310001` = `addic r1,r17,1`, puis saut en 0x8). Chaque fonction garde
  désormais le LR de son entrée (`lr0`, `recomp/src/emit_c.cpp`). Trouvé en comparant natif et interpréteur
  (identiques jusqu'au 898 806ᵉ accès), puis avec `PPC_TRACE_TAIL` (dernières instructions interprétées et appels
  natifs faits depuis l'interpréteur, affichés à l'arrêt).
- **Apploader du disque** exécuté au démarrage (comme l'IPL et Dolphin) ; il place la FST et l'arène lui-même. Il
  appelle `sc` : `rfi` posé en 0x300, 0x800 et 0xC00 avant (le jeu les remplace).
- **Listes AX** : la taille du courrier `BABExxxx` compte des mots de 16 bits (on n'en lisait que la moitié ; la
  commande de sortie, à cheval sur la fin, écrivait 640 octets à une adresse lue au-delà de la liste).
**Un match se joue (2026-12-25)** : arène, services, échanges, points (`tests/routes/GOME01/match.txt`). Le court était
noir parce que l'image était coupée à chaque trame : le jeu complète ses bandes de triangles à taille fixe par des
sommets dont tous les indices valent `0xFFFF`, que la console ignore (indice de position tout à 1). Nous les prenions
pour de vrais indices, d'où des tableaux déclarés à 256 Kio au lieu de 2, et un tampon d'image plein. `Gx::copy_shown`
les retire maintenant au décodage (générique).

**Court complet (2026-12-26)** : les lignes, les ombres et les logos au sol sont des tracés coplanaires, que nous ignorions
(`docs/rendu-natif.md`) ; 97,2 % de l'écran fixe est identique à Dolphin, contre 93,4 %. Coût : 38,5 M d'instructions par image (un passage), contre 38,0. Pour retrouver un tracé fautif : les masquer par groupes pendant que le jeu tourne, et regarder ce qui change.

Service : un appui lance la balle, le second la frappe ~20 trames plus tard. Son du match non écouté.

Outils ajoutés : `PPC_WATCH=adresse` (interpréteur : chaque instruction qui modifie ce mot), `PPC_TRACE_TAIL=N`
(interpréteur et natif : dernières instructions à l'arrêt), registres et pile du jeu affichés à tout arrêt.
