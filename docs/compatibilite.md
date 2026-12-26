# Compatibilité des jeux

Établie avec `python3 tools/try_game.py <ID>` (construit le jeu puis le joue à l'aveugle : Start, puis A toutes les 5 s) et
relue image par image. « Jusqu'où » dit ce qui a été vu, pas ce qui est garanti au-delà.

| Jeu | ID | Jusqu'où (2026-12-25) | Son | Restes connus |
|---|---|---|---|---|
| Fire Emblem: Path of Radiance | `GFEP01` | jouable (prologue, combats, sauvegardes) | validé à l'écoute | — |
| Mario Kart: Double Dash!! | `GM4P01` | jouable (course complète, 2 joueurs) | validé à l'écoute | — |
| Mario Kart Wii (Wii) | `RMCP01` | jouable à la manette GameCube (Grand Prix complet, bataille, 2 et 4 joueurs) | mesuré | traînées sur la carte ; `docs/RMCP01.md` |
| Mario Power Tennis | `GOME01` | un match se joue | mesuré | — |
| Astérix & Obélix XXL | `GAGP70` | en jeu : premier niveau, personnage à l'écran | mesuré | compresseur audio non fait ; **se fige parfois au lancement d'une partie** (1 fois sur 3) : le jeu attend un jeton du GPU (`0xCC00100E`, boucle en `80230550`) alors que plus aucun signal n'est en route |
| Gauntlet: Dark Legacy | `GUNP5D` | en jeu : la tour, premier dialogue ; menus identiques à Dolphin | non vérifié | — |
| Mario Party 6 | `GP6P01` | en jeu : une partie commence, premier plateau | non vérifié | 131 modules `.rel`, appris en jouant puis traduits |
| Super Mario Strikers | `G4QE01` | en jeu : un match | non vérifié | terrain noir pendant les premières secondes, à comparer avec Dolphin |
| Super Smash Bros. Melee | `GALP01` | en jeu : combats (Classique, Event Match) | mesuré | image environ 9 % trop large : Dolphin laisse des bords noirs, nous remplissons le 4:3 |
| Fire Emblem: Radiant Dawn (Wii) | `RFEP01` | en jeu à la manette GameCube : vidéos, tutoriel, carte du prologue, combats 3D, sauvegarde en combat relue | non vérifié | `docs/RFEP01.md` |
| Zelda: Twilight Princess | `GZ2P01` | en jeu : création de sauvegarde, premières scènes | non vérifié | — |
| Monster Hunter Tri (Wii) | `RMHP08` | vidéo d'ouverture, écran-titre | non vérifié | — |
| New Super Mario Bros. Wii (Wii) | `SMNE01` | premiers écrans | non vérifié | attend une télécommande Wii |
| Zelda: Four Swords Adventures | `G4SP01` | création de sauvegarde, histoire d'ouverture | non vérifié | — |
| Harry Potter et la Coupe de Feu | `GH4P69` | menu principal | non vérifié | — |

« Mesuré » : un niveau sonore normal a été enregistré (`--wav`), sans écoute humaine.

## À quel point c'est générique (2026-12-25)

`python3 tools/genericity.py [--save]` compte les lignes qui nomment un jeu dans le recompilateur et le moteur ; `--save` remplit la
colonne « Written for this game » de la page. **12 jeux sur 16 tournent sans rien d'écrit pour eux**, jamais plus de 0,08 % du code sinon :

| Jeu | Propre au jeu | Sans cela |
|---|---|---|
| Path of Radiance | icônes PlayStation (9 lignes) | icônes GameCube d'origine |
| Mario Kart Wii, Brawl | adresse du second programme (`tools/games.py`) | il passe dans l'interpréteur, plus lent |

- **Profil de vitesse** (PGO, `tools/record_profile.py`) : Path of Radiance, Double Dash, Mario Kart Wii, Brawl, Radiant Dawn, Mario Power Tennis. Facultatif.
- **Modules chargés en cours de partie** (Twilight Princess 623, Mario Party 6 131, Brawl 125) : interprétés la première fois, appris, puis traduits à la
  construction suivante (`docs/optimisations.md`). Ce qui n'a pas encore été joué reste lent.
- « Rien d'écrit pour lui » ne veut pas dire « marche du premier coup » : voir la liste suivante, ajoutée au fil des jeux.
- La part de code traduit n'est pas retenue comme indicateur : Mario Power Tennis aurait 27 %, à cause de données rangées dans son code.

## Ce que ces jeux ont demandé (corrections générales)

- **Boucles d'attente qui travaillent** (Harry Potter) : `while (variable) travail();`, où seule une interruption change la
  variable. L'analyse les reconnaît (`waits_for_variable`) et y livre les interruptions, sans faire sauter l'horloge.
- **Threads de repos** (Radiant Dawn) : `for (;;) travail();`, sans aucune sortie ; les interruptions y sont livrées aussi.
- **Shaders** : chaque objet dont le shader n'était pas prêt était omis, d'où des écrans noirs de plusieurs secondes à la première
  visite d'une scène. L'image attend désormais, plusieurs fils les préparent, et chaque jeu a son propre cache.
- **Adresses de palettes** (Melee) : les bits au-delà de la mémoire sont ignorés, comme sur la console.
- **Son de Twilight Princess** (microcode de la même famille que Double Dash) et zone du disque lue par New Super Mario Bros. Wii.
- **Palettes** (Gauntlet) : plus de 20 palettes à la fois en mémoire de textures ; chaque texture charge désormais la sienne.
- **528 lignes** (jeux européens en 50 Hz) : l'image était coupée à 480. Et une ligne de 512 pixels (Harry Potter) occupe
  toute la largeur de l'écran, comme sur une télévision.
- **Coordonnées de texture absentes** (Harry Potter) : lues comme zéro au lieu d'arrêter le jeu.
- **Son** : commandes AX de Melee, d'Astérix et du Pro Logic II (`docs/audio.md`).
- **Threads bâtis sur `setjmp`** (Mario Party), **mémoire virtuelle du SDK** (Strikers), disques **RVZ**, cartes mémoire
  neuves déjà formatées.

- **Tracés coplanaires** (Mario Tennis, `GXSetCoPlanar`) : les lignes et les ombres posées sur un sol prennent leur profondeur dans le plan d'un
  triangle de référence, souvent invisible. Calculée par pixel, comme sur la console : elles ne se battent plus avec le sol.

## Comparer une scène avec Dolphin

`python3 tools/compare_images.py <ID> --card CARTE [--save]` joue `tests/routes/<ID>/images.txt` (sinon `bench.txt`) des deux côtés et note chaque écran :
part des pixels semblables (écart d'au plus 16 sur 255 par couleur, en 640×480, bords noirs retirés de chaque côté, puis les deux cadres calés l'un sur l'autre : une position ou une proportion fausse ne se voit donc pas dans la note). Quatre images par écran et par
côté : les pixels qui changent de l'une à l'autre sont animés et ne sont pas notés ; la part fixe de l'écran est donnée à côté de la note. Il écrit aussi notre image, celle de Dolphin et leur différence dans `build/compare/<ID>/` :
**les regarder avant de croire une note**. `--again` recalcule sans rejouer ; `--save` met à jour la page.

Pièges : les couleurs de Dolphin arrivent brutes à l'écran, les nôtres converties depuis le sRGB : sur l'écran du MacBook (plus riche en couleurs que sRGB), l'outil en tient compte
depuis le 2026-12-26, sinon la note s'effondre (13 % au lieu de 97 %) ; un jeu dont la traduction est plus vieille que le recompilateur peut ne plus démarrer (la construction le refuse maintenant ; `python3 tools/rebuild.py` les refait tous) ; éviter les
scènes tirées au hasard (l'adversaire du mode Classique de Melee) ; les deux chargent à leur rythme, donc capturer des écrans qui attendent le joueur ; une animation lente
(compte à rebours, chronomètre) peut échapper au tri et faire baisser la note sans être un défaut ; une part fixe faible rend la note peu parlante. L'écran « Start » de
Fire Emblem a été retiré : Dolphin était resté sur le menu précédent (9,9 %, sans rapport avec le rendu).
