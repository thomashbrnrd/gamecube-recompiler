# Audio : chemin et microcode AX (relevé sur GFEP01, 2026-12-09)

Tout ce qui suit a été lu dans les listes et les blocs que le jeu envoie (trace `PPC_TRACE_AX=1`), pas recopié
d'un autre émulateur. Les points incertains sont marqués « à valider ».

## Chemin du son
1. Toutes les 5 ms, la bibliothèque AX du jeu (rappel du DMA audio) compile une **liste de commandes** et
   l'envoie au DSP : mail `0xBABE0000 | taille`, puis mail `adresse de la liste`.
2. Le microcode traite la liste puis répond `0xDCD10001` avec l'interruption DSP ; le rappel « resume » du jeu
   (`8026C0E4`) marque la trame comme traitée. Sans cette réponse, la boucle audio s'arrête après une liste.
3. La liste se termine par une commande de sortie : 160 trames stéréo 16 bits (5 ms à 32 kHz) dans un tampon
   en RAM, que le jeu joue ensuite par le DMA audio (registres DSP `0x5030`/`0x5032`/`0x5036`).
4. Le lecteur vidéo THP mixe lui-même son audio dans ce tampon ; c'est pourquoi le son des vidéos marchait
   avant le mixage AX.
5. `runtime/hw.cpp` lit chaque bloc DMA au début de sa lecture et le passe à SDL3 (`--render`) ou à un fichier
   (`--wav`).

## Commandes vues (mots de 16 bits, adresses sur 32 bits)
| Code | Arguments | Rôle (déduit) |
|---|---|---|
| `0000` | adresse | initialisation : 36 mots à zéro (valeurs de départ des bus), puis pointeurs |
| `0002` | adresse | tête de la liste des voix (PB chaînés par leur premier mot) |
| `0003` | — | traiter la liste des voix |
| `0004` | écriture, lecture | bus aux A : écrit vers l'effet du CPU, relit son retour (tampons tournants par 3) |
| `0010` | écriture, lecture | bus aux B, idem ; `0005` dans les microcodes plus anciens (Melee) |
| `0006` | adresse | mix principal (G, D, surround) vers la RAM |
| `0007` | adresse | part du surround de la trame précédente (écrit par `000E`), le même à gauche et à droite |
| `0011` | adresse | idem, en opposition de phase (−S à gauche, +S à droite) |
| `0009` | adresse | ajoute au mix principal le tampon de `0006`, relu en RAM |
| `0013` | 6 adresses | Pro Logic II (Harry Potter) : écrit le bus aux A, puis le surround du bus aux B ; relit quatre voies vers main G, main D, aux B G, aux B D |
| `0012` | seuil, trames, table | compresseur (Astérix) : non fait |
| `000E` | surround, sortie | sortie : G/D en 16 bits vers le tampon joué par le DMA audio |
| `000F` | — | fin de liste |
Liste typique : `0000 0002 0003 0004 0010 0006 0011 0009 000E 000F` (sans voix : sans `0002 0003`) ;
Melee : `0000 0007 0002 0003 0004 0005 000E 000F` (pas de passage du mix principal par la RAM).

## Bloc de voix (PB), en mots de 16 bits
| Mot | Champ |
|---|---|
| 0–1 | voix suivante (adresse) |
| 2–3 | adresse de ce bloc |
| 4 | sélection du rééchantillonnage (2 = aucun) |
| 5 | sélection des coefficients |
| 6 | contrôle du mixeur (`0x000B` observé) |
| 7 | état (1 = en lecture) |
| 8 | type (0 = normal, 1 = flux : l'historique ADPCM est gardé à la boucle) |
| 9–26 | 9 bus × (volume, delta par échantillon) : G, D, S, aux A G/D/S, aux B G/D/S (ordre à valider) |
| 27–33 | ITD (drapeau, tampon, décalages) |
| 34–38 | nombre de mises à jour par milliseconde ; 39–40 adresse de la liste (mot, valeur) |
| 41–49 | anti-clic (non utilisé ici) |
| 50–51 | enveloppe : volume courant (`0x7FFF` = 1), delta |
| 52–54 | filtre FIR (non utilisé ici) |
| 55 | boucle ; 56 format (`0x00` ADPCM, `0x0A` PCM16, `0x19` PCM8) |
| 57–58 / 59–60 / 61–62 | adresses de boucle / fin / lecture (en ARAM ; en demi-octets pour l'ADPCM) |
| 63–78 | 8 paires de coefficients ADPCM |
| 79–82 | gain, prédicteur+échelle, yn1, yn2 |
| 83–84 | ratio 16.16 (`0x8000` = voix à 16 kHz) ; 85 fraction ; 86–89 derniers échantillons |
| 90–92 | prédicteur et historique à la boucle |
Les blocs sont espacés de `0x1A0` octets ; la partie CPU de la voix suit le bloc DSP.

## État de l'implémentation (`runtime/ax.cpp`)
Fait : liste des voix, ADPCM / PCM16 / PCM8 depuis l'ARAM, boucle et arrêt, rééchantillonnage linéaire,
enveloppe et volumes avec rampes, mises à jour par milliseconde, bus aux A/B vers le CPU et retour, sortie.
Pas fait : ITD, anti-clic, FIR, compresseur, rééchantillonnage polyphase.
Vérifié hors écoute : `--wav` + spectrogramme (`ffmpeg … showspectrumpic`) montrent un signal musical (notes
nettes) ; une boucle de 4,5 s se répète à l'identique (musique séquencée rejouée ou défaut de flux : à écouter).

## AX sur Wii (relevé sur RMCP01, 2026-12-25)

Une liste toutes les 3 ms (96 échantillons à 32 kHz). Arguments en octets après le mot de commande :

| Commande | Octets | Effet |
|---|---|---|
| 00 | 4 | début : bus à zéro |
| 01, 02 | 4 | surround précédent ajouté aux deux voies, en phase ou en opposition |
| 04 | 4 | voix : adresse du premier bloc |
| 05, 06, 07 | 10 | aux A, B, C : volume, adresse d'écriture, adresse de retour |
| 08, 09 | 26 | aux avec mixage de haut niveau (pas vu en jeu) |
| 0A | 8 | compresseur (ignoré) |
| 0B, 0C | 10 | sortie : volume, surround, stéréo (0C : Pro Logic II) |
| 0D | 16 | haut-parleurs des Wiimotes (ignoré) |
| 0E | 0 | fin |

Bloc de voix : comme sur GameCube, avec un contrôle du mixeur sur deux mots (6-7) qui décale la suite : état au mot 8, type
au 9, mixage de 10 à 33 (12 bus, volume puis pas : L, R, AL, AR, BL, BR, CL, CR, S, AS, BS, CS), enveloppe en 53-54. À
partir du mot 55, rien ne change. Pas de mises à jour par milliseconde. Les échantillons sont lus en RAM (adresses physiques).

## Microcode JAudio (« Zelda » chez Dolphin ; Mario Kart: Double Dash!!, relevé le 2026-12-10)
Reconnu par son empreinte (`0x2FCDF1EC`, octets du microcode en RAM : `crc ^= octet ; crc = rotl(crc, 3)`).
Référence de comportement : le HLE de Dolphin (lu, pas recopié ; GPL).
- Amorçage : `DCD10000` (avec interruption) puis `F3551111`.
- Commande : un mail « nombre de mots », puis les mots ; le premier a le bit 31, commande = bits 24-30,
  numéro de synchro = bits 16-31. Accusé : `DCD10004` (interruption) puis `F3550000 | synchro`.
  - `01` : nombre de voix (16 bits bas), puis blocs de voix, tables (rééchantillonnage +0, motifs +0x200,
    sinus +0x400), coefficients AFC (16 paires), blocs de réverbération.
  - `02` : rendre N trames (bits 16-23), volume de sortie (16 bits bas, 4.12), adresses gauche et droite.
    Pour chaque trame, le jeu libère les voix par groupes de 16 (mail à 16 bits bas nuls, puis
    `groupe << 16 | bits d'activation`). Accusé `FF00 | trame` par trame, `DCD10005` à la fin, puis le
    microcode attend `CDD10003` pour reprendre les commandes.
  - `00 03 0A 0B 0C 0D 0F` : sans effet, accusés.
- Trame : 0x50 échantillons 16 bits par voie, écrits en big-endian, les adresses avancent de 0xA0.
- Bloc de voix : 0xC0 mots, seuls les 0x80 premiers sont réécrits. Sources : carré, dent de scie, motifs,
  AFC 9 octets / 16 échantillons (et 5 octets en 2 bits), PCM8 / PCM16 depuis l'ARAM, PCM16 depuis la RAM.
  Rééchantillonnage à 4 points (64 phases de coefficients du jeu), passe-bas, biquad, 6 voies à rampe vers
  des tampons de mixage nommés par leur adresse DSP, ou mixage « Dolby » sur 4 haut-parleurs (table de sinus).
  Réverbération : 4 lignes circulaires en RAM, filtre à 8 coefficients.
- Implémentation : `runtime/dac.cpp` (protocole), `runtime/dac_mixer.cpp` (mixage). Pas vérifié : la
  réverbération et le mixage Dolby, faute de comparaison avec Dolphin.
