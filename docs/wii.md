# Passage à la Wii

Demandé le 2026-12-25 : une fois la GameCube bien maîtrisée, passer à la Wii, **en commençant par Mario Kart Wii**, avec
Dolphin comme référence.

## Disques de test (`~/roms/wii`)

| ID | Jeu | Format |
|---|---|---|
| `RMCP01` | Mario Kart Wii (Europe) | WBFS (secteurs de 2 Mio, une seule partition, celle du jeu, à `0xF800000`) |
| `RFEP01` | Fire Emblem: Radiant Dawn (Europe) | ISO brut (partition de mise à jour, puis celle du jeu) |
| — | Monster Hunter Tri (Europe) | ISO brut |
| — | New Super Mario Bros. Wii, Super Smash Bros. Brawl (USA) | NKit |

## Ce qui sert déjà

- Le processeur (Broadway) exécute le même code que le Gekko : décodeur, sémantique, émetteur, registres locaux.
- Le processeur graphique est le même ; le rendu, l'horloge, les interruptions, les fibres et les outils de comparaison
  avec Dolphin se réutilisent.

## État (2026-12-25)

**Mario Kart Wii joue une course** : `docs/RMCP01.md`.

| Besoin | Réponse |
|---|---|
| Disque | RVZ (`ppc::Disc`), que Dolphin produit déjà déchiffré. WBFS et ISO chiffrés : pas lus, la clé de la console n'est pas à nous |
| Modules `.rel` | liés et recompilés quand le jeu les charge à une adresse fixe (`--module CHEMIN@BASE,BSS`) ; sinon interpréteur |
| Mémoire | MEM2 (64 Mio, physique `0x10000000`) ; registres `0xCD000000`, horloge de 60,75 MHz |
| IOS | remplacé au niveau des requêtes : `runtime/ios.cpp`, stockage dans un dossier (`runtime/nand.cpp`, `--nand DIR`) |
| Manettes | manette GameCube. Bluetooth présent, sans Wiimote (`runtime/bluetooth.cpp`) |
| Son | microcode AX de la Wii (`docs/audio.md`) ; haut-parleurs des Wiimotes et compresseur ignorés |

Reste : la **Wiimote** (la plupart des autres jeux l'exigent), la lecture des disques chiffrés sans passer par Dolphin
(d'où viendrait la clé est à décider), les modules chargés à une adresse variable, le code téléchargé.
