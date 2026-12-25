# Super Smash Bros. Brawl (RSBE01, USA Rev 2)

Commencé le 2026-12-25. **Un combat se joue** à la manette GameCube : création de la sauvegarde, vidéo d'ouverture, menus, choix du
personnage et du décor, combat contre l'ordinateur. Essayé par script seulement, une minute de combat environ ; le son n'a pas été écouté.

- Trajet : `python3 tools/drive.py tests/routes/RSBE01/fight.txt`. Pour l'utilisateur : `python3 tools/play_session.py RSBE01`.
- Construction : disque NKit lu tel quel, `ppcrecomp emit` vers `build/games/RSBE01/gen`, build `build/games/RSBE01/cmake`.
- Mesure (un passage, vitesse normale) : 99 % des images en moins de 17,0 ms, environ la moitié d'un cœur. Dolphin pas encore mesuré.

## Trouvailles

- **Mémoire** : le jeu bouclait dans son allocateur, à 354 Ko près. L'IOS qu'il demande laisse 2 Mio de plus au jeu que celui de Radiant Dawn ;
  les limites annoncées en `0x80003120`–`0x80003134` suivent maintenant l'IOS (valeurs relevées dans Dolphin).
- **126 modules `.rel`** (`module/`, le plus gros : `sora_melee.rel`, 5,9 Mo) chargés à la volée à des adresses variables : ils tournent dans
  l'interpréteur, premier poste du profil (`ppc::execute`). C'est la prochaine optimisation (idées : `docs/references.md`).
- 14 724 fonctions dans le DOL, 99,83 % couverts. Noms des fonctions : `doldecomp/brawl`, `config/RSBE01_02`.
- **Touches** : écran « Controls » du jeu : A = attaque, B = coup spécial, X et Y = saut, Z = saisie, L et R = bouclier. B est à gauche de A sur la
  manette GameCube : pour Melee et Brawl, sur manette PlayStation, carré donne B et rond X (`runtime/render.cpp`). Ailleurs, rond reste B, comme
  le montrent les icônes de Fire Emblem. Un joueur 2 piloté par le tube n'arrive pas encore à rejoindre l'écran des personnages.
- **Partie de l'utilisateur** (2026-12-25, 10,6 min) : « très jouable », aucun plantage, 99 % des images en moins de 18,0 ms.
  Relue avec le build suivant, les quatre pauses d'environ 0,5 s (images 30900, 31445, 32526, 37017) n'existent plus aux trois premières (la
  relecture s'arrête avant la dernière) : elles ne viennent pas d'un calcul du jeu. Cause non trouvée. Les pauses de 60 à 200 ms, elles, reviennent aux mêmes images.
- **Banc** : `tests/routes/RSBE01/bench.txt` (Zelda immobile contre Mario niveau 3, Battlefield). Sauvegarde prête :
  `~/Library/Application Support/ppcrecomp/RSBE01/test-cards/save`, produite par `save.txt --nand`. Brawl sauvegarde dans `title/00010000`, Mario
  Kart Wii dans `title/00010004`.
  Résultat (`docs/benchmarks/RSBE01.md`) : en combat, 66,9 M d'instructions par image contre 30,1 M pour Dolphin, et 43,9 % d'un cœur contre 33,7 % :
  les modules interprétés nous coûtent plus du double. En revanche plus régulier (p99 17,2 ms contre 18,6). Dans le menu, à égalité ou un peu devant.
