# Super Smash Bros. Brawl (RSBE01, USA Rev 2)

Commencé le 2026-12-25. **Un combat se joue** à la manette GameCube : création de la sauvegarde, vidéo d'ouverture, menus, choix du
personnage et du décor, combat contre l'ordinateur. Essayé par script seulement, une minute de combat environ ; le son n'a pas été écouté.

- Trajet : `python3 tools/drive.py tests/routes/RSBE01/fight.txt`. Pour l'utilisateur : `python3 tools/play_session.py RSBE01`.
- Construction : disque NKit lu tel quel ; `ppcrecomp emit "<disque>" build/games/RSBE01/gen --module module/sora_melee.rel@8070A940,80B84DC0`,
  build `build/games/RSBE01/cmake` (2 min).
- Mesure (un passage, vitesse normale) : 99 % des images en moins de 17,0 ms, environ la moitié d'un cœur. Dolphin pas encore mesuré.

## Trouvailles

- **Mémoire** : le jeu bouclait dans son allocateur, à 354 Ko près. L'IOS qu'il demande laisse 2 Mio de plus au jeu que celui de Radiant Dawn ;
  les limites annoncées en `0x80003120`–`0x80003134` suivent maintenant l'IOS (valeurs relevées dans Dolphin).
- **126 modules `.rel`** (`module/`). Sept sont toujours chargés aux mêmes adresses (menu, deux décors, `peek 800030C8 4 … 0` suit leur liste) :
  `sora_melee` (4 Mo de code, tout le combat) en 8070A940, `sora_scene` 806BB480, `sora_menu_sel_stage` 806B08C0, `sora_menu_rule` 806A3A60,
  `sora_menu_sel_char` 80682800, `sora_menu_sel_char_access` 80680C40, `sora_menu_name` 80673FA0. `sora_melee` est recompilé avec le jeu ; ses 50
  liens vers d'autres modules, inconnus d'avance, passent par l'interpréteur. Les six autres, les décors et les personnages, dont
  l'adresse change, sont interprétés à la première partie, appris, puis traduits à la construction suivante (`docs/optimisations.md`).
- 41 449 fonctions, dont 14 724 dans le DOL, 99,83 % couverts. Noms des fonctions : `doldecomp/brawl`, `config/RSBE01_02`.
- **Touches** : écran « Controls » du jeu : A = attaque, B = coup spécial, X et Y = saut, Z = saisie, L et R = bouclier. Sur
  manette PlayStation, rond = B et carré = X, comme dans tous les jeux : l'exception essayée ici (carré = B) a été retirée le jour même, car elle inversait
  aussi le retour dans les menus. Un joueur 2 piloté par le tube n'arrive pas encore à rejoindre l'écran des personnages.
- **Partie de l'utilisateur** (2026-12-25, 10,6 min) : « très jouable », aucun plantage, 99 % des images en moins de 18,0 ms.
  Relue avec le build suivant, les quatre pauses d'environ 0,5 s (images 30900, 31445, 32526, 37017) n'existent plus aux trois premières (la
  relecture s'arrête avant la dernière) : elles ne viennent pas d'un calcul du jeu. Cause non trouvée. Les pauses de 60 à 200 ms, elles, reviennent aux mêmes images.
- **Banc** : `tests/routes/RSBE01/bench.txt` (Zelda immobile contre Mario niveau 3, Battlefield). Sauvegarde prête :
  `~/Library/Application Support/ppcrecomp/RSBE01/test-cards/save`, produite par `save.txt --nand`. Brawl sauvegarde dans `title/00010000`, Mario
  Kart Wii dans `title/00010004`.
  Résultat (`docs/benchmarks/RSBE01.md`), instructions par image en combat : 66,9 M modules interprétés, 38,3 M avec `sora_melee` compilé, **37,3 M avec le
  profil de jeu** (`tools/record_profile.py RSBE01`), 30,1 M pour Dolphin. Énergie CPU 13,1 → 6 mJ par image (Dolphin 6,0). L'interpréteur ne pèse
  presque plus. **Regarder les captures de Dolphin** : deux passages où il était resté dans la vidéo ont été jetés. Combat identique (mêmes dégâts, même place), et la partie de l'utilisateur
  rejouée arrive à la même image, avec les mêmes nombres de tracés tout du long.
- **Le 26 décembre, décors et personnages traduits** : l'interpréteur a presque disparu du profil (moins de 1 %). 32,7 M contre 30,7, 3 passages, mais sur un autre combat (personnage
  invoqué, caméra reculée) : toujours l'égalité.
- **Face à Dolphin, le soir du 25 décembre** (3 passages chacun) : à 60 images/s, 30,7 M d'instructions par image contre 32,6 (29,6 à 32,6 chez Dolphin) et 4,4 mJ
  contre 5,5 (les plages se touchent) : **égalité**, pas une avance. Sans limite de vitesse, Dolphin reste devant : 29,4 M contre 33,4. Ce qui a été gagné :
  `docs/optimisations.md`.
- **Un banc faux, jeté** : une manette allumée dans la pièce rejoignait la partie comme joueur 2 et bloquait le choix des personnages, chez nous seulement. Les
  lancements par script (`--control`) ignorent maintenant les manettes de l'hôte.
