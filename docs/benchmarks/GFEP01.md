# GFEP01 face à Dolphin

Produit par `tools/bench_dolphin.py GFEP01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-24 — après listes en un seul tracé, chemins lents allégés, textures utiles seulement

Commit `c1c6903+`, Apple M4, Dolphin 2609.

**map**

| | passages | instructions (M/image) | cycles (M/image) | images/s | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 19.4 (19.3–19.4) | 10.6 (10.5–10.9) | 60.0 (60.0–60.0) | 38.3 (38.0–41.3) | 6.4 (6.3–6.9) | 1.0 (1.0–1.0) | 3.6 (3.0–3.8) | 940.5 (939.4–940.8) | 2.3 (1.9–2.4) |
| dolphin | 3 | 43.0 (42.9–43.0) | 17.7 (16.4–17.8) | 59.9 (59.9–60.0) | 53.0 (52.7–53.0) | 8.8 (8.8–8.8) | 5.3 (5.1–5.7) | 4.2 (4.1–8.2) | 728.4 (728.4–728.8) | 1.5 (1.1–1.5) |

**unlimited**

| | passages | instructions (M/image) | cycles (M/image) | images/s | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 20.0 (20.0–20.1) | 5.4 (5.3–5.4) | 120.0 (120.0–120.0) | 16.7 (16.2–16.7) | 1.4 (1.3–1.4) | 8.2 (8.2–8.3) | 7.4 (7.4–7.4) | 950.5 (949.6–950.8) | 2.2 (2.0–2.4) |
| dolphin | 3 | 42.2 (41.6–42.8) | 12.7 (12.5–13.2) | 84.1 (59.9–110.4) | 42.3 (36.4–48.1) | 5.0 (4.4–6.1) | 10.5 (7.9–12.8) | 10.8 (8.0–16.1) | 733.0 (732.6–733.2) | 1.4 (1.0–1.6) |
