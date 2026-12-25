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
