# Mario Kart Wii (RMCP01, EU) : notes de travail

Premier jeu Wii, commencé le 2026-12-25. **Le jeu se joue en natif**, avec l'image, le son et la manette GameCube :
licence, menus, courses jusqu'à l'arrivée et aux résultats, course à deux ou quatre en écran partagé, bataille jusqu'au résultat, démos sur
plusieurs circuits. Le jeu en ligne n'est pas prévu.
Face à Dolphin (`docs/benchmarks/RMCP01.md`), instructions par image : menu 37,4 M contre 41,1, course 42,0 contre 43,6.

Contrôles du 2026-12-25 :
- **régularité** à quatre joueurs, vitesse normale : 33,3 ms par image (le jeu passe à 30 images/s), p99 34,5 ms, pire image 40 ms ;
- **interpréteur** : quelques milliers d'instructions par image au plus, contre des dizaines de millions en natif ;
- **reproductible** : les mêmes appuis (`--input`) à deux vitesses donnent 117 s de son identiques à l'octet près, course comprise ;
- **joué par l'utilisateur** à la DualSense, 16 minutes à la résolution 4,5× : « pas un seul souci » ; p50 16,7 ms, p99 17,6 ms
  (quelques pauses de 0,5 à 2,6 s dans les menus, absentes à la relecture : fenêtre manipulée, d'après lui) ;
- **durée** : plus d'une heure dans une même course sans dérive ni blocage.

## Construire et jouer

Le disque (WBFS) est d'abord converti en RVZ par Dolphin (clic droit, « Convertir »), qui le déchiffre au passage : notre
code ne contient ni ne demande de clé. Le résultat va dans `build/discs/RMCP01.rvz`.

L'essentiel du code est dans un module, `rel/StaticR.rel`, que le jeu charge toujours au même endroit. Il est lié et
recompilé avec le reste :

```
M=rel/StaticR.rel@805102E0,809BD6E0      # où le jeu le charge, et sa bss
build/cmake/recomp/ppcrecomp emit build/discs/RMCP01.rvz build/gen-rmc --module $M
cmake --build build/cmake-rmc
python3 tools/drive.py tests/routes/RMCP01/race.txt
```

Trajets : `tests/routes/RMCP01/licence.txt` (console neuve → licence ; `--nand DIR` garde le stockage), `race.txt` (licence →
course sur le Circuit Luigi), `race-2p.txt` et `race-4p.txt` (écran partagé), `battle.txt` (bataille entière),
`race-finish.txt` (course menée
jusqu'à l'arrivée, ~6 min), `grand-prix.txt` (quatre circuits, classement final et sauvegarde, ~20 min). Stockage prêt : `~/Library/Application Support/ppcrecomp/RMCP01/test-cards/licence`.

Dans un trajet, `autorace` conduit jusqu'à l'arrivée (`tools/autorace.py`) : il enregistre le premier tour d'un adversaire et suit
sa trajectoire, sur n'importe quel circuit. Il lit la mémoire par la commande `peek` du tube :

| Quoi | Chemin de pointeurs (n = 4 × joueur) |
|---|---|
| Position du kart (x, y, z) | `809C18F8 20 n 0 8 90 4 68` |
| Progression (1,0 au départ, +1 par tour) | `809BD730 C n C` |

## Ce que le jeu a demandé

- **Dossiers et services de la console** : le dossier du titre et son parent, les fichiers de WiiConnect24
  (`/shared2/wc24`, boîtes aux lettres vides comprises) et les services `/dev/net/kd/*`, qui répondent « rien à signaler ».
  Sans eux, l'écran de sauvegarde tourne en rond.
- **Écriture du registre WPAR** : elle vide le tampon d'écriture vers le GPU. Le jeu le fait en ouvrant chaque liste
  d'affichage. Sans cela, il reste jusqu'à 31 octets, la liste déborde de son tampon et le jeu la jette :
  les visages des Mii étaient vides.
- **Rebouclage du FIFO** : après la dernière ligne du tampon, pas avant.
- **Copies de profondeur** : le format matériel 0xB est le Z16 du SDK. Le contour de la carte en vient (la profondeur du
  circuit passe par un filtre de contours).
- **Horloge** : chaque verrou de l'OS avançait l'horloge de 100 unités (1 200 cycles). Le son en prend une centaine par bloc
  de 3 ms : dans une bataille, tout le temps simulé y passait et le jeu n'affichait plus que 15 images en 500 trames.
  Un verrou coûte désormais 20, un changement de contexte 400 (`docs/optimisations.md`).
- **Opérations logiques** du mélange, exprimées en mélange ordinaire dans Aurora.
- **Lignes** : l'image en a 456, étirées sur tout l'écran. Le jeu dessine ses éclairages juste dessous (lignes 456 à
  487) : la surface de rendu doit les contenir.
- **Format 16:9** annoncé au jeu, et fenêtre de 1280 × 720.

Piège : le jeu vide le cache (`dcbi`) avant une copie de texture par simple précaution, il ne la relit pas avec le
processeur. Un essai de relecture coupait l'image entre le dessin et la copie, et effaçait le visage.

## Défauts connus

- Carte de la course : des traînées sombres dans le virage du bas, absentes chez Dolphin, y compris à la résolution
  d'origine. Le filtre additionne les écarts de profondeur entre pixels voisins (matrices indirectes, table de 32 cases).
- Menu : un fin trait vertical en haut, vers le tiers gauche.
- `/dev/es`, requête 0x14 : inconnue, sans effet visible.
- Son : interpolation linéaire, alors que la console filtre ; les voix à 12 kHz sonnent un peu plus clair.
