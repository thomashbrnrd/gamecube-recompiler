# Optimisations et améliorations (liste vivante)

But : la version jouable la plus économe possible sur le M4 (CPU, chaleur, batterie). On note ici chaque
piste, avec ce qu'elle doit rapporter, ce qu'elle coûte et quand la faire. Mesurer avant et après
(`docs/comparaison.md`, protocole : 90 s depuis le lancement, temps CPU total du processus).

État au 2026-12-09 : **66 s de CPU sur 180 s, contre 99 s pour Dolphin** au mieux de ses réglages, son compris
(séquence : avertissement, vidéo, écran-titre en musique).

## Déjà acquis
- **Pas d'attente active** : les boucles d'attente du jeu sont repérées à la compilation et l'horloge saute au
  prochain événement ; la cadence (`Hardware::pace`) dort avec `sleep_until`. Dolphin, par défaut, tourne en
  boucle entre deux images (`PrecisionFrameTiming`), ce qui lui coûte la moitié de son CPU.
- **Code compilé à l'avance** par clang `-O2`, fonction par fonction : pas de JIT, pas de cache de blocs à
  invalider, pas de compteur de cycles mis à jour à chaque bloc (le backend C de DolRecomp le fait).
- **Rendu natif** : le flux GX va à Aurora (Metal), sans émulation du GPU ni copies EFB émulées pixel à pixel.
- **Threads** : un changement de thread de l'OS est une bascule de pile native (fibre), pas une
  ré-interprétation.

## Profil d'une scène de jeu (2026-12-10)
Carte du prologue, `sample` 10 s à vitesse normale (60 images/s) :
- **Avant** : 29 % d'un cœur ; premier poste, l'interpréteur (`ppc::execute` + `ppc::decode`, ~670
  échantillons). Les interruptions entrent par les vecteurs en mémoire basse (interprétés) et tout le
  gestionnaire suivait dans l'interpréteur, dont l'effet audio du jeu (`f_8026D110`, boucle de 160
  échantillons).
- **Correctif** : l'interpréteur appelle en natif toute fonction recompilée qu'il atteint (`ppc_call`). Après :
  23 % d'un cœur, l'effet audio en natif.
- Restent visibles : l'interpréteur pour `OSLoadContext` (à chaque changement de thread) et les vecteurs ;
  `XXH3` (Aurora hache chaque texture liée) ; `f_800B5028` (code du jeu).

### Après `OSLoadContext` en natif (2026-12-10)
`OSLoadContext` est recompilé avec un `rfi` qui ne fait que poser PC et MSR ; `ppc_load_context` l'appelle en
natif. Traces identiques sur 1,5 million d'accès. Sur la carte du prologue (curseur immobile), le gain ne se
voit pas : ~35 % d'un cœur avant comme après (écart de mesure). Profil `sample` 10 s, échantillons actifs :
code du jeu (`f_800B5028` 91, `f_8026D110` 28), verrous et copies côté Aurora/Dawn (mutex 72, `memmove` 68,
comptage de références Dawn ~60), hachage des textures `XXH3` 58, `gettimeofday` 58 (origine à trouver),
envoi au GPU (IOKit 41), notre émulation du matériel (`Exi::interrupt_pending` 24, `host_spr_written` 22,
`run_events` 18, `Hardware::write` 18), interpréteur résiduel (vecteurs d'exception) 21. Plus de poste
dominant : les gains suivants viendront de plusieurs petites pistes (6, 7, 8 et le matériel émulé).

### Petites pistes mesurées (2026-12-10)
Carte du prologue, deux fenêtres de 20 s à vitesse normale (l'écart entre mesures est d'environ ±1,5 point) :
- `mtspr` ne prévient plus le runtime pour LR, CTR et XER (le code généré les réduit à une écriture) ; la
  ligne d'interruption des périphériques EXI n'est relevée qu'après un transfert. **36 % → 33,5 %.** Gardé.
- Identifiants et versions de textures pour Aurora (empreinte au plus une fois par image au lieu de chaque
  liaison) : **pas de gain** (35 %), chaque texture n'étant liée qu'environ une fois par image ici. Retiré.
- Traitement GX d'Aurora sur un thread séparé (`GX_PROCESSING_THREAD` au lieu de `DRAIN`) : **pas de gain**
  (35 %), la contention de verrous n'est pas réduite. Retiré.
- `f_800B5028`, la fonction du jeu la plus chaude, est son gestionnaire de voix sonores (256 voix, 200 fois
  par seconde) : du vrai travail, pas une attente à endormir.

## Mario Kart, démo de course (2026-12-10)
*(Ancienne mesure, faite sans le savoir en ×4,5 ; voir `docs/benchmarks/` pour les chiffres à conditions égales.)*
Notre port consomme ~40 % d'un cœur sur 120 s de vidéo, titre et démos (dispersion ±5 points entre trois mesures,
`tools/bench_dolphin.py GM4P01 --only ours`). Presque tout sur le thread principal (`ps -M` : ~30 s sur 110 s), le
fil de rendu d'Aurora reste léger. Profil `sample` 10 s en démo de course, pas de poste dominant : notre adaptateur
GX (`AuroraSink::command` 186, `vertex_layout` 58, `Gx::command` 54), le code du jeu (`f_8017CC78` 90,
`f_800A9774` 65…), `ldexp` (138 avec son stub), `Hardware::write` 75 (chaque mot écrit dans le FIFO GX passe par
le chemin lent des accès matériels), `memmove` 73. Une course fait ~13 000 tracés GX par image (2 joueurs) :
Mario Kart est bien plus bavard que Fire Emblem, et le flux est décodé deux fois (chez nous, puis par Aurora).
- Fait : `ldexp` venait de `psq_l`/`psq_st` (échelle GQR calculée à chaque accès, même pour les flottants qui
  ne l'utilisent pas) ; remplacé par une puissance de deux écrite dans l'exposant, et seulement pour les types
  quantifiés. Résultat identique au bit près ; gain non mesurable dans la dispersion.

## Ce que le compilateur doit savoir (2026-12-24)
Profil de la course de Mario Kart (`tools/profile_scene.py`), instructions par image, son et rendu compris :
**105,5 M au départ, 53,8 M après ce qui suit** ; mesures face à Dolphin dans `docs/benchmarks/`. L'essentiel des
gains du code généré vient de pièges de clang, invisibles sans lire l'assembleur :
- **Pas d'alias** : `PPCState* restrict` et `noescape` sur tous les appels ; les chemins lents reçoivent `s->self`.
  Le compilateur sait alors que la RAM émulée et les chemins lents ne touchent pas aux registres. Exception : les
  fonctions qui appellent `OSSaveContext` (`setjmp`), émises sans `restrict`. Conséquence : les registres ne sont à
  jour en mémoire qu'aux appels et aux points sûrs (l'empreinte des registres est donc relevée aux exceptions et à
  l'arrêt, plus à chaque accès matériel).
- **`_FORTIFY_SOURCE=0`** : macOS transforme `memcpy` en `__memcpy_chk`, opaque pour cette analyse.
- **Champs de CR paresseux** (piste 4) : un champ garde la différence des opérandes, pas ses quatre bits
  (`ppc_sem.h`, « condition fields ») : 12 → 5 instructions par comparaison entière, 20 → 8 en flottant.
- **Arrondi de frC** omis quand l'émetteur sait que l'opérande est déjà un simple (variantes `_sc`, quatre
  multiplications sur cinq).
- **Flottants vectoriels** : `psq_l`/`psq_st` et les paired singles en NEON, repli exact pour les cas rares.

- **RAM en miroir** (piste 5, `PPC_MIRRORED_RAM` dans `ppc_state.h`) : une réserve de 4 Gio disposée comme la voit le
  jeu (RAM en 0, 0x80000000 et 0xC0000000, cache verrouillé en 0xE0000000, mémoire vierge ailleurs). Un accès ne teste
  plus qu'un bit (30, à 1 pour le matériel), sans gestionnaire de faute ; ceux de r1, r2 et r13 (pile, petites données)
  n'en testent aucun. 58,4 → 53,8 M. À 0, la version portable (WebAssembly) reste disponible.
- **Vecteur d'exception du SDK en natif** (piste 2, `run_sdk_vector` dans `native.cpp`) : 34 instructions, identiques
  dans les trois jeux à trois mots près. Une vingtaine d'interruptions par image chez Mario Kart, mais ~6 µs chacune
  dans l'interpréteur : le processeur sort de veille, caches froids. Chemins lents : 225 → 93 échantillons.
- `psq_l`/`psq_st` d'un seul flottant en ligne ; `psq_st` vers le tube GX (matrices) en une fois.
- Sans effet mesurable : `-mcpu=native`.

Côté GX : tube d'écriture en ligne (`PPCPipe`), écritures CP, BP et XF redondantes ignorées (60 % des BP, 90 % des
CP), listes d'affichage ne contenant que des tracés transmises d'un bloc. Aurora : son fil de rendu ne se réveille
plus 1 000 fois par seconde (`patches/aurora.patch`).

### Course de Mario Kart : de 52,7 à ~41,5 M d'instructions par image (2026-12-24)
Mesures de `tools/profile_scene.py` (5 s, ±1 M d'un passage à l'autre) ; face à Dolphin : `docs/benchmarks/GM4P01.md`.
- **Listes d'affichage en un seul tracé indexé** (52,7 → 45,6 M) : la liste est analysée une fois, ses bandes de
  triangles converties en indices, puis envoyée d'un bloc (`GX_AURORA_DRAW_INDEXED`, ajouté à Aurora).
- **Écritures BP redondantes** écartées dès le décodeur, **appels indirects** par table directe (`ppc_call_indirect`) :
  45,6 → ~44 M.
- `psq_l`/`lfd` sans test d'adresse (un registre matériel ne se lit pas par 8
  octets), `stfs`/`psq_st` sans contrôle d'exactitude quand la valeur est déjà un simple : ~44 → ~43 M.
- **Textures** (43 → 41,5 M) : Aurora attachait 8 textures et 8 échantillonneurs à chaque changement ; il n'attache
  plus que les emplacements utilisés. Étiquettes de débogage de Metal coupées en Release.

Essayé sans suite : `-O3` pour le code généré (déjà actif) ; registres volatils morts au retour (sur cinq fichiers,
3,4 % des écritures en moins au mieux, pour une analyse risquée).

### Registres locaux, LTO et profil de jeu (2026-12-24)
Course à vitesse libre, instructions par image (tout le processus) : 42,7 M au départ ; registres locaux 41,4 ;
avec le profil 40,3 ; avec le LTO **39,1 à 39,5 M**.
- **Registres en variables locales** (piste 3, `recomp/src/locals.*`) : dans une boucle, un seul accès mémoire à chemin
  lent suffit pour que clang garde les registres du jeu en mémoire, malgré `restrict`. Chaque fonction travaille donc
  sur une copie locale, chargée avant le premier usage et rendue aux appels et aux retours : lectures de registres
  divisées par deux. Ce que lit et écrit chaque instruction est décrit une seule fois (`recomp/src/effects.*`),
  et vérifié contre la sémantique par `tests/test_effects.cpp`. Exception : les fonctions à `setjmp`.
- **Chemins lents qui préservent tous les registres** (`preserve_all`), flottants compris. Apple clang 17 compile mal
  une telle fonction dès que son cadre dépasse 504 octets (`[sp, #0x200]` devient `[sp, #-0x200]`) : la sauvegarde est
  donc écrite en assembleur (`RARE_CALL_OVER`, `ppc/memory.cpp`), ne pas l'écrire en C.
- **LTO et profil** (piste 9) : `tools/record_profile.py <ID>` joue un trajet versionné avec un exécutable instrumenté et
  règle `PPC_PROFILE`. Trajet différent de la scène du banc, pour ne pas mesurer ce qu'on a appris. À refaire après un
  gros changement du code généré. Les options spéciales de clang d'avant (`-capture-tracking…`,
  `-fno-split-cold-code`) n'apportent plus rien : retirées.

Restent : le code du jeu (la moitié du fil principal), une quinzaine de passes de rendu par image, le hachage des
textures (~6 % du fil principal ; 265 liaisons par image pour 175 textures distinctes entre deux invalidations, soit
1,6 Mo sur 2,5 à hacher de toute façon : au mieux ~2 %, sans suivi des écritures), `Gx::command` et `flush_pipe`.
**Dolphin garde l'avantage** sur la course : en temps CPU à 60 images/s (39 contre 48 %) et en énergie à vitesse libre
(11,6 contre 18,4 mJ/image). À 60 images/s, macOS place 25 à 47 % de notre travail sur les cœurs lents, contre 9 % pour
Dolphin : temps et cycles n'y sont donc pas comparables, et notre énergie y est plus basse (5,3 contre 7,3 mJ).

### Mario Kart Wii : menu de 65 à 37 M d'instructions par image (2026-12-25)
Le menu joue des vidéos dans ses vignettes. Trois causes, trois corrections communes à tous les jeux :
- **Cache verrouillé et entiers quantifiés** : les décodeurs vidéo y écrivent sans cesse, par un chemin qui sauvegardait tous
  les registres. L'adresse est déjà mappée : accès direct (`is_direct`, `ppc/memory.cpp`).
- **Textures nommées** (piste 6) : 20 à 58 Mo hachés par image pour 2 à 12 utiles. Chaque texture a une identité et une version,
  qui avance quand le jeu invalide son cache, à chaque copie et à chaque image : une empreinte au plus entre deux.
- **Profil de jeu** : course 46,6 → 43,8 M.

**Prix du temps** : l'horloge avance de 20 unités par verrou et de 400 par changement de contexte. Avec 100 par verrou, les batailles
de Mario Kart Wii se figeaient ; avec 20 seulement, deux fils de Fire Emblem qui se passent la main tournaient cinq fois plus (16 →
40 M). Après tout changement de ces prix, mesurer `GFEP01 map` et `RMCP01 race` avec `tools/profile_scene.py`, et jouer
`tests/routes/RMCP01/battle.txt`.

### Radiant Dawn : l'horloge des threads de repos et les tables de saut (2026-12-25)
- **Trois sortes de boucles d'attente** (`PPC_WAIT_*`, `ppc/ppc_runtime.h`) : attente active (l'horloge saute au prochain événement) ;
  boucle sans fin d'un thread de repos (elle saute seulement si le tour précédent n'a croisé aucun autre point sûr, donc rien fait) ;
  boucle qui travaille jusqu'à ce qu'une variable change (jamais de saut).
  Depuis le 2026-12-26, la troisième sorte comprend aussi les boucles qui demandent « fini ? » à travers un pointeur de fonction
  (`asks_through_pointer`) : sans point sûr, l'interruption attendue n'arrivait jamais (Astérix se figeait 2 fois sur 10 ; 15 parties sur 15 passent).
- **Erreur commise puis corrigée** : la première version sautait aussi dans la troisième sorte. Plus de 400 ms perdues par seconde
  émulée, combat à 30 images/s au lieu de 60. Les traces ne pouvaient pas le voir (natif et interpréteur partagent la règle) :
  après un changement de l'horloge, **lire les images/s du banc**, pas seulement les instructions par image.
- **Tables de saut** dont la base passe par un registre gardé (`constant`, `recomp/src/analysis.cpp`) : 6 de plus ici, 8 dans Mario
  Kart Wii, 14 dans Brawl ; ces `switch` partaient dans l'interpréteur.
- Résultat : carte de 40,8 à 25,2 M d'instructions par image, combat de 40,1 à 25,3 M (profil de jeu compris).
- **Essayé deux fois et retiré** : revérifier les textures seulement quand le GPU a fini (jeton, fin de tracé, fin d'image) plutôt qu'à chaque
  invalidation. 1,6 % d'instructions en moins, aucun gain en cycles sur trois passages : chacune reste relue une fois par image. Pour gagner, il
  faudrait savoir quelle mémoire a changé.
- **Cœurs rapides ou économes** : le banc affiche désormais la part du temps passée sur les cœurs rapides. Sans elle, les cycles trompent.

### Combat de Brawl : de 39,0 à environ 31 M d'instructions par image, sans limite de vitesse (2026-12-25)
Mesures successives sur la même scène (5 s, passages uniques, image vérifiée) ; chaque étape sert aussi aux autres jeux.
- **Matrices écrites dans le cache verrouillé** (`ppc_psq_store_slow`) : chemin direct pour les flottants. 39,0 → 36,2 M.
- **Listes d'affichage préparées par série** (`runtime/gx.cpp`) : une liste qui change d'état entre ses tracés n'était pas gardée. Chaque série de
  tracés entre deux changements l'est désormais. → environ 32,6 M.
- **Accès mémoire toujours intégrés** (`PPC_SEM`, `ppc/ppc_state.h`) : un seul appel qui reçoit l'adresse des registres locaux oblige clang à les garder
  **tous** en mémoire dans la fonction. C'était le cas de 5 à 6 % des fonctions ; il n'en reste presque aucune. Avec un profil refait : → environ 31,9 M.
- **Copie de matrices sans branchement** dans Aurora (`store_xf_f32s`). → 30,6 à 31,6 M.
- **Sans effet, retiré** : sauter les chargements XF indexés redondants (un tiers d'entre eux) ; 36,4 contre 36,2 M.
- **Profil périmé** : refait sous le même nom, il ne relançait aucune compilation. Le build dépend maintenant de son contenu (`CMakeLists.txt`).

### Code chargé en cours de partie (2026-12-26)
Beaucoup de jeux chargent du code pendant la partie : modules `.rel`, ou blocs compressés à leur façon (Mario Tennis). Il restait interprété. La console exige qu'on
invalide son cache d'instructions (`icbi`) là où du code vient d'être écrit : ce signal suffit, sans rien connaître du jeu.
1. En jouant (`--render`), un bloc inconnu dont le code s'exécute est gardé dans `~/Library/Application Support/ppcrecomp/<ID>/code/` (contenu du jeu : jamais dans le dépôt).
2. `ppcrecomp emit … --loaded <ce dossier>` (fait par `tools/rebuild.py`) traduit ses fonctions pour l'adresse où il était.
3. À chaque `icbi`, une fonction est mise en service si la mémoire contient exactement ses instructions, retirée sinon. Une erreur ne peut donc que ralentir.

Limite : un module placé à une adresse jamais vue est interprété, jusqu'à la prochaine traduction. Pour qu'un nouveau jeu en profite : le jouer, puis `rebuild.py`.
Aussi : les tables de `switch` de GCC (distances ajoutées à l'adresse de la table), que nous ne reconnaissions pas.

### Où en sont les autres jeux (2026-12-26, un passage chacun ; Tennis, Brawl et Strikers : trois)
Instructions par image, nous / Dolphin : Tennis 38 / 45, Four Swords 44 → 41 / 44, Melee 32 → 28 / 25, Twilight Princess 93 → 73 / 65, Strikers 40 → 31 / 34 (trois passages).
Énergie : devant partout, Strikers compris (3,1 mJ / 4,7). D'où vient le gain :
- **Mémoire virtuelle du SDK** (`is_direct`, `ppc/memory.cpp`) : Strikers y garde beaucoup de ses données ; chaque octet passait par le chemin des registres matériels,
  qui sauvegarde une quarantaine de registres. Elle est maintenant lue et écrite directement : −25 %. Essayé avant, sans aucun effet : la vue non cachée (`0xC0…`).
- **Pipelines d'Aurora** (`g_readyPipelines`, `patches/aurora.patch`) : à chaque changement d'état, la description du pipeline était hachée deux fois et recopiée sous un
  verrou, même déjà prêt. Une table des clés prêtes : −8 % sur Twilight Princess, −4 % sur Tennis.
- **Profils de jeu** : `tools/record_profile.py` marche pour tout jeu qui a un banc (il joue le banc, puis bouge une minute). Avant, il jouait par erreur la version normale.
- **Code chargé en jeu** : Twilight Princess 94 → 85, Mario Party 6 32 → 28.
Écartés : Mario Party 6 (26 / 38, mais Dolphin y tourne à 50 images/s) et Gauntlet (autre cadence aussi), Astérix (passage de Dolphin perturbé).
Combats et matchs ne sont pas les mêmes des deux côtés (hasard, adversaires) : Brawl passe de 30,7 à 32,7 parce que le combat a changé (personnage invoqué, caméra
reculée) ; seuls des écarts nets, au-delà de 7 %, y veulent dire quelque chose.

## Pistes, par gain attendu

| # | Piste | Gain attendu | Coût | Quand |
|---|---|---|---|---|
| 1 | Profil `sample` du thread principal sur une scène de jeu, pour savoir où va le temps | décide de tout le reste | faible | dès qu'on atteint le jeu lui-même |
| 2 (fait) | **Moins d'interpréteur** (fait pour les gestionnaires et `OSLoadContext`) : restent les vecteurs d'exception 0x500 / 0x900 (code connu, recopié en RAM au démarrage), ~2 % des échantillons | faible | moyen | plus tard |
| 2b | **Matériel émulé moins bavard** : `Exi::interrupt_pending` parcourt les périphériques à chaque lecture de la cause d'interruption ; `host_spr_written` à chaque écriture de SPR. `gettimeofday` vient d'Aurora : son fil de rendu attend sa file avec un délai de 1 ms (`IdlePumpInterval`, `render_worker.cpp`) et se réveille 1 000 fois par seconde pour rien (~6 % des échantillons actifs) ; à proposer en amont (attente sans délai). Fait : plus de `printf` par exception en jeu (~5 % des échantillons actifs, 33,5 % → ~32 % d'un cœur, dans le bruit de mesure) | faible à moyen | faible | prochaine petite piste |
| 2c (fait) | **Chemin rapide pour le FIFO GX** : les écritures à `0xCC008000` (des dizaines de milliers par image chez Mario Kart) passent par `ppc_write_slow` → `Hardware::write` → `Gx`. Les reconnaître dans le code généré (adresse constante après `lis r?,0xCC01`) ou en tête du chemin lent, et ajouter directement au tampon | moyen sur les jeux bavards en GX | faible à moyen | prochaine piste Mario Kart |
| 2d (fait) | **Un seul décodage du flux GX** : notre décodeur (`Gx::command`) et l'adaptateur (`vertex_layout` par tracé) lisent chaque commande, puis Aurora la relit. Mémoriser la taille de sommet par format (invalidée sur écriture CP) plutôt que la recalculer à chaque tracé | moyen | faible | avec 2c |
| 3 (fait) | **Registres en variables locales** dans le C généré (CTR, XER, CR, réservation, puis GPR non volatils) au lieu des champs de `PPCState` : clang peut alors les garder en registres. XenonRecomp le propose (`cr_as_local`, `xer_as_local`, `non_volatile_as_local`…), sûr tant que le jeu respecte l'ABI | fort sur le code du jeu | moyen (analyse de vivacité, sorties de fonction) | quand le code du jeu domine le profil |
| 4 (fait pour CR) | **Indicateurs paresseux** : ne calculer CR0 / XER[CA] / XER[SO] que s'ils sont lus ensuite (analyse dans l'émetteur) | moyen | moyen | avec la piste 3 |
| 5 (fait) | **Accès mémoire rapides** : aujourd'hui, chaque accès teste la plage et inverse les octets. Une réservation de mémoire virtuelle (`mmap` de 4 Gio, miroirs) supprime les tests ; contraire à la porte WebAssembly (décision de portabilité), donc à garder optionnel | moyen | moyen | à mesurer d'abord |
| 6 (fait) | **Textures** : sans identifiant, Aurora hache le contenu de chaque texture à chaque liaison. Essayé avec un hachage une fois par image : sans gain sur la carte (voir plus haut). À reprendre seulement si une scène lie la même texture souvent, ou avec un suivi des écritures (sans hachage) | faible ici | moyen | si un profil le montre |
| 7 | **Rendu sur un autre cœur** : Aurora en `GX_PROCESSING_THREAD` au lieu de `DRAIN`. Libère le thread du jeu ; le CPU total ne baisse pas forcément, mais la latence et la régularité s'améliorent | latence | faible | avec la piste 1 |
| 8 | **Double copie du FIFO** : nos commandes décodées sont recopiées dans le tampon d'Aurora. Transmettre directement les rafales de 32 octets, ou décoder une seule fois | faible à moyen | moyen | si le profil le montre |
| 9 (fait) | **PGO / LTO** du code généré (clang `-fprofile-instr-generate` sur une partie jouée, puis `-fprofile-instr-use`) | 10 à 20 % habituels sur le code du jeu | faible, mais il faut un parcours de jeu reproductible | plus tard, après les gros gains |
| 10 | **Mixage audio (AX) en HLE efficace** : décoder ADPCM et mixer en vectoriel (NEON) plutôt qu'échantillon par échantillon | faible à moyen | inclus dans le travail sur l'audio | avec le mixage AX |
| 11 | **Présentation** : se caler sur l'écran (ProMotion 120 Hz, VRR) plutôt que dormir puis attendre la vsync ; éviter de présenter deux fois la même image | faible (batterie) | faible | après le jeu jouable |
| 12 | **Compilation au premier lancement** : aujourd'hui 35 s CPU avec clang. Pour le grand public : compiler en parallèle, mettre en cache, ou un backend intégré (piste Cranelift écartée pour l'instant) | confort | fort | avant la distribution |

## Améliorations hors performance (pour mémoire)
- Glyphes PlayStation à la place des icônes GameCube, selon la manette détectée.
- Résolution interne et widescreen (Aurora sait le faire).
- 60 images/s si la logique du jeu le permet.

## Sources consultées
- XenonRecomp, options de génération de registres locaux : <https://github.com/bitedits/XenonRecomp>,
  <https://cdn.jsdelivr.net/gh/hedge-dev/XenonRecomp@main/README.md>
- ReXGlue (dérivé de XenonRecomp) : <https://www.mintlify.com/rexglue/rexglue-sdk/concepts/recompilation>
- N64Recomp (traduction littérale, registres dans une structure de contexte) : <https://github.com/N64Recomp/N64Recomp>
- Dynarec de mupen64plus (allocation de registres par vivacité) :
  <https://sources.debian.org/src/mupen64plus-core/2.6.0-2/doc/new_dynarec.mediawiki>
