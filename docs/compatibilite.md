# Compatibilité des jeux

Établie avec `python3 tools/try_game.py <ID>` (construit le jeu puis le joue à l'aveugle : Start, puis A toutes les 5 s) et
relue image par image. « Jusqu'où » dit ce qui a été vu, pas ce qui est garanti au-delà.

| Jeu | ID | Jusqu'où (2026-12-25) | Son | Restes connus |
|---|---|---|---|---|
| Fire Emblem: Path of Radiance | `GFEP01` | jouable (prologue, combats, sauvegardes) | validé à l'écoute | — |
| Mario Kart: Double Dash!! | `GM4P01` | jouable (course complète, 2 joueurs) | validé à l'écoute | — |
| Mario Kart Wii (Wii) | `RMCP01` | jouable à la manette GameCube (Grand Prix complet, bataille, 2 et 4 joueurs) | mesuré | traînées sur la carte ; `docs/RMCP01.md` |
| Mario Power Tennis | `GOME01` | un match se joue | mesuré | ombre mouchetée, à comparer avec Dolphin |
| Astérix & Obélix XXL | `GAGP70` | en jeu : premier niveau, personnage à l'écran | mesuré | compresseur audio non fait |
| Gauntlet: Dark Legacy | `GUNP5D` | en jeu : la tour, premier dialogue ; menus identiques à Dolphin | non vérifié | — |
| Mario Party 6 | `GP6P01` | menus, mode Party, choix des personnages | non vérifié | 131 modules `.rel` dans l'interpréteur |
| Super Mario Strikers | `G4QE01` | menus, choix des équipes | non vérifié | le joueur aveugle ne choisit pas de camp |
| Super Smash Bros. Melee | `GALP01` | menus, choix du personnage | mesuré | le joueur aveugle ne pose pas son jeton |
| Zelda: Four Swords Adventures | `G4SP01` | menus, création de sauvegarde | non vérifié | le joueur aveugle répond « No » |
| Harry Potter et la Coupe de Feu | `GH4P69` | menu principal | non vérifié | — |

« Mesuré » : un niveau sonore normal a été enregistré (`--wav`), sans écoute humaine.

## Ce que ces jeux ont demandé (corrections générales)

- **Boucles d'attente qui travaillent** (Harry Potter) : `while (variable) travail();`, où seule une interruption change la
  variable. L'analyse les reconnaît (`waits_for_variable`) et y livre les interruptions, sans faire sauter l'horloge.
- **Palettes** (Gauntlet) : plus de 20 palettes à la fois en mémoire de textures ; chaque texture charge désormais la sienne.
- **528 lignes** (jeux européens en 50 Hz) : l'image était coupée à 480. Et une ligne de 512 pixels (Harry Potter) occupe
  toute la largeur de l'écran, comme sur une télévision.
- **Coordonnées de texture absentes** (Harry Potter) : lues comme zéro au lieu d'arrêter le jeu.
- **Son** : commandes AX de Melee, d'Astérix et du Pro Logic II (`docs/audio.md`).
- **Threads bâtis sur `setjmp`** (Mario Party), **mémoire virtuelle du SDK** (Strikers), disques **RVZ**, cartes mémoire
  neuves déjà formatées.

## Comparer une scène avec Dolphin

`python3 tools/compare_images.py <ID> --card CARTE [--save]` joue `tests/routes/<ID>/images.txt` des deux côtés et note chaque écran :
part des pixels semblables (écart d'au plus 16 sur 255 par couleur, en 640×480, bords noirs retirés de chaque côté). Quatre images par écran et par
côté : les pixels qui changent de l'une à l'autre sont animés et ne sont pas notés ; la part fixe de l'écran est donnée à côté de la note. Il écrit aussi notre image, celle de Dolphin et leur différence dans `build/compare/<ID>/` :
**les regarder avant de croire une note**. `--again` recalcule sans rejouer ; `--save` met à jour la page.

Pièges : les deux chargent à leur rythme, donc capturer des écrans qui attendent le joueur ; une animation lente
(compte à rebours, chronomètre) peut échapper au tri et faire baisser la note sans être un défaut ; une part fixe faible rend la note peu parlante. L'écran « Start » de
Fire Emblem a été retiré : Dolphin était resté sur le menu précédent (9,9 %, sans rapport avec le rendu).
