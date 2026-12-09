# Essai de DolRecomp sur GFEP01 (2026-12-09)

DolRecomp `02e27ac` (2026-10-10), cloné hors du dépôt dans `~/dev/_ext/DolRecomp`, compilé sur MacBook M4
(macOS arm64, Apple Clang, CMake 4.5 + Ninja). Backend C seul : le backend LLVM refuse LLVM 23 (exige 19 ou 20).
Ses 20 tests passent.

## Commandes
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
dolrecomp --gamecube --cpu gekko -j10 build/GFEP01.dol build/recomp_c
# compilation de la sortie (test) :
clang -c -O2 -w -I ~/dev/_ext/DolRecomp/src <chunk>.c
```

## Résultats
- Traduction : **0,57 s**, 36 Mo de RAM.
- Décodage : 636 304 instructions, **0 inconnue**. `text[0]` : 723 instructions et 1 645 mots de données
  intégrées ; `text[1]` : 633 931 instructions et 5 mots de données.
- Sortie : 156 fichiers C (un par tranche de 16 Kio de code), **150 Mo** de C.
- Compilation de la sortie avec clang -O2 : les **156 fichiers compilent**, en 69 s (10 cœurs, 475 s CPU),
  pour 28 Mo d'objets.
- Pas de stub repéré dans le code généré. Paired singles et GQR passent par des appels au runtime :
  `psq_l` 2 111, `psq_st` 1 841, `ps_*` environ 3 000, `mtgqr` 71.
- Code auto-modifiant : 109 plages signalées dans `generated_smc.txt`, à examiner. Ce sont
  vraisemblablement surtout des faux positifs : gestionnaires d'exceptions de l'OS, `icbi` / `dcbf` du SDK.

## Comment c'est généré (backend C)
- **Pas de découpage en fonctions** : chaque tranche de 16 Kio est une fonction C. Chaque instruction est
  un label, avec un `switch (ctx->pc)` à l'entrée. La boucle `dolrecomp_run_blocks` rappelle la tranche
  qui correspond à `pc`.
- Sauts indirects (`bctr`, `bctrl`, `blr`) : ils écrivent `ctx->pc` et rendent la main au dispatcher. Les
  tables de saut n'ont donc pas besoin d'être résolues. C'est robuste, mais ça coûte un aller-retour par
  saut indirect.
- Le registre `pc` et le compteur `downcount` sont mis à jour à chaque bloc. Ce code est fait pour
  être fidèle, pas pour aller vite.
- Seule la partie CPU est traduite. GX, audio, DVD, OS (threads, interruptions) et entrées restent à
  fournir par un runtime (ModernGekko ou le nôtre).

## Backend LLVM (LLVM 20.1.8, `brew install llvm@20`)
- Build : `cmake -S . -B build-llvm -G Ninja -DCMAKE_BUILD_TYPE=Release -DDOLRECOMP_ENABLE_LLVM=ON
  -DLLVM_DIR=/opt/homebrew/opt/llvm@20/lib/cmake/llvm`. Ça compile, et 32 tests sur 35 passent.
  - `llvm_pipeline` échoue parce que le test attend un objet ELF, alors que macOS produit du Mach-O : c'est
    une hypothèse du test.
  - `modern_codegen` (forme du type de retour « wide ») et `llvm_codegen` (le wrapper AArch64 « sans
    frontière d'échappement froide ») échouent aussi. La cause n'est pas élucidée : ce peut être une
    différence d'ABI sur macOS arm64, ou un vrai bug.
- Commande : `dolrecomp --gamecube --cpu gekko --backend=llvm --targets host -j10 build/GFEP01.dol build/recomp_llvm`
- Traduction : **9 min 21 s** sur 10 cœurs (4 566 s CPU), pic mémoire d'environ 320 Mo.
- Ici le code **est découpé** en 12 687 régions, à peu près des fonctions. Chaque région donne un objet
  natif **Mach-O arm64** (médiane 6 Ko, le plus gros 612 Ko), et l'ensemble pèse **192 Mo**, soit
  près de 7 fois la sortie C en -O2. S'y ajoutent 612 Mo de bitcode intermédiaire, ce qui fait
  891 Mo sur le disque.
- Repli vers l'interpréteur (`generated_fallbacks.csv`) : uniquement les 1 650 mots de données
  intégrées, **aucune instruction**. Code auto-modifiant : les mêmes 109 plages qu'avec le backend C.
- Rien n'a encore été lié ni exécuté : il faut le runtime (ModernGekko, ou `--runtime recompcore` avec
  notre propre hôte).

## ModernGekko-Template : **le jeu démarre** (2026-12-09)
Template `c2553a9`, ModernGekko `edd460a`, cloné dans `~/dev/_ext/ModernGekko-Template`. Compiler le runtime
et DolRecomp (`make dolrecomp moderngekko`) prend quelques minutes ; ses sources pèsent 900 Mo, car elles
embarquent Dolphin.

Je n'ai pas utilisé `make run` : sa cible `wit` lance `dolrecomp --setup`, qui télécharge un binaire tiers.
C'est inutile pour un disque GameCube. Étapes faites à la main :
```
lib/DolRecomp/build/dolrecomp extract "<iso>" extracted/FE9-GFEP01          # 1,7 s
lib/ModernGekko/build/moderngekko-port build extracted/FE9-GFEP01 --backend c --toolchain clang --output build/modules   # 6 min 08 s
lib/ModernGekko/build/moderngekko-run --game extracted/FE9-GFEP01 --module build/modules/GFEP01/<hash>/gGFEP01_recomp.dylib \
  --user-dir ~/dev/_ext/mg-user --graphics Metal --automation-dir ~/dev/_ext/mg-auto
```
- **Vulkan (le choix par défaut) échoue** sur macOS (« Failed to load Vulkan library », pas de MoltenVK),
  et le programme sort pourtant avec le code 0. **`--graphics Metal` fonctionne** : le moteur Metal de
  Dolphin est compilé dans le binaire, mais `config.ini` n'accepte que Vulkan et OpenGL.
- Ce qu'on observe : l'écran Dolby Pro Logic II, puis « File successfully created. » (la carte mémoire est
  créée), puis la vidéo d'introduction. **60 fps, vitesse ×1,0** pendant 1 min 30, aucune erreur.
- Coût : environ **104 % de CPU** (un peu plus d'un cœur), de 180 à 530 Mo de RAM. La comparaison avec
  Dolphin sur la même séquence n'est pas encore faite.
- Défaut visible : la vidéo d'intro (THP) affiche des **rayures horizontales régulières**, sans doute un
  problème d'entrelacement ou de copie XFB. À comparer avec Dolphin.
- Protocole d'automatisation (`--automation-dir`) : le runtime écrit un `status.txt` (fps, vitesse,
  images) et lit des fichiers de commande dans `commands/` (`command=screenshot` + `path=…`, entrées
  manette, lecture et écriture mémoire, sauvegardes d'état). C'est utile pour les tests automatiques et la
  comparaison avec Dolphin.
- Résolution : `config.ini` → `resolution=` accepte 640x528 (natif), 1280x720, 1920x1080 (par défaut),
  2560x1440, 3840x2160, 5120x2880 et 7680x4320. Ce sont des multiples entiers de la résolution interne
  de Dolphin.
- Manette : aucune configuration par défaut (`Config/GCPadNew.ini` au format Dolphin). SDL3 est intégré,
  mais compilé avec `SDL_HIDAPI=OFF` sur macOS. La DualSense passerait alors par GameController.framework,
  et c'est à tester.

## Comparaison avec Dolphin (2026-12-09)
Protocole : 90 s depuis le lancement, **sans aucune interaction** (Dolby, création de la sauvegarde, vidéo
d'intro), Metal, résolution interne ×3 (1920×1080). Mesure du temps CPU total du processus (`ps`). Dossiers
utilisateur neufs dans `~/dev/_ext/`, donc la configuration Dolphin de l'utilisateur n'est pas touchée.
Dolphin 2609 (`/Applications/Dolphin.app`, `-b -v Metal -C GFX.Settings.InternalResolution=3`).
Script : `measure.sh` (scratchpad de la session, pas versionné).

| Configuration | Temps CPU / 90 s | RAM (fin) |
|---|---|---|
| Dolphin, réglages par défaut | 88 s | 180 Mo |
| Port recompilé (C), réglages par défaut | 86 s | 170 Mo |
| Dolphin, `PrecisionFrameTiming=False` | **44 s** | 140 Mo |
| ModernGekko + JIT Dolphin (`MODERNGEKKO_STATICRECOMP=0`), idem | 52 s | 115 Mo |
| Port recompilé (C), idem | **62 s** | 460 Mo |

- Par défaut, les deux programmes **attendent activement** entre deux images : `PrecisionTimer::SleepUntil`
  tourne en boucle sur `yield`. Ça occupe un cœur à 100 % quoi qu'il arrive et masque toute différence. Le
  réglage `Core.PrecisionFrameTiming` est activé par défaut partout sauf sur Android, où Dolphin le
  désactive pour économiser la batterie. **Gain facile : le désactiver divise le CPU par deux.**
- Une fois ce réglage désactivé, **le port recompilé consomme 43 % de CPU de plus que Dolphin**. Le profil
  (`sample`, 10 s) donne deux causes :
  1. **Le code du jeu** : environ 1 900 échantillons pour le port (code généré + dispatch :
     `ModManager::Dispatch`, `IsHostCallAddress`) contre environ 800 pour le JIT ARM64 de Dolphin. Le
     backend C met à jour `pc` et `downcount` à chaque bloc et fait un aller-retour par saut indirect.
     Piste : le backend LLVM.
  2. **L'envoi des commandes à Metal** : 2 534 échantillons (`IOGPUMetalCommandQueue submitCommandBuffers`,
     environ un quart de cœur) contre 14 dans Dolphin. Comme ModernGekko + JIT coûte lui aussi 8 s de plus
     que Dolphin, c'est le runtime qui est en cause, pas le code recompilé. Différence de réglage repérée :
     ModernGekko force `ShaderCompilationMode = AsynchronousUberShaders`. Le lien avec ce coût n'est pas
     prouvé.
- Ces mesures portent sur le temps CPU, pas sur la consommation électrique réelle : la colonne POWER de
  `top` ne fait que recopier le CPU, et `powermetrics` demande sudo.

## Conséquences pour le projet
- La partie CPU du jalon 1 est pratiquement couverte pour ce jeu : DolRecomp avale le DOL sans
  configuration. Le gros du travail est ailleurs : le runtime (GX → Metal/Vulkan, audio, OS en HLE).
- La sortie C demande un compilateur. Pour un outil grand public, il faudrait le backend LLVM (LLVM
  intégré à l'application) ou notre propre génération de code (Cranelift).
- Le backend LLVM produit directement du natif ARM sans compilateur externe, mais 9 minutes de
  traduction au premier lancement, c'est lourd pour un public non technique. Pistes à mesurer :
  `--semantics fast`, `--range-profile` (ne traduire que le code chaud), ou Cranelift.
- Il reste à tester : ModernGekko-Template sur Apple Silicon, pour voir si le jeu démarre.
