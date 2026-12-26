# Recompilation statique GameCube → natif (macOS)

Contexte pour Claude Code. Échanges en français, code / identifiants / commentaires en anglais (modifiable).

## Objectif
**Cap fixé par l'utilisateur le 2026-12-24** : un recompilateur **général**, qui prend un jeu GameCube et en fait un jeu
jouable sur macOS (et non plus un portage du seul Path of Radiance), **plus performant que Dolphin sur les plus gros
jeux**. **Nom et produit visé (2026-12-25)** : l'utilisateur aime beaucoup le nom **Mako** (dépôt GitHub renommé `mako` le 2026-12-25 ; le dossier local garde son nom) ; installation par Homebrew, voire App Store ; un lanceur très simple, piloté à la manette comme une console (manettes en
direct, ajout d'un disque, jaquettes, clair/sombre). Page d'accueil du site : c'est `docs/README.md`, texte unique en anglais (aussi affiché par GitHub), mis en page par `docs/_layouts/default.html` ; GitHub Pages sert `docs/` avec Jekyll, sans action. L'essayer : `tools/preview_site.sh`. Ensuite la **Wii,
en commençant par Mario Kart Wii** : `docs/wii.md`. Autres jeux essayés : `docs/compatibilite.md` (`tools/try_game.py`), images
comparées et notées face à Dolphin par `tools/compare_images.py <ID> --save`. Page « jeu par jeu » (`docs/games.html`) : ses chiffres viennent de
`docs/games.json`, écrit par `--save` de cet outil et du banc (source unique : la page d’accueil les lit aussi, et `tools/readme.py` en tire les tableaux du README) ; l'état de chaque jeu et sa note s'y changent à la main, puis `python3 tools/readme.py` ; « propre au jeu » vient de `tools/genericity.py --save` (à relancer après tout ajout propre à un jeu) ; tableau triable ; jaquettes affichées par lien depuis GameTDB (demande de l'utilisateur, 2026-12-25), jamais copiées dans le dépôt.
Deux jeux de référence, chacun avec son benchmark à maintenir (`tests/routes/<ID>/bench.txt`,
`tools/bench_dolphin.py <ID>`, résultats versionnés) : Fire Emblem: Path of Radiance (`GFEP01`), Mario Kart: Double
Dash!! (`GM4P01`). Mario Power Tennis (`GOME01`), mesuré aussi depuis le 2026-12-26 : devant Dolphin (38,0 M d'instructions par image contre 45,3). Tant que Dolphin est devant, l'optimisation continue, sauf gros
obstacle.

Recompilateur statique PowerPC (Gekko, compatible Broadway), avec un cœur générique et un **preset par jeu**. Historique :
première cible Path of Radiance (GameCube, EU) ; Radiant Dawn (Wii) et Monster Hunter Tri envisagés plus tard
(portage Vita existant, voir `docs/references.md`).

Buts du port, dans l'ordre d'intérêt : prompts et contrôles propres à la manette connectée, résolution /
widescreen, modding, puis 60 fps si la logique le permet. Depuis le 2026-12-24, faire mieux que Dolphin en
performances est aussi un but (CPU, énergie, GPU à résolution égale).

## Règles non négociables
- **Aucun contenu du jeu dans le dépôt** : pas d'ISO, de DOL, de textures, d'audio, de vidéos. Le
  `.gitignore` les exclut. L'utilisateur fournit son propre dump.
- Le dump local de l'utilisateur est à : `~/roms/gamecube/Fire Emblem - Path of Radiance (Europe) (En,Fr,De,Es,It).iso`
  (ISO GameCube brut, 1 459 978 240 octets). Ne jamais le copier dans le dépôt.
- **Dolphin est GPLv2** : l'utiliser comme référence externe (comparaison, traces). Ne pas recopier son
  code dans ce dépôt sans décision explicite sur la licence.
- Pas de marques ni de logos Nintendo dans le nom ou l'interface du projet lui-même. Exception (décidée le
  2026-12-10) : le titre et la bannière lus sur le disque de l'utilisateur s'affichent pendant la partie, comme les
  bannières de Dolphin, et nomment l'app construite chez lui à partir de son disque (nom et icône de jeu dans
  `/Applications/GameCube`) ; rien n'est distribué.

## Ce que l'on sait du jeu (mesuré avec `tools/extract_dol.py`)
- Disque : `GFEP01`, titre « FIRE EMBLEM GC EU », ISO brut. DOL à `0x20300` dans l'ISO, FST à `0x2d0800`.
- **Un seul exécutable** : aucun `.rel` / `.rso` / second DOL parmi les 4 795 fichiers → pas de code chargé
  dynamiquement.
- DOL : 2 819 232 octets, point d'entrée `0x80003154`. Sections de code : `0x80003100` (0x2500 octets) et
  `0x800056a0` (0x26b140 octets) ≈ 2,43 Mio ≈ **636 304 instructions**. BSS `0x802af6a0`, taille `0xcb394`.
- Comptes d'opcodes bruts (ordres de grandeur, pas un désassemblage) :
  - `mflr r0` 6 674 ; `blr` 10 240 → grosso modo 7 000 à 10 000 fonctions
  - `bctr/bctrl` 2 293 → tables de saut et pointeurs de fonction à résoudre
  - paired singles (opcode 4) 2 809 ; `psq_l/st` 4 246 ; écritures GQR 71 → **les paired singles et la
    quantification sont réellement utilisés**, il faut les implémenter fidèlement
  - arithmétique flottante (59/63) 18 983 ; `sc` 3 (sans doute des faux positifs)
- Assets : 1 208 `.tpl` (textures), 1 132 `.ga`, 822 `.cmp` (archives compressées, format documenté par
  la communauté de modding FE9), 754 `.cms`, 300 `.pak`, 81 `.stm` (~259 Mo, flux audio), 8 `.thp`
  (~622 Mo, vidéos) → il faudra un décodeur THP et un chemin audio. 5 langues (en, fr, de, es, it).

## Architecture visée
1. `tools/` : extraction de l'ISO, analyse (fait : `extract_dol.py`).
2. **Recompilateur** : charge le DOL, découvre les fonctions, résout les sauts indirects, génère le code natif (voir « Décisions »).
   Config par jeu en TOML (limites de fonctions manuelles, tables de saut, hooks, patches).
3. **Runtime** : mémoire big-endian à partir de `0x80000000` (MEM1), contexte PPC, paired singles + GQR,
   OS/SDK en HLE (threads, fichiers, timers), rendu GX sur une API moderne, audio, entrées via SDL
   (type de manette détecté pour choisir les icônes de boutons).
4. **Presets** : `games/<gameid>/` (config, hooks, mappage des contrôles, extraction des assets).
5. **Harnais de comparaison avec Dolphin** (voir ci-dessous).

## Comparaison avec Dolphin (méthode de validation)
Niveaux, du plus fin au plus large :
1. Test instruction par instruction contre l'interpréteur de Dolphin, sur des états aléatoires
   (priorité : paired singles, GQR, XER/CR/FPSCR, arrondis).
2. Test fonction par fonction : enregistrer entrées/sorties dans Dolphin (registres r3-r10, f1-f13,
   mémoire écrite), rejouer sur la version recompilée.
3. Jeu complet depuis une savestate : comparer hashes mémoire, flux de commandes GX et images, trouver
   la **première divergence**.
4. Les traces dynamiques servent aussi à alimenter l'analyse statique (cibles de `bctr/bctrl`, entrées
   de fonctions manquantes).

Limites connues : la couverture d'une trace est celle de ce qui a été joué ; le non-déterminisme (timers,
ordre des threads, RNG, chargements disque) crée de fausses divergences → prévoir un mode déterministe.
**À vérifier** : la build macOS de Dolphin installée (`/Applications/Dolphin.app`) permet-elle de tracer ?
Sinon, compiler une build instrumentée.

## Jalon 1
1. Extraction ISO → DOL et loader (extraction : fait).
2. Recompiler tout le DOL (détection des fonctions, tables de saut).
3. Harnais de trace Dolphin minimal.
4. Runtime minimal jusqu'à l'écran-titre, puis rendu GX, puis manette via SDL.

## Questions ouvertes
- Réutiliser un recompilateur existant (DolRecomp, gcrecomp, moteur de Wii Party Recomp) ou écrire le
  nôtre ? Leur code n'a pas encore été lu, seulement des README.
- Aurora (couche GX du port de Twilight Princess) est-elle réutilisable ?
- ffmpeg sait-il lire les `.thp` du jeu ? À tester.
- Le son passe-t-il par AX/DSP ? À vérifier dans les appels SDK.

## Décisions (2026-12-09)
Retenu avec l'utilisateur :
- **Outil public, accessible aux non-techniciens** : une application, on choisit son disque, on joue. Aucun
  compilateur ni outil de développement requis chez l'utilisateur.
- **Aucun code recompilé ni asset distribué** : la traduction du code se fait sur la machine de l'utilisateur,
  à partir de son propre disque, au premier lancement ; le résultat est mis en cache localement.
  (Ce n'est pas un avis juridique ; le risque côté Nintendo n'est pas nul.)

Direction proposée par Claude, **à confirmer** :
- **Rust** pour le recompilateur, le runtime et le lanceur : un seul binaire multiplateforme, sans compilateur
  externe. Génération de code machine intégrée à l'application ; piste : **Cranelift**. À valider par un
  benchmark (vitesse du code produit, durée de la traduction au premier lancement) avant de s'engager.
- Python réservé à l'outillage et au harnais de comparaison avec Dolphin (ne pas prototyper le recompilateur
  en Python : il serait jeté).
- Envisager une représentation intermédiaire avec un **interpréteur de référence** (tests différentiels contre
  Dolphin) et, si utile, un backend C lisible pour déboguer.
- **Portabilité** : adresses 32 bits, accès mémoire via des macros / fonctions dédiées, pas d'astuces
  d'allocation virtuelle propres au natif → garde la porte ouverte à une cible WebAssembly plus tard.
- Formats de disque à gérer à terme : ISO brut (fait), **RVZ** (format de Dolphin, déjà présent chez
  l'utilisateur), NKit, CISO. Lus par `ppc::Disc` (2026-12-25) : ISO brut, NKit, RVZ (zstd).
- Distribution macOS grand public : prévoir signature et notarisation.
- Rappel : face à Dolphin, le différenciateur est le confort (zéro réglage) et les améliorations par jeu
  (prompts selon la manette, résolution, modding), pas la performance brute.

## Phase 1 — natif sur MacBook M4 (2026-12-09)
Retenu avec l'utilisateur :
- **Objectif immédiat** : faire tourner Path of Radiance **nativement sur son MacBook M4** (macOS arm64),
  avec une **manette PS5 (DualSense) en Bluetooth**.
- Natif d'abord, navigateur plus tard ; pas de refonte des assets.
- **Ordre des objectifs (précisé le 2026-12-09)** : (1) le jeu démarre, en tournant **plus efficacement
  qu'avec Dolphin** sur le M4 (CPU, chaleur, batterie) ; (2) choix de la résolution ; (3) DualSense reconnue.
- **Manette** : détecter le type de manette connecté et afficher les glyphes PlayStation (✕ ○ □ △) à la
  place des icônes GameCube. Le mappage GameCube → DualSense doit piloter l'affichage des prompts.
  Précisé le 2026-12-09 : **modulable**, glyphes d'origine par défaut, glyphes PlayStation seulement quand une
  manette PS5 est branchée ; dans un premier temps, seulement les boutons de droite (A, B, X, Y ↔ ✕ ○ □ △).
  Piste : SDL3 (type de manette, DualSense en Bluetooth), à vérifier sur macOS.

Constats de recherche (README lus, code non audité ; pages mises en cache en sept.-oct. 2026) :
- **DolRecomp** (ExpansionPak) : recompilateur CPU seul, surtout en C (~29 000 lignes C/C++), **GPL-3.0**,
  dernier commit vu le 2026-10-10 (PR externes). Backend C et backend LLVM 19/20 (modules natifs pour
  ModernGekko, avec traitement des paired singles). macOS et Linux supportés.
- **ModernGekko-Template** : assemble DolRecomp + le runtime **ModernGekko** (« Dolphin-derived core for
  video/audio/HLE », **GPL-3.0-or-later**). `make run ISO=...` extrait l'ISO, recompile `main.dol`, compile
  et lance. Manettes : pas d'interface, fichiers `Config/GCPadNew.ini` au format Dolphin à écrire à la main.
  Le support **Apple Silicon n'est pas mentionné** dans le README.
- Précédent rapporté sur GBAtemp : un jeu Wii recompilé sur **macOS Apple Silicon** avec DolRecomp +
  ModernGekko + LLVM 20 + CMake + Ninja + Apple Clang (module ARM64 chargé par le runtime), packagé en .app.
- Autres références GameCube : Metal Gear Solid: The Twin Snakes (DolRecomp → C, runtime SDK écrit de zéro
  sur SDL3 et Vulkan), gcrecomp (Ikaruga, Wind Waker).

Chemin le plus court **proposé, à valider** : réutiliser DolRecomp + ModernGekko pour obtenir Path of
Radiance à l'écran sur le M4, puis décider ce que l'on réécrit soi-même (phase 2 : Rust / Cranelift /
navigateur). Conséquences : (1) le runtime ModernGekko dérive de Dolphin, donc **tout projet qui s'appuie
dessus doit être GPL-compatible** (publication en open source GPL, pas de code propriétaire) ; (2) on
dépend de projets jeunes.

Fait le 2026-12-09 (détails dans `docs/essai-dolrecomp.md`) : DolRecomp (backend C) traduit tout le DOL
en 0,57 s, sans aucune instruction inconnue. Les 150 Mo de C produits compilent avec clang -O2 sur le M4,
en 69 s. Le backend LLVM, avec `llvm@20`, produit 12 687 objets natifs arm64 (192 Mo) en 9 min 21 s,
sans aucune instruction qui retombe sur l'interpréteur. Trois de ses tests échouent sur macOS arm64.
**Avec ModernGekko-Template (`~/dev/_ext/ModernGekko-Template`), le jeu démarre sur le M4** : écran
Dolby, création de la sauvegarde, vidéo d'intro, à 60 fps et environ 1 cœur de CPU. Il faut passer
`--graphics Metal` (Vulkan est absent sur macOS). Défaut à suivre : rayures horizontales sur la vidéo THP.
**Face à Dolphin, le port n'est pas encore plus efficace** : avec l'attente active désactivée
(`Core.PrecisionFrameTiming=False`), il consomme 62 s de CPU sur 90 s contre 44 s pour Dolphin. Causes :
le code C généré est environ 2 fois plus lent que le JIT, et l'envoi des commandes à Metal coûte trop cher
dans le runtime ModernGekko. Détails dans `docs/essai-dolrecomp.md`.

**Décision (2026-12-09) : viser un rendu natif.** Le flux GX du jeu est envoyé à une couche de rendu moderne,
au lieu d'émuler le GPU comme Dolphin. Piste : Aurora (MIT), avec un adaptateur entre le FIFO du jeu et
Aurora. Plan et constats dans `docs/rendu-natif.md` ; premier jalon proposé : rejouer une trace FIFO de
Dolphin.

**Décision (2026-12-09) : recompilateur maison en C++** (`recomp/`, outil `ppcrecomp`), qui remplacera
DolRecomp. Le C++ est choisi pour partager le langage d'Aurora et du runtime ; il remplace la piste
Rust/Cranelift. DolRecomp reste une référence de comparaison tant que le nôtre n'a pas fait ses preuves.
Build : `cmake -S . -B build/cmake -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/cmake`.
État au 2026-12-09 :
- chargeur DOL et décodeur Gekko complet, identique à DolRecomp sur les 636 304 mots (1 650 mots de
  données dans le code) ;
- découverte des fonctions en 0,3 s : 9 422 fonctions (4 815 appelées, 4 511 par pointeur, 95 dans des
  trous), 162 tables de `switch` résolues, 2 sauts indirects dynamiques, 99,74 % du code couvert.

- sémantique de toutes les instructions écrite une fois, en C, dans `ppc/ppc_sem.h` (`ppc_op_<nom>(state,
  mot)`), partagée par l'interpréteur de référence (`ppc/interp.cpp`) et le futur code généré ; état et accès
  mémoire big-endian dans `ppc/ppc_state.h` ; tests ciblés dans `tests/test_sem.cpp` (`ctest`) ;
- `ppcrun <dol> --disc <iso>` interprète le jeu depuis son point d'entrée (~160 M instructions/s) ;
- émetteur C (`ppcrecomp emit <dol> <dir>`) : une fonction C par fonction du jeu, branchements locaux en
  `goto`, `bl` en appel natif, `blr` en `return`, tables de `switch` en `switch`, le reste via `ppc_call`
  (`ppc/dispatch.cpp`, repli sur l'interpréteur pour le code hors DOL comme le vecteur 0xC00). Jeu entier :
  21 Mo de C en 0,3 s (`-DPPC_GEN_DIR=…` → `ppcrun_native`). Face à DolRecomp, à options égales, compilation
  2 fois moins coûteuse en CPU, code machine 16 % plus gros (voir `docs/comparaison.md`, à tenir à jour à
  chaque étape). Le natif et
  l'interpréteur donnent des traces identiques (accès matériels, registres, RAM) sur tout le démarrage.
  `rfi` est traduit en saut indirect vers SRR0 (l'OS s'en sert pour passer en mode réel et changer de
  thread) ; le code hors DOL ou en adresse physique s'exécute dans l'interpréteur.
- DSP et ARAM (`runtime/dsp.cpp`, d'après YAGCD) : registres, DMA ARAM instantané, courrier `8071FEED` au
  redémarrage du DSP, protocole d'amorçage du microcode (mails `80F3xxxx`, réponse `DCD10000`). Microcode
  AX : chaque liste de commandes (`BABExxxx` puis son adresse) reçoit la réponse `DCD10001`, ce qui fait
  tourner la boucle audio de 5 ms. **Mixage AX en HLE** (`runtime/ax.cpp`, format relevé dans `docs/audio.md`) :
  voix ADPCM/PCM depuis l'ARAM, volumes, bus aux, sortie dans le tampon du DMA audio. **Musique et bruitages validés à l'écoute** par l'utilisateur (2026-12-09).
- DVD (`runtime/dvd.cpp`) : registres DI, lecture (`A8`), identification du lecteur, commandes sans effet ;
  chaque commande se termine 1 ms émulée après son lancement. Au démarrage, comme l'apploader : en-tête du
  disque en 0x80000000, FST en haut de MEM1 (0x80000038/3C, fin de l'arène).
- Audio (AI, dans `runtime/hw.cpp`) : compteur d'échantillons à 32 ou 48 kHz et son interruption ; une
  boucle d'attente qui lit ce compteur n'avance l'horloge que d'un échantillon. DMA audio (AID) : chaque bloc
  dure ce qu'il faut pour le jouer en stéréo 16 bits, puis lève AIDINT (le lecteur THP se cale dessus). Le bit 6
  de l'AICR choisit 32 kHz (trames AX de 160 échantillons). Avec `--render`, chaque bloc part vers SDL3 : **le
  son des vidéos THP est joué** (le lecteur THP le mixe lui-même dans le tampon de sortie) ; écouté par
  l'utilisateur le 2026-12-09 : propre, bonne vitesse.
- Cache verrouillé : DMA entre la RAM et le cache (`DMA_U`/`DMA_L`, instantané), utilisé par le décodeur
  JPEG des vidéos THP.
- Threads et interruptions (décidé le 2026-12-09 : **fibres + points sûrs**) :
  - `runtime/native.cpp` : une fibre (pile native, bascule en assembleur arm64) par thread de l'OS.
    `OSSaveContext` / `OSLoadContext` sont reconnues à leur code ; l'appel à `OSSaveContext` est un point de
    reprise (`setjmp`), `OSLoadContext` exécute le code d'origine puis reprend la fibre (`longjmp`) ou
    démarre un nouveau thread ;
  - points sûrs : têtes des boucles d'attente active (81, détectées : chargements et comparaisons, aucun
    registre porté d'un tour à l'autre) et après chaque `mtmsr`. Pas de point sûr juste après un `rfi` ;
  - `runtime/hw.cpp` : horloge déterministe (+100 ticks par lecture du timebase, +20 par point sûr `mtmsr`, +400 par changement de contexte,
    saut au prochain événement dans une boucle d'attente, sauf si une interruption attend déjà), PI,
    décrémenteur, interruptions VI par trame.
- GX (`runtime/gx.cpp`) : canal d'écriture (0xCC008000) vers le FIFO en RAM par rafales de 32 octets, processeur
  de commandes qui décode le flux dès qu'il arrive (registres CP/XF/BP, listes d'affichage, tailles de sommets
  d'après le descripteur et les formats), moteur de pixels : jetons et « draw done » avec leurs interruptions.
  `PPC_TRACE_GX=1` affiche chaque commande décodée.
- **Application macOS, une par jeu** (2026-12-10) : configurer le build avec `-DPPC_DISC=<iso>` (le disque dont il est
  traduit), puis `cmake --build <build> --target install-app` → `/Applications/GameCube/<titre du disque>.app`
  (`tools/install_app.sh`) ; `--target app` → `<build>/<titre>.app` seulement (`tools/make_app.sh` : le binaire
  exporte titre, ID et icône dessinée de la bannière avec `--export-icon`, `Info.plist` au nom du jeu, identifiant
  `local.ppcrecomp.<ID>`, chemin du disque dans `Contents/Resources/disc.txt`, signature ad hoc). Sans `PPC_DISC` :
  `ppcrecomp.app` avec l'icône générique (`tools/make_icon.swift`). Installées : Fire Emblem (`build/cmake`) et
  Mario Kart (`build/cmake-gm4`). Lancée sans argument (double-clic),
  elle joue : le disque vient de `disc.txt`, sinon des réglages (`disc=`), sinon d'une fenêtre de choix, le DOL est lu sur le disque
  (`Dol::load_from_disc`, le premier argument DOL est devenu facultatif partout), les erreurs s'affichent dans
  une alerte, et un disque d'un autre jeu est refusé (`ppc_gen_entry`). Les bibliothèques Homebrew (SDL3, fmt,
  zstd, 40 d'abseil) sont copiées dans `Contents/Frameworks` par `tools/bundle_libs.py` (références en
  `@rpath`, signatures ad hoc refaites) : vérifié avec `DYLD_PRINT_LIBRARIES`, rien ne vient de Homebrew ;
  45 Mo. Avant toute distribution : joindre les licences (SDL3 zlib, fmt MIT, abseil Apache-2.0, zstd BSD,
  Aurora MIT, Dawn BSD), signature Developer ID et notarisation ; et le code recompilé ne se distribue pas
  (il est produit chez l'utilisateur, à partir de son disque).
- **Barre de menus macOS** (`runtime/menu_mac.mm`) : menu « View » (Resolution : Window Size, Original 640×480,
  ×1.5 = 960×720 HD, ×2.25 = 1440×1080 Full HD, ×3 = 1920×1440, ×4.5 = 2880×2160 4K ; Full Screen ⌃⌘F ;
  Keep 4:3 Aspect Ratio, activé par défaut : bandes noires plutôt qu'étirement, `--stretch` pour l'inverse) et menu « Game » (Speed ×1/×2/×4 ; Button Icons : Match Controller, PlayStation,
  Original). **Interface en anglais** (décidé le 2026-12-10) ; d'autres langues plus tard, pas prioritaire. Les choix sont gardés dans `~/Library/Application Support/ppcrecomp/settings.ini`
  (`runtime/settings.cpp`), sauf la vitesse ; les options de la ligne de commande passent devant. Le jeu
  passe au premier plan au lancement.
- Résolution : `--scale N` (N fois la résolution d'origine 640×480 ; 0, par défaut, = pixels réels de la
  fenêtre, Retina compris), `--window LxH`, `--fullscreen` ; en cours de jeu, commande `scale N` du canal de
  pilotage. Mesuré sur la carte du prologue : le CPU ne change pas (32 à 36 % d'un cœur pour ×1, ×2, ×4 ou
  fenêtre), l'image est nette dès ×2 ; le coût GPU n'est pas mesuré (pas de `powermetrics` sans sudo).
- Rendu, garde-fous : Aurora copie toute l'étendue déclarée d'un tableau de sommets indexé dans un tampon de
  stockage de 8 Mio par image, au premier tracé qui l'utilise après chaque déclaration ou invalidation du cache de
  sommets (`0x48`) ; l'adaptateur déclare donc chaque tableau aussi grand que les indices réellement lus
  (`vertex_layout`, partagé avec le décodeur), l'agrandit au besoin et ne le redéclare pas à la même base avant une
  invalidation. Les tampons d'Aurora sont fixes (au-delà : `abort`) : l'image est coupée avant (3 Mio de flux, 7 Mio
  de tableaux comptés, 20 Mio d'uniformes). Aurora fusionne les tracés consécutifs sans changement d'état : 13 000
  tracés GX d'une course à deux font ~350 appels réels et 0,5 Mo d'uniformes. L'adaptateur compte donc au pire, puis fait
  traiter le flux et demande la vraie taille à Aurora (`recorded_uniforms`) avant de couper. Une coupure repart
  d'un EFB vide : une limite en tracés (8 000, puis une estimation par tracé) vidait les courses de Mario Kart. Les fonctions recompilées appelées depuis l'interpréteur
  (gestionnaires d'interruption) tournent en natif.
- Rendu (`runtime/render.cpp`, `ppcrun_native --render`, build avec `-DAURORA_DIR=~/dev/_ext/aurora`) : le flux
  GX décodé part vers Aurora, qui lit lui-même les registres CP/XF/BP. L'adaptateur ajoute ce qu'un flux
  matériel ne donne pas : pointeurs vers la RAM émulée pour les tableaux de sommets, textures, palettes et
  copies ; scissor et viewport débarrassés du biais matériel de 342 ; plage de profondeur ramenée dans
  [0, 1] (le jeu met near < 0). Une copie vers l'écran termine l'image. **Premier affichage** : l'écran
  d'avertissement santé et sécurité, correct (palettes comprises), ~17 % d'un cœur à ~117 images/s. **La
  vidéo d'intro (THP) est correcte**, sans les rayures du portage ModernGekko. Les adresses physiques sont
  bornées à 24 Mio et non masquées (24 Mio n'est pas une puissance de 2).
- Manette (`runtime/si.cpp`, d'après YAGCD) : interface série, transferts (type `0x00` → manette standard
  `0x09`, origine `0x41`/`0x42`), interrogation une fois par trame. Port 0 toujours branché ; **ports 1 à 3 branchés
  quand une manette de l'hôte les tient** (Aurora donne à chaque nouvelle manette SDL le port libre suivant,
  `controller_present`) ou quand le tube de contrôle les pilote (`p2 …`) : multijoueur local vérifié sur Mario Kart
  (2 joueurs jusqu'à la course, 2026-12-10). Le rapport porte toujours le bit `0x0080` (« use origin »).
  Avec `--render`, l'état vient du module PAD d'Aurora (SDL3) : **la DualSense en Bluetooth fonctionne**
  (✕ = A), elle fait passer l'avertissement et les écrans suivants. Sans rendu, la manette reste au repos.
- Carte mémoire et EXI (`runtime/exi.cpp`, d'après YAGCD) : trois canaux, transferts immédiats et DMA,
  interruptions. Carte en slot A (4 Mbit, 59 blocs) : identification, état (`0x41` = prête et déverrouillée,
  donc pas de déverrouillage par le DSP), lecture, programmation de page, effacement de secteur et de carte ;
  image disque écrite au fil de l'eau. Puce IPL (canal 0, périphérique 1) : SRAM aux sommes de contrôle
  valides (sinon le jeu déclare la carte en erreur), horloge fixe (reproductible), ROM vide (polices et code
  de la console non fournis). **Validé** : formatage, création du fichier « FIREEMBLEM8 », sauvegarde du
  prologue relue après redémarrage. Avec `--render`, carte par défaut dans
  `~/Library/Application Support/ppcrecomp/GFEP01/MemoryCardA.raw` ; sinon `--memcard fichier`.
- Glyphes de manette (`runtime/glyphs.cpp`) : icônes d'origine par défaut ; quand une manette PlayStation
  (PS3/PS4/PS5, détectée par SDL3) est branchée, les icônes de manette suivent la correspondance « Standard »
  d'Aurora : A, B, X, Y → ✕, ○, □, △ ; Z → R1 ; L, R → L2, R2 ; stick principal → stick gauche (L) ; stick C →
  stick droit (R) ; croix → croix ; Start → Options. Elles reviennent à l'origine quand la manette part.
  Deux sources d'icônes : l'atlas (menus, dialogues : « press ✕ », « (L) or ✚ ») et des textures isolées pour
  l'aide de la carte (A 64×64 avec anneau, B, X, Y, Z, Start), remplacées entières (`kWholeIcons`). Vérifié en
  jeu : menus, aide de la carte, dialogues du tutoriel. Mécanisme : l'atlas
  d'icônes du jeu (768×216 C8, repéré par l'empreinte XXH64 qu'utilise Aurora) est décodé depuis la RAM
  émulée, ses cases redessinées par notre code (aucune image copiée), puis enregistré comme remplacement
  Aurora. Données par jeu (empreintes, cases) dans `kAtlases`. `--glyphs auto|playstation|original` (ou le
  menu Jeu) force le choix ; `PPC_DUMP_TEXTURES=1` exporte les textures dans le cache (pour trouver de nouvelles icônes).
  Fenêtre et Dock : titre et bannière du disque (`opening.bnr`, `runtime/banner.cpp`) ; icône du Dock dessinée à
  partir de la bannière (`set_app_icon`). Sans bannière : « ppcrecomp — <ID du jeu> ».
- Démarrage avec l'ISO : init de l'OS, ARAM, AI, DSP, GX, puis le jeu tourne en boucle de rendu (206
  lectures DVD, deux framebuffers alternés à chaque image, 817 M instructions sur 300 000 accès matériels).
  Natif et interpréteur identiques sur ces 300 000 accès.
- `ppcrun` : `--max-mmio`, `--max-instr` (interpréteur, affiche la pile guest), `--dump-at N` (tous les
  registres), `--input TRAME:BOUTONS[:DURÉE],…` (appuis programmés, reproductibles : `0x100` = A, `0x1000` =
  Start), `--wav fichier` (enregistre le son) ; le journal contient l'horloge et les exceptions prises ; `PPC_TRACE_CONTEXTS=1` trace les
  reprises de contexte natives, `PPC_TRACE_GX=1` les commandes GX, `PPC_TRACE_TEX=1` les textures liées, `PPC_TRACE_AX=1` les listes AX. `ppcrecomp waitloops` liste les boucles d’attente.
- **Fidélité face à Dolphin, instruction par instruction** (2026-12-25) : `tools/dolphin_semantics.py` fabrique un petit
  programme GameCube à nous, le fait tourner dans l'interpréteur de Dolphin et relit ses réponses par le port de débogage
  (GDB, 4 s) → `tests/data/semantics.bin` (versionné) ; `tests/test_dolphin.cpp` (`ctest`) y compare notre sémantique, sans
  Dolphin. 139 instructions, 3 552 cas (14 800 essayés), aucun écart hors de la liste en tête du test. Corrigé :
  `fres`, `frsqrte`, `ps_res`, `ps_rsqrte` donnent les estimations de la console (`ppc/estimates.cpp`, droites ajustées
  sur les réponses) et non des valeurs exactes. `--jit` interroge le recompilateur de Dolphin (il s'écarte bien plus : à
  ne pas prendre pour référence). Non couverts : FPSCR (non tenu à jour), arrondi autre qu'au plus proche,
  branchements, instructions système.
- Cadence : avec `--render`, chaque trame vidéo attend le temps réel (`Hardware::pace`) → 60 images/s.
  **Face à Dolphin, son compris (180 s jusqu'à l'écran-titre en musique) : 66 s de CPU contre 99 s**, soit un
  tiers de moins ; **sur la carte du prologue : 33,5 % d'un cœur contre 47,5 % pour Dolphin**, même sauvegarde,
  son compris (détails, commandes Dolphin et limites dans `docs/comparaison.md`).
Optimisations et améliorations à faire : `docs/optimisations.md` (liste classée, à tenir à jour).
`OSLoadContext` est recompilé (son `rfi` final pose seulement PC et MSR) et appelé en natif par
`ppc_load_context` ; plus d'interpréteur sur les changements de thread.
Défauts de rendu connus (2026-12-10) :
- **Corrigé** : carrés bleus ou roses derrière les icônes d'armes. L'atlas d'icônes est lu avec la même palette
  en RGB5A3 (menus) et en RGB565 (ailleurs) ; Aurora indexe les remplacements sur le contenu, pas sur le format
  de palette, donc la copie décodée doit l'être en RGB5A3 (`Atlas::tlut_format`).
- **Pas un défaut** : magenta sur les coins du curseur là où un personnage les cache. C'est l'effet d'origine
  (vérifié par l'utilisateur sur une vidéo de la console) : le curseur est dessiné en blanc avec la 3D (profondeur
  écrite), puis, après la 3D, en couleur de matériau `FF3FFFF0` avec un test de profondeur « différente » sans
  écriture, ce qui ne montre que les parties cachées.
Partie jouée (2026-12-10) : prologue en Normal, premier combat contre Boyd gagné, animations de combat 3D,
phase ennemie, dialogues ; tutoriels quittés par Start → Quit.
Prochaine étape : petites pistes de `docs/optimisations.md` (2b, 6, 7) ; emballage en `.app` ; profiler le thread principal (~23 % d'un cœur sur
l'avertissement, dont une part d'interpréteur : `ppc::execute`). DolRecomp est cloné hors du dépôt, dans `~/dev/_ext/DolRecomp`.

## Performances face à Dolphin (depuis le 2026-12-24)
- Banc : `python3 tools/bench_dolphin.py <ID> --card CARTE [--repeat 3] [--sides ours,dolphin] [--save LIBELLÉ]` ;
  scénario `tests/routes/<ID>/bench.txt`, résultats dans `docs/benchmarks/<ID>.md`. Conditions égales : 3× la
  résolution, fenêtre 1280×960, Metal, muet, 60 Hz (option écrite dans la SRAM de Dolphin). **Toujours comparer les
  captures des deux côtés** (`build/bench/…png`) : un premier banc de Fire Emblem mesurait Dolphin resté dans un menu.
  Il attend une machine calme (une VM ou une compilation fausse tout). Le % de CPU d'un seul passage trompe : macOS
  change de cœurs et de fréquence (Dolphin en course : 30,9 à 39,5 % pour 43 M d'instructions par image). **Indicateur
  principal : les instructions par image** (décidé avec l'utilisateur le 2026-12-24 ; 1 % d'écart entre passages, contre
  4 à 8 % pour le temps CPU et 13 à 27 % pour l'énergie). Contre-épreuve : les cycles par image, sur plusieurs passages.
- **Cœurs rapides** : ne comparer cycles et % de CPU qu'à parts égales (colonne du banc) ; macOS nous met souvent sur les cœurs économes.
- Le banc donne aussi la **régularité** (durée d'image p50, p99, pire), depuis le même journal des deux côtés (`--frame-times`,
  `LogRenderTimeToFile` chez Dolphin).
- Profil d'une scène (~45 s) : `python3 tools/profile_scene.py <ID> <mesure> --card CARTE`. Les instructions par image
  se reproduisent bien ; les millisecondes, non.
- `--mute` : aucun son sorti ; les lancements automatiques l'utilisent. Cartes prêtes :
  `~/Library/Application Support/ppcrecomp/<ID>/test-cards/`.
- Aurora est modifié : `git -C ~/dev/_ext/aurora apply $PWD/patches/aurora.patch` après un nouveau clone.
- Build optimisé : LTO toujours actif ; profil de jeu par `python3 tools/record_profile.py <ID>` (~5 min, règle
  `PPC_PROFILE`), à refaire après un gros changement du code généré. Émetteur : registres locaux dans
  `recomp/src/locals.*`, effets des instructions dans `recomp/src/effects.*` (table unique, testée).
- Dépôt distant **public** : <https://github.com/thomashbrnrd/mako>. L'utilisateur veut des commits et des
  push réguliers, à chaque étape validée (2026-12-24).
- Ce que le code généré exige du compilateur (alias, options de clang) et ce qui a été gagné : `docs/optimisations.md`.

## Deuxième jeu : Mario Kart: Double Dash!! (GM4P01, EU), commencé le 2026-12-10
Dump : `~/roms/gamecube/Mario Kart - Double Dash!! (Europe) (En,Fr,De,Es,It).iso` ; `build/GM4P01.dol`.
- Un seul exécutable (pas de `.rel`) ; 13 496 fonctions, 301 tables de saut, 3 sauts indirects non résolus,
  99,77 % du code couvert ; 60 boucles d'attente.
- Corrigé pour lui (générique) : la région de la console suit le disque (4e lettre de l'ID), le registre vidéo
  démarre comme le laisse le menu de la console (affichage allumé dans le format de la région, interruptions
  d'affichage actives), sinon `VIInit` repasse en NTSC et `VIConfigure` panique (« change mode … forbidden ») ;
  la SRAM active l'option 60 Hz européenne (EuRGB60). Fire Emblem reste identique (traces, 60 images/s).
- **Son (JAudio)** : le microcode des jeux JSystem (empreinte HashEctor `0x2FCDF1EC`, la même pour Zelda Four
  Swords et Pikmin 2) n'est pas AX. Il est reconnu au démarrage du DSP (`Dsp::start_microcode`) et recalculé en HLE :
  protocole dans `runtime/dac.cpp` (commandes par mails, synchro par groupes de 16 voix, accusés `DCD10004`,
  fin de rendu `DCD10005`), mixage dans `runtime/dac_mixer.cpp` (format dans `docs/audio.md`). Les mails du
  DSP passent par une file (`Dsp::send_mail`) ; la boîte aux lettres transmet désormais les mails tels quels
  (forcer le bit 31 cassait les en-têtes de commande). `PPC_TRACE_DAC=1` trace les mails. Enregistré sans
  rendu (`--wav`) : voix, jingles ; **validé à l'écoute par l'utilisateur** (2026-12-10).
- **Image** (2026-12-10) : écran 60 Hz / 50 Hz, Lakitu, puis la vidéo d'ouverture (`Movie/play1.thp`) s'affichent.
  Trois corrections génériques, trouvées avec les notes de mariokartdd-recomp (`docs/references.md`) :
  - **textures de profondeur** (`GXSetZTexture`, BP 0xF4/0xF5, absentes d'Aurora) : JSystem efface le Z en début
    d'image par un quad noir dont la texture contient la profondeur « loin ». Sans elles, tout le reste échouait au
    test de profondeur. L'adaptateur lit le texel d'origine en RAM et l'applique comme profondeur constante (viewport
    de plage nulle pour ce tracé) : exact pour une texture uniforme, approché sinon (`replace_depth`) ;
  - **plan proche** : la console garde un z à un pas flottant au-delà de −w (couches plein écran comme les vidéos) ;
    comme Dolphin, les termes de profondeur de la projection sont multipliés par 1 − 2⁻²³ ;
  - **position du faisceau VI** : le compteur de lignes court sur les deux trames d'une image, le compteur
    horizontal dit la demi-ligne ; sinon `VIGetNextField` voit toujours la même trame et le lecteur THP ne démarre
    jamais une vidéo entrelacée.
  Écran-titre et démos de course (1, 2 et 4 joueurs, circuits variés) corrects depuis la refonte des limites par
  image (voir « Rendu, garde-fous »).
- **Jouable** : l'utilisateur a fait une course complète à la DualSense (2026-12-10), « tout semble très
  fonctionnel ».
- **Manette** : le stick navigue dans les menus ; la croix n'y sert pas, par conception du jeu (vérifié dans le code
  du menu-titre). Adresses, méthode pour nommer les fonctions avec la carte de liaison du disque, et pièges :
  **`docs/GM4P01.md`** (à compléter à chaque trouvaille sur ce jeu).
  Aussi : l'adaptateur applique le masque d'écriture BP (0xFE), comme Aurora. Fire Emblem inchangé (traces, carte).
  Natif et interpréteur identiques sur 300 000 accès.
## Troisième jeu : Mario Power Tennis (GOME01, USA, NKit), commencé le 2026-12-10
Dump : `~/roms/wii/Mario Power Tennis (USA) (Rev 1).nkit.iso` (version GameCube au format NKit, lisible comme un
ISO brut) ; `build/GOME01.dol` ; build `build/cmake-gome` (`-DPPC_DISC=…`). Menus jusqu'au match atteints (2026-12-11) ; détails,
adresses, blocages résolus et outils : **`docs/GOME01.md`**. **Un match se joue** depuis le 2026-12-25 (sommets d'indice 0xFFFF
ignorés) ; court complet depuis le 2026-12-26 (tracés coplanaires). Corrections génériques qu'il a demandées : départs
de « trous » rejetés s'ils tombent sur du code invalide (données dans la section de code), point d'arrêt du FIFO GX
avec arrêt de la lecture, latence du GPU et signaux PE livrés un par un, apploader du disque exécuté au
démarrage, listes AX en mots de 16 bits, et dans le recompilateur l'adresse de retour des sauts sortants (`lr0`).

## Premier jeu Wii : Mario Kart Wii (RMCP01), commencé le 2026-12-25
**Le jeu se joue** : courses jusqu'à l'arrivée, deux joueurs, batailles (image, son, manette GameCube). L'utilisateur a demandé de ne pas s'arrêter tant que le jeu ne tourne pas
correctement. Notes, commandes de construction, pièges et défauts connus : **`docs/RMCP01.md`** ; état de la Wii :
`docs/wii.md`. Disque converti en RVZ par Dolphin dans `build/discs/RMCP01.rvz` (déjà déchiffré : aucune clé chez nous),
build `build/cmake-rmc`, code généré dans `build/gen-rmc` avec `--module` (le jeu est surtout dans un `.rel`).

## Super Smash Bros. Brawl (RSBE01, USA Rev 2), commencé le 2026-12-25
**Un combat se joue** à la manette GameCube, à 60 images/s ; décors et personnages traduits depuis le 2026-12-26 (code chargé en jeu) ; à peu près à égalité avec Dolphin (32,7 M d'instructions par image contre 30,7, selon le combat ; derrière sans limite de vitesse) : **`docs/RSBE01.md`**. Sur manette PlayStation, rond = B et carré = X
dans **tous** les jeux (décidé avec l'utilisateur le 2026-12-25 : pas d'exception pour Smash Bros.). Jeu en ligne, voies
étudiées : `docs/wii.md`. Dépôts dont s'inspirer, et ce que leurs licences permettent : `docs/references.md`.

## Fire Emblem: Radiant Dawn (RFEP01), commencé le 2026-12-25
**Devant Dolphin en jeu** (instructions par image, énergie ; égalité sans limite de vitesse), demande de l'utilisateur atteinte le 2026-12-25. Carte du prologue et combats 3D à la manette GameCube, 60 images/s ;
trajet `RFEP01/fight`, sauvegarde de test et pièges : **`docs/RFEP01.md`** ; mesures : `docs/benchmarks/RFEP01.md`.

## Lanceur (commencé le 2026-12-25)
`launcher/` : grille de jeux à la manette, natif quand un build est prêt, sinon le Dolphin de l'utilisateur. Suivi dans une discussion à part :
**`docs/lanceur.md`** : ne pas y toucher ailleurs que dans cette discussion (demande de l'utilisateur).

## Reprendre le travail (mémo de continuité)
Ce fichier et `docs/*.md` portent tout l'état du projet : les tenir à jour à chaque étape (demande de
l'utilisateur, 2026-12-09), car la conversation peut être supprimée.
**`docs/histoire.md`** garde la progression pour une future vidéo (demande de l'utilisateur, 2026-12-25) : y ajouter chaque étape marquante, impasse ou
erreur instructive, et ranger ses captures hors dépôt (dossier indiqué là).
- Extraire le DOL : `python3 tools/extract_dol.py "<iso>" --out build` → `build/GFEP01.dol`.
- Générer le C puis compiler le natif avec le rendu :
  `build/cmake/recomp/ppcrecomp emit build/GFEP01.dol build/gen`, puis
  `cmake -S . -B build/cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DPPC_GEN_DIR=$PWD/build/gen -DAURORA_DIR=$HOME/dev/_ext/aurora`
  et `cmake --build build/cmake` (Aurora `f77492f`, cloné hors du dépôt).
- Après un changement du recompilateur : `python3 tools/rebuild.py [ID …]` retraduit et reconstruit les jeux (tous : ~12 min ; l'inchangé n'est pas recompilé). Chaque
  traduction garde la version du recompilateur (`recompiler.txt`, empreinte de ses sources, calculée par CMake) : `--check` liste les jeux à refaire, et un jeu traduit
  par une autre version refuse de se construire.
- **Code chargé en cours de partie** : ce que le jeu charge et exécute hors de son programme est retenu en jouant (avec `--render`) dans
  `~/Library/Application Support/ppcrecomp/<ID>/code/`, puis traduit au `rebuild.py <ID>` suivant. Pour un jeu à modules : jouer son trajet, puis le reconstruire (`docs/optimisations.md`).
- **Traces de débogage** : viser une seule image, jamais toute la partie (760 Mo en trois minutes, disque presque plein le 2026-12-26).
- Jouer : `build/cmake/runtime/ppcrun_native build/GFEP01.dol --disc "<iso>" --render` (DualSense : ✕ = A).
- **Sessions de jeu enregistrées** : `python3 tools/play_session.py <ID>` ouvre le jeu pour l'utilisateur et garde tout ce qu'il
  faut pour rejouer sa partie à l'identique (`~/Library/Application Support/ppcrecomp/<ID>/sessions/<date>/`, hors dépôt), avec
  la durée de chaque image. Relecture : `python3 tools/drive.py <session>/route.txt`, ou `ppcrun_native … --replay tape.txt`. Même
  sauvegarde, mêmes appuis, même build = même partie, hasard compris (161 s de son identiques à l'octet près). Un
  changement de l'horloge émulée ou du code généré peut la faire diverger. Façon de travailler voulue par l'utilisateur
  (2026-12-25) : lui faire essayer chaque jeu une dizaine de minutes, puis itérer.
- **Trajets scriptés (à préférer)** : `python3 tools/drive.py tests/routes/<ID>/<trajet>.txt [--out DIR] [--keep]`
  joue un trajet versionné (commandes du tube + `game`, `card`, `capture NOM`) et capture la fenêtre au bon moment
  (commande `mark` du tube, attendue dans le journal). Trajets : `GM4P01/title-menu`, `GM4P01/race-2p`,
  `GFEP01/prologue-map`, `GOME01/match`, `RMCP01/licence`, `RMCP01/race`, `RMCP01/race-2p`,
  `RMCP01/battle`, `RSBE01/fight`, `RMCP01/race-finish` (`autorace` conduit jusqu'à l'arrivée ; `peek` lit la mémoire du jeu). La commande `speed` s'applique dès sa lecture : la placer après une `capture`. Disques et builds : `tools/games.py` (partagé avec les tests). En écrire un nouveau pour
  chaque parcours qu'on refait.
- **Jouer soi-même (agent)** : `--render --speed 4 --control /chemin/ctl` puis écrire des commandes dans le tube
  (`printf 'press a\nwait 240\n' > ctl` ; `press left`, `press a+start 10`, `stick X Y N` (décalages −127…127),
  `wait N`, `speed 1`, `mark TEXTE`, préfixe `p2`…`p4` pour un autre port), et capturer l'écran. En ×4 : ~230 images/s, vsync coupée, son accéléré. Chemin vers le jeu : avertissement →
  vidéo → titre (Start) → carte mémoire absente (A) → « Start anyway? » (gauche puis A).
- **Carte de test** (hors dépôt) : `~/Library/Application Support/ppcrecomp/GFEP01/test-cards/prologue-suspended.raw`
  contient une partie suspendue sur la carte du prologue (Normal, emplacement 2) et la sauvegarde du prologue
  en Facile (emplacement 1). La copier avant usage (le jeu écrit dessus), puis `--memcard copie.raw` et
  `press a` ×4 (avertissement, vidéo, titre, « Resume Chapter ») + `press a` (emplacement) → la carte.
- Voir l'écran sans l'utilisateur : `tools/capture_window.sh sortie.png` (autorisation « Enregistrement de
  l'écran » accordée à l'app Claude). Sans appui, l'avertissement passe seul après ~3 600 images, puis la
  vidéo d'intro démarre.
- Atteindre les menus sans manette : `--input "$(python3 -c "print(','.join(f'{300+90*k}:0x100' for k in range(80)))")"`
  (A toutes les 1,5 s) ; vérifier le son avec `--wav` puis un spectrogramme ffmpeg.
- Déboguer un jeu bloqué : `--dump-ram` + `tools/os_threads.py` (threads, files attendues, piles) ; un arrêt
  natif seul (l'interpréteur passe) : comparer les journaux natif/interpréteur puis `PPC_TRACE_TAIL=N` ; puis
  désassembler (`tools/ppc_dis.py <dol> début fin`) ; voir `docs/GOME01.md`.
- Valider un changement du runtime : `python3 -m unittest discover -s tests/regression -v` (~15 s ; par jeu dont le
  disque et le build existent : natif identique à l'interpréteur sur 300 000 accès, son non muet ; `PPC_ISO_<ID>`,
  `PPC_BUILD_<ID>` pour d'autres chemins ; ajouter un jeu dans `GAMES`) et `ctest --test-dir build/cmake`.
  Rebuilder `ppcrun` **et** `ppcrun_native` de chaque build avant (un interpréteur périmé fait diverger les traces).
- Comparer à chaque étape avec DolRecomp / Dolphin à options égales (`docs/comparaison.md`).
