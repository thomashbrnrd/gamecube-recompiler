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

## Pistes, par gain attendu

| # | Piste | Gain attendu | Coût | Quand |
|---|---|---|---|---|
| 1 | Profil `sample` du thread principal sur une scène de jeu, pour savoir où va le temps | décide de tout le reste | faible | dès qu'on atteint le jeu lui-même |
| 2 | **Moins d'interpréteur** (fait pour les gestionnaires et `OSLoadContext`) : restent les vecteurs d'exception 0x500 / 0x900 (code connu, recopié en RAM au démarrage), ~2 % des échantillons | faible | moyen | plus tard |
| 2b | **Matériel émulé moins bavard** : `Exi::interrupt_pending` parcourt les périphériques à chaque lecture de la cause d'interruption ; `host_spr_written` à chaque écriture de SPR. `gettimeofday` vient d'Aurora : son fil de rendu attend sa file avec un délai de 1 ms (`IdlePumpInterval`, `render_worker.cpp`) et se réveille 1 000 fois par seconde pour rien (~6 % des échantillons actifs) ; à proposer en amont (attente sans délai). Fait : plus de `printf` par exception en jeu (~5 % des échantillons actifs, 33,5 % → ~32 % d'un cœur, dans le bruit de mesure) | faible à moyen | faible | prochaine petite piste |
| 2c | **Chemin rapide pour le FIFO GX** : les écritures à `0xCC008000` (des dizaines de milliers par image chez Mario Kart) passent par `ppc_write_slow` → `Hardware::write` → `Gx`. Les reconnaître dans le code généré (adresse constante après `lis r?,0xCC01`) ou en tête du chemin lent, et ajouter directement au tampon | moyen sur les jeux bavards en GX | faible à moyen | prochaine piste Mario Kart |
| 2d | **Un seul décodage du flux GX** : notre décodeur (`Gx::command`) et l'adaptateur (`vertex_layout` par tracé) lisent chaque commande, puis Aurora la relit. Mémoriser la taille de sommet par format (invalidée sur écriture CP) plutôt que la recalculer à chaque tracé | moyen | faible | avec 2c |
| 3 | **Registres en variables locales** dans le C généré (CTR, XER, CR, réservation, puis GPR non volatils) au lieu des champs de `PPCState` : clang peut alors les garder en registres. XenonRecomp le propose (`cr_as_local`, `xer_as_local`, `non_volatile_as_local`…), sûr tant que le jeu respecte l'ABI | fort sur le code du jeu | moyen (analyse de vivacité, sorties de fonction) | quand le code du jeu domine le profil |
| 4 | **Indicateurs paresseux** : ne calculer CR0 / XER[CA] / XER[SO] que s'ils sont lus ensuite (analyse dans l'émetteur) | moyen | moyen | avec la piste 3 |
| 5 | **Accès mémoire rapides** : aujourd'hui, chaque accès teste la plage et inverse les octets. Une réservation de mémoire virtuelle (`mmap` de 4 Gio, miroirs) supprime les tests ; contraire à la porte WebAssembly (décision de portabilité), donc à garder optionnel | moyen | moyen | à mesurer d'abord |
| 6 | **Textures** : sans identifiant, Aurora hache le contenu de chaque texture à chaque liaison. Essayé avec un hachage une fois par image : sans gain sur la carte (voir plus haut). À reprendre seulement si une scène lie la même texture souvent, ou avec un suivi des écritures (sans hachage) | faible ici | moyen | si un profil le montre |
| 7 | **Rendu sur un autre cœur** : Aurora en `GX_PROCESSING_THREAD` au lieu de `DRAIN`. Libère le thread du jeu ; le CPU total ne baisse pas forcément, mais la latence et la régularité s'améliorent | latence | faible | avec la piste 1 |
| 8 | **Double copie du FIFO** : nos commandes décodées sont recopiées dans le tampon d'Aurora. Transmettre directement les rafales de 32 octets, ou décoder une seule fois | faible à moyen | moyen | si le profil le montre |
| 9 | **PGO / LTO** du code généré (clang `-fprofile-instr-generate` sur une partie jouée, puis `-fprofile-instr-use`) | 10 à 20 % habituels sur le code du jeu | faible, mais il faut un parcours de jeu reproductible | plus tard, après les gros gains |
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
