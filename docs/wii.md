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

## Ce qui manque, dans l'ordre

1. **Lire le disque** : WBFS, puis partition chiffrée (AES-128). La clé commune de la console n'est pas à nous : elle ne va
   pas dans le dépôt ; d'où elle vient chez l'utilisateur est à décider.
2. **Recompiler les modules `.rel`** : ils tournent aujourd'hui dans l'interpréteur (Mario Party 6 en a 131). Mario Kart Wii
   aurait l'essentiel de son code dans un `.rel` (à vérifier dès que le disque se lit) : sans cela, il serait bien trop lent.
3. **Mémoire** : 64 Mio de plus (MEM2, `0x90000000`), et les registres propres à la Wii (`0xCD000000`).
4. **IOS** : le second processeur gère le disque, les sauvegardes (NAND), les réglages, l'USB. À remplacer par notre code,
   au niveau des requêtes (`IOS_Open`, `IOS_Ioctl`…), comme le son AX aujourd'hui.
5. **Manettes** : la Wiimote passe par le Bluetooth de l'IOS. Mario Kart Wii accepte la manette GameCube, déjà faite : elle
   suffit pour le premier jeu.
6. **Son** : la version Wii du microcode AX (champs en plus par rapport à `docs/audio.md`).

Premier jalon : lire le disque de Mario Kart Wii, en analyser le code (couverture, `.rel`), puis atteindre le premier écran.
