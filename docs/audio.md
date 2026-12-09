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
| `0010` | écriture, lecture | bus aux B, idem |
| `0006` | adresse | mix principal (G, D, surround) vers la RAM |
| `0011` | adresse | à valider (même adresse que le premier argument de `000E`) |
| `0009` | adresse | à valider (même adresse que `0006`) |
| `000E` | surround, sortie | sortie : G/D en 16 bits vers le tampon joué par le DMA audio |
| `000F` | — | fin de liste |
Liste typique : `0000 0002 0003 0004 0010 0006 0011 0009 000E 000F` (sans voix : sans `0002 0003`).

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
Pas fait : ITD, anti-clic, FIR, surround (S non mixé dans G/D), rééchantillonnage polyphase.
Vérifié hors écoute : `--wav` + spectrogramme (`ffmpeg … showspectrumpic`) montrent un signal musical (notes
nettes) ; une boucle de 4,5 s se répète à l'identique (musique séquencée rejouée ou défaut de flux : à écouter).
