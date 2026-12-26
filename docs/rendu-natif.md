# Rendu natif : constats et plan (2026-12-09)

Objectif : afficher le jeu avec un moteur de rendu moderne (Metal sur le M4) qui reçoit le flux GX du jeu.
On abandonne l'émulation du GPU façon Dolphin (VideoCommon). Bénéfices attendus : coût CPU et GPU
plus bas, résolution libre, widescreen, textures HD, puis 60 fps.

## Constats
- **Pas de symboles publics** pour Path of Radiance : pas de projet de décompilation, pas de fichier
  `.map` sur le disque.
- SDK GameCube du **10 novembre 2004 (`0x2301`)**, d'après les bannières `<< Dolphin SDK - GX … >>` (OS,
  DVD, VI, PAD, AI, AR, ARQ, DSP, CARD, GX, EXI, SI, THP, GBA). Le moteur 3D du jeu (Intelligent Systems)
  laisse les noms de ses fichiers source : `GActor.c`, `GShape.c`, `GMaterial.c`, `GCamera.c`, `GAnim.c`,
  `Prim2D.c`.
- Écritures directes dans le FIFO GPU (`0xCC008000`), mesurées avec `tools/gx_usage.py` : 3 508 stores,
  répartis dans environ 67 fonctions. Environ 25 sont regroupées vers `0x8022xxxx` (bibliothèque GX du
  SDK). Les autres sont du code du jeu qui envoie ses sommets « en ligne » (`GXPosition3f32` etc. inlinés).
  Conséquence : **intercepter seulement les fonctions GX ne suffit pas**, il faut aussi capter les
  écritures FIFO du code du jeu.
- **Aurora** (`github.com/encounter/aurora`, MIT, C++20, SDL3 + Dawn/WebGPU → Metal) réimplémente le SDK
  (GX, PAD, DVD via nod, CARD, VI, THP, OS en partie). Son GX **écrit un vrai flux FIFO**, qu'un
  `command_processor` décode : registres BP, CP et XF, chargements indexés, tracés. Il gère aussi
  résolution, widescreen, packs de textures et manettes `SDL_Gamepad` (DualSense comprise).
- Ce qu'Aurora ne fait pas avec un flux venant du matériel, car il attend des pointeurs hôte passés par ses
  propres commandes `GX_AURORA_*` :
  - bases des tableaux de sommets (registres CP `0xA0`–`0xAF`) ;
  - adresses de textures et de palettes (registres BP image3 et TLUT) ;
  - `GX_CMD_CALL_DL`, qu'il ignore (« nested ») ;
  - copies EFB et XFB, jetons de synchronisation (draw done, interruptions PE) attendus par l'OS du jeu.

## Architecture proposée
Code du jeu recompilé (DolRecomp)
→ écritures à `0xCC008000` captées par le runtime
→ **adaptateur FIFO → Aurora** (le cœur du travail) :
  - traduction des adresses physiques GameCube en pointeurs dans la RAM émulée ;
  - textures décodées et mises en cache par hash ;
  - display lists suivies récursivement ;
  - copies EFB vers des textures, XFB vers l'écran ;
  - jetons et interruptions renvoyés au jeu
→ `command_processor` d'Aurora → WebGPU → Metal.

Le reste (OS, threads, DVD, audio, manette, carte mémoire) se fait par étapes : d'abord en gardant
ModernGekko, puis en passant par le SDK d'Aurora, ce qui demandera de retrouver les fonctions du SDK dans
le DOL.

## Jalons proposés
1. **Rejouer une image du jeu hors ligne.** Enregistrer une trace FIFO dans Dolphin (Outils → FIFO Player
   → Enregistrer, fichier `.dff`). Un petit outil C++ la relit et la rend avec Aurora. Ça valide
   l'adaptateur (adresses, textures, display lists, copies EFB) sans toucher au CPU ni à l'OS. On peut
   comparer pixel par pixel avec l'image de Dolphin. Le format `.dff` sera relu depuis sa description, sans
   copier de code GPLv2.
2. **Branchement en direct** : le runtime envoie le FIFO du jeu à l'adaptateur à chaque image, et Aurora
   remplace le moteur vidéo de Dolphin.
3. **Runtime maison** : OS, DVD, PAD et CARD via le SDK d'Aurora, après identification des fonctions du
   SDK (comparaison avec dolsdk2004). Ce runtime remplace ModernGekko et sort de la dépendance à Dolphin.
4. Améliorations par jeu : résolution, widescreen, glyphes DualSense, 60 fps.

## Points ouverts
- Dawn : **binaire précompilé retenu** (2026-12-09), `dawn-darwin-arm64` v20260807 publié par l'auteur
  d'Aurora. Aurora `f77492f` est compilé dans `~/dev/_ext/aurora` ; l'exemple `simple` tourne en Metal sur
  le M4.
- Langage : Aurora est en C++, donc le runtime serait en C++ plutôt qu'en Rust/Cranelift (direction
  initiale, non confirmée).
- Licence : le code généré par DolRecomp inclut ses en-têtes runtime (GPL-3.0). Tant qu'on en dépend, le
  port reste GPL. Aurora (MIT) n'ajoute pas de contrainte.
- Le gain réel face à Dolphin n'est pas mesuré : il le sera au jalon 2.

## Branchement en direct (2026-12-09)
Fait sans passer par une trace Dolphin : notre runtime décode déjà le FIFO, et `runtime/render.cpp` transmet
chaque commande à Aurora (`aurora::gx::fifo::write_data`, en-tête interne), listes d'affichage dépliées.
Écarts entre un flux matériel et ce qu'Aurora attend, corrigés dans l'adaptateur :
- bases des tableaux (CP `0xA0`–`0xAF`) → `GX_AURORA_LOAD_ARRAYBASE` (pointeur dans la RAM émulée) ;
- textures → `GX_AURORA_LOAD_TEXOBJ` après l'image3 ou la référence TLUT ; palettes → `GX_AURORA_LOAD_TLUT`,
  les décalages TMEM étant ramenés à ses 20 emplacements ; contenu haché par Aurora (pas d'identifiant) ;
- copies EFB : source, destination et format vers les commandes `GX_AURORA_LOAD_COPY_*` ;
- scissor (BP `0x20`, `0x21`, `0x59`) : le matériel ajoute 342, Aurora attend des coordonnées brutes ;
- viewport : biais 342 au lieu de 340, et plage de profondeur hors de [0, 1] refusée par WebGPU ;
- tracés coplanaires (`GXSetCoPlanar`, genMode bit 19, 2026-12-26) : l'adaptateur retient le dernier triangle tracé sans ce bit (souvent invisible, « cull
  all »), en tire le plan de profondeur et l'envoie par `GX_AURORA_SET_DEPTH_PLANE` (ajoutée à Aurora) ; le shader écrit alors la profondeur du plan pour chaque
  pixel. Remplacer la ligne de profondeur de la projection ne suffit pas : les arrondis diffèrent d'un modèle à l'autre et le sol masque encore les lignes.

Premier écran correct : avertissement santé et sécurité.
