# Histoire du projet

Trame pour une vidéo explicative : les étapes, les chiffres, et ce que les commits ne disent pas (impasses, erreurs, surprises). **À compléter à
chaque étape marquante**, en quelques lignes. Le détail reste dans les commits, `docs/benchmarks/` et les pages de chaque jeu.

## L'idée en trois phrases
Un émulateur traduit le jeu pendant qu'on joue. Mako le traduit une fois pour toutes, en C, puis le compile pour le Mac comme n'importe quel programme.
Le reste de la console (image, son, disque, manettes) est refait autour, pour tous les jeux à la fois.

## Les étapes

| Date (2026) | Étape | Commit |
|---|---|---|
| 9 déc., 17 h 40 | premier commit : lire le programme du disque, y trouver 9 422 fonctions | `24b7257` |
| 9 déc., 18 h 05 | le programme du jeu traduit en C et exécuté en natif | `49eab4b` |
| 9 déc., 20 h 17 | première image : l'écran d'avertissement | `d261bd3` |
| 9 déc., 21 h 06 | musique et bruitages | `5b4edc0` |
| 9 déc., 22 h 42 | boutons ✕ ○ □ △ à l'écran avec la manette PS5 | `86d7500` |
| 10 déc., 10 h 09 | Path of Radiance : la carte du prologue, puis le premier combat gagné | `4bb5f68` |
| 10 déc., 16 h 28 | Mario Kart: Double Dash : une course complète à la DualSense | `fad2601` |
| 24 déc. | nouveau cap : un recompilateur général, plus performant que Dolphin ; bancs versionnés | `19b5e59` |
| 25 déc., 2 h 24 | 139 instructions du processeur vérifiées face à Dolphin | `0636f1e` |
| 25 déc., 5 h 29 | la Wii : une course de Mario Kart Wii | `ef85fdc` |
| 25 déc., 14 h 36 | Super Smash Bros. Brawl : un combat | `11db150` |
| 25 déc., 15 h 50 | le menu Mako, à la manette | `2ab3cee` |
| 25 déc., 17 h 19 | Radiant Dawn : première carte et combats | `9157a01` |
| 25 déc., 21 h 23 | Mako sur Windows, chez un ami, manette Xbox reconnue | `launcher/shell_win.cpp` |

## Les performances en une courbe
Instructions par image (en millions), même scène des deux côtés ; Dolphin entre parenthèses. Toutes les mesures : `docs/benchmarks/`.

| Jeu, scène | Évolution |
|---|---|
| Path of Radiance, carte | 19,4 → 16,1 → 15,5 (42,9) |
| Double Dash, course | 52,7 → 42,3 → 38,8 → 37,8 (43,2) |
| Mario Kart Wii, menu | 65 → 37,4 (41,1) |
| Brawl, combat | 66,9 → 38,3 → 37,3 → 30,7 (30,1 puis 32,6) : à égalité |
| Radiant Dawn, carte | 40,8 → 25,2 (29,4) |
| Radiant Dawn, combat | 40,1 → 25,2 (30,8) |

## Le code que le jeu charge en jouant (26 déc.)
Mario Tennis décompresse du code pendant la partie : il restait interprété, et Mako était 2,6 fois plus lourd que Dolphin. Mako retient désormais ce code en jouant,
et le traduit à la construction suivante : 119 → 38,0 M d'instructions par image, contre 45,3 pour Dolphin. Le mécanisme vaut pour tous les jeux.

## Ce qui s'est mal passé, et ce qu'on en a appris
- **Le premier essai réutilisait des outils existants** (DolRecomp, ModernGekko) : le jeu démarrait, mais coûtait plus de CPU que Dolphin (62 s
  contre 44 s sur 90 s). D'où notre propre recompilateur. `docs/essai-dolrecomp.md`
- **Un banc mesurait Dolphin resté dans un menu** : depuis, on regarde toujours les images des deux côtés avant de croire un chiffre.
- **Le pourcentage de CPU trompe** : macOS change de cœurs et de fréquence. On compte les instructions par image, stables à 1 %.
- **Le faux défaut magenta** du curseur de Fire Emblem : une vidéo de la vraie console a montré que c'est l'effet d'origine.
- **Écrans noirs à la première visite d'une scène** : les objets dont le shader n'était pas prêt étaient sautés.
- **Plus de cycles, deux fois moins d'énergie** : macOS nous plaçait sur les cœurs économes. Un chiffre seul ne dit pas qui gagne.
- **Le gain trop beau** (Radiant Dawn, 25 déc.) : une règle d'horloge divisait le travail, mais mettait les combats à 30 images/s au lieu de 60. Corrigée
  le jour même : l'essentiel du gain était réel, une partie du code était prise à tort pour de l'attente. `docs/optimisations.md`

- **Une manette allumée dans la pièce a faussé un banc** (Brawl, 25 déc.) : elle entrait dans la partie, le jeu restait au choix des personnages, et nous
  semblions passer devant Dolphin. Les scripts ignorent maintenant les manettes, et chaque profil enregistre une image de la scène mesurée.
- **Un dossier de mesures réutilisé** mélangeait d'anciens passages aux nouveaux : un dossier neuf par banc.

- **Des jeux qui ne démarraient plus** : on les recompilait sans les retraduire, avec un moteur dont les règles d'attente avaient changé. Les tests des jeux
  de référence ne le voyaient pas. Chaque traduction porte désormais la version du recompilateur, et une traduction périmée est refusée
  (idée de l'utilisateur).
- **Des notes d'image trop basses** : quelques pixels de décalage entre les deux cadres suffisaient. Une fois calés, la plupart des jeux passent à 99 %, et les vrais
  défauts ressortent : des lignes absentes du court de Mario Tennis.

- **La mauvaise piste du court de tennis** (26 déc.) : les lignes manquantes semblaient venir d'un décalage de profondeur perdu en route. Le multiplier par
  64 ne changeait rien à l'image : la piste était fausse. Masquer le sol, tracé par tracé, a fait réapparaître toutes les lignes et montré la vraie cause, une fonction de
  la console oubliée (les tracés coplanaires).
- **Une trace de débogage a presque rempli le disque** (26 déc.) : une ligne par tracé, 760 Mo en trois minutes. Une trace ne vise plus qu'une image.
- **Le blocage d'Astérix, une partie sur trois** (26 déc.) : la note accusait l'attente du GPU, à tort. Décaler les appuis de quelques images, au hasard mais avec
  une graine fixe, a donné deux parties qui se figent à chaque fois ; le profil de la partie figée a montré la vraie boucle : « lecture finie ? », demandé à
  travers un pointeur de fonction, que le recompilateur ne prenait pas pour une attente.
- **Un profil qui ne s'enregistrait pas** (26 déc.) : pour cinq jeux, l'outil jouait la version normale au lieu de la version instrumentée.

## Des sujets faciles à montrer
- Le même combat ou la même course côte à côte avec Dolphin, compteurs affichés.
- Une instruction du jeu, sa ligne de C, puis le code du Mac.
- L'attente : un jeu passe beaucoup de temps à attendre, Mako saute ce temps.
- Un trajet enregistré qui se rejoue seul, au même instant, au même hasard (`tools/play_session.py`).
- Sur 16 jeux essayés, 12 tournent sans rien d'écrit pour eux (`docs/compatibilite.md`).

## Les images
Les captures montrent les jeux : jamais dans le dépôt. Elles sont dans `~/Library/Application Support/ppcrecomp/historique/<date>-<étape>/` ; y copier
celles de chaque étape marquante. Pour refilmer une étape passée : `git worktree add <dossier> <commit>`, puis reconstruire (instructions du
`CLAUDE.md` de ce commit ; Aurora a aussi changé, voir `patches/`).
