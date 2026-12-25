# RMCP01 face à Dolphin

Produit par `tools/bench_dolphin.py RMCP01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-25 — première mesure officielle

Commit `4bd4adc`, Apple M4, Dolphin 2609.

**menu**

| | passages | instructions (M/image) | cycles (M/image) | images/s | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 37.4 (37.4–37.4) | 11.1 (10.7–12.9) | 60.0 (60.0–60.0) | 37.4 (36.8–38.5) | 6.2 (6.1–6.4) | 4.7 (4.2–4.8) | 2.6 (2.6–3.0) | 1064.5 (1064.4–1079.3) | 3.1 (2.5–3.3) |
| dolphin | 3 | 41.1 (41.0–41.1) | 11.5 (11.5–11.6) | 59.9 (59.9–59.9) | 39.3 (39.2–39.3) | 6.6 (6.5–6.6) | 6.4 (6.4–6.4) | 3.5 (3.3–3.6) | 781.1 (768.2–786.4) | 3.4 (3.0–3.4) |

**race**

| | passages | instructions (M/image) | cycles (M/image) | images/s | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 42.0 (42.0–42.7) | 13.7 (13.4–14.3) | 60.0 (60.0–60.0) | 45.6 (44.3–46.8) | 7.6 (7.4–7.8) | 5.8 (5.8–6.3) | 4.5 (2.7–4.8) | 1243.7 (1241.3–1250.3) | 3.1 (2.5–3.1) |
| dolphin | 3 | 43.6 (43.2–43.8) | 13.5 (13.5–13.6) | 59.9 (59.9–60.0) | 41.4 (40.5–41.4) | 6.9 (6.8–6.9) | 7.2 (7.2–7.5) | 5.2 (5.1–5.6) | 975.8 (936.1–977.0) | 3.4 (2.8–3.7) |

**unlimited**

| | passages | instructions (M/image) | cycles (M/image) | images/s | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 38.6 (38.2–39.4) | 11.1 (10.7–11.1) | 120.0 (120.0–120.0) | 32.3 (31.3–32.4) | 2.7 (2.6–2.7) | 17.1 (16.7–17.4) | 4.4 (2.9–4.6) | 1244.8 (1235.3–1254.5) | 3.4 (2.6–3.6) |
| dolphin | 3 | 40.4 (39.6–40.7) | 12.5 (12.2–12.6) | 120.0 (119.9–120.0) | 53.6 (53.2–53.7) | 4.5 (4.4–4.5) | 9.1 (8.9–9.2) | 4.4 (4.1–4.6) | 977.7 (977.3–977.8) | 3.1 (3.0–3.5) |
