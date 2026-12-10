# Comparaison avec les recompilateurs existants

Règle : chaque étape du recompilateur est mesurée face à DolRecomp (et à Dolphin quand le jeu tourne),
**à options égales**, sur des grandeurs comparables. La taille du C généré ne compte pas : nos sémantiques
sont des fonctions `inline` développées par le compilateur, celles de DolRecomp sont écrites en toutes
lettres dans le C. Ce qui compte : code machine produit, temps de compilation, vitesse d'exécution.

Protocole de compilation : `clang -c -O2 -w`, 10 compilations en parallèle, MacBook M4. Taille du code machine
= somme des sections text (`size`) des objets.

## Mesures du 2026-12-09 (GFEP01, DOL entier)

| | DolRecomp `02e27ac` (backend C) | Nôtre `49eab4b` | Nôtre, chemins lents hors ligne + 149 fichiers |
|---|---|---|---|
| Traduction | 0,57 s | 0,33 s | 0,33 s |
| C généré | 150 Mo, 157 fichiers | 21 Mo, 33 fichiers | 22 Mo, 149 fichiers |
| Compilation (temps réel / CPU) | 51 s / 458 s | 118 s / 463 s | **36 s / 225 s** |
| Objets | 28 Mo | 52 Mo | 32 Mo |
| **Code machine** | **21,0 Mo** | **38,9 Mo** | **24,3 Mo** (+16 %) |
| Vitesse d'exécution | non mesurable (pas de matériel émulé) | idem | idem |

Lecture :
- En `49eab4b`, `ppc_read_slow` et `ppc_write_slow` étaient recopiés en ligne à chaque accès mémoire. Ils
  sont désormais dans `ppc/memory.cpp`, et le C est découpé en tranches d'environ 4 096 instructions.
  La compilation est maintenant 1,4 fois plus rapide que celle de DolRecomp en temps réel et 2 fois plus
  rapide en CPU.
- Il reste 16 % de code machine en plus. Notre code fait plus de choses en ligne (paired singles,
  quantification, flottants) là où DolRecomp appelle son runtime ; ces fonctions du runtime ne sont comptées
  d'aucun côté. Ce surplus n'est un problème que si la vitesse d'exécution en souffre.
- La vitesse d'exécution, seule mesure qui compte pour le joueur, reste à faire dès que le jeu dépasse
  l'attente du DMA ARAM.

## Exécution : natif contre notre interpréteur (2026-12-09)

Même parcours déterministe : démarrage jusqu'au 20 000e accès matériel, 249 millions d'instructions guest, dont
1,3 million de changements de contexte (une boucle `OSYieldThread`). Temps CPU, démarrage du programme déduit
(analyse du DOL 0,27 s pour l'interpréteur, 0,03 s pour le natif).

| | Interpréteur | Natif |
|---|---|---|
| Temps CPU | 1,43 s | 0,32 s (4,5 fois moins) |

Pas encore de comparaison avec DolRecomp ni Dolphin : il faut un parcours qu'ils exécutent aussi (le jeu
au-delà du démarrage).

Après le FIFO GX, jusqu'au 30 000e accès matériel (init GX comprise, 1 559 commandes GX décodées) : interpréteur
1,71 s, natif 0,37 s de CPU (démarrage compris).

Avec le lecteur DVD, jusqu'au 300 000e accès matériel (jeu en boucle de rendu, 817 M instructions guest) :
interpréteur 5,22 s, natif 0,74 s de CPU (7 fois moins).

## Jeu complet face à Dolphin (2026-12-09)
Même protocole que `docs/essai-dolrecomp.md` : 90 s depuis le lancement, sans interaction, temps CPU total du
processus (`ps`). Notre port : `ppcrun_native --render` (code C généré, Aurora/Metal, fenêtre 1280×960 sur
écran Retina, cadence calée sur 60 Hz). Scène : avertissement santé (~60 s) puis vidéo d'intro THP.

| Configuration | Temps CPU / 90 s | RAM (fin) |
|---|---|---|
| Dolphin, `PrecisionFrameTiming=False` | 44 s | 140 Mo |
| DolRecomp + ModernGekko, idem | 62 s | 460 Mo |
| **Notre port** | **32 s** | 190 Mo |

Limites : **pas de son** chez nous (Dolphin émule le DSP, ce qui lui coûte du CPU) ; pas de carte mémoire
(Dolphin crée la sauvegarde pendant la mesure) ; résolutions internes différentes (Dolphin ×3 en 1920×1080).
À refaire une fois l'audio en place.

### Avec le son, 180 s (2026-12-09)
180 s depuis le lancement, sans interaction : avertissement, vidéo d'intro, puis écran-titre **avec sa musique**
(mixage AX actif). Mesures l'une après l'autre sur le même Mac, `ps` sur le processus.
Dolphin 2609 : `Dolphin -u <profil neuf> -b -v Metal -C GFX.Settings.InternalResolution=3
-C Dolphin.Core.PrecisionFrameTiming=False -e <iso>`. Attention : la clé doit être complète
(`Dolphin.Core.…`) ; avec `Core.PrecisionFrameTiming` elle est ignorée et Dolphin attend activement (183 s de CPU
sur 180 s).

| Configuration | Temps CPU / 180 s | RAM (fin) |
|---|---|---|
| Dolphin, attente active désactivée | 98,7 s | 160 Mo |
| **Notre port** (son compris) | **66,3 s** | 175 Mo |

Soit **un tiers de CPU en moins que Dolphin** sur la même séquence, son compris. Écarts restants : carte
mémoire (Dolphin crée la sauvegarde, pas nous), résolution interne (×3 en 1920×1080 chez Dolphin, fenêtre
1280×960 Retina chez nous).

### Scène de jeu : carte du prologue (2026-12-10)
Même partie suspendue des deux côtés (carte de test `prologue-suspended.raw`, copiée en `MemoryCardA.EUR.raw` et
`-C Dolphin.Core.SlotA=1 -C Dolphin.Core.MemcardAPath=…` pour Dolphin, qui la lit sans difficulté), curseur
immobile sur la carte, son actif, 60 images/s. Deux fenêtres de 20 s, temps CPU du processus (`ps`).
Dolphin 2609 : résolution interne ×3, `Dolphin.Core.PrecisionFrameTiming=False`. Notre port : fenêtre
1280×960 Retina (rendu 2560×1920), après les optimisations du 2026-12-10.

| Configuration | CPU (moyenne des deux fenêtres) | RAM |
|---|---|---|
| Dolphin | **47,5 %** d'un cœur (9,4 s et 9,6 s sur 20 s) | 140 Mo |
| Notre port | **33,5 %** d'un cœur (6,7 s et 6,7 s sur 20 s) | 175 Mo |

Environ **30 % de CPU en moins** que Dolphin sur une vraie scène de jeu, à résolution de rendu plus élevée.
