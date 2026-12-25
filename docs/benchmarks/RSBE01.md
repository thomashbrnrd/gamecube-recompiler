# RSBE01 face à Dolphin

Produit par `tools/bench_dolphin.py RSBE01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-25 — premier banc, modules interprétés

Commit `fba1c28+`, Apple M4, Dolphin 2609.
1 disturbed run(s) left out (load above 6).

**menu**

| | passages | instructions (M/image) | cycles (M/image) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 12.8 (12.8–12.9) | 9.0 (8.8–10.7) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 17.7 (17.6–17.8) | 20.3 (19.1–23.0) | 36.5 (33.7–40.9) | 6.1 (5.6–6.8) | 0.7 (0.7–1.2) | 4.2 (2.9–5.0) | 1077.0 (1076.8–1079.8) | 2.1 (1.9–3.5) |
| dolphin | 2 | 13.8 (13.7–13.8) | 9.6 (9.4–9.9) | 60.0 (59.9–60.0) | 16.7 (16.7–16.7) | 18.2 (18.1–18.3) | 22.2 (21.3–23.1) | 37.3 (36.1–38.5) | 6.2 (6.0–6.4) | 0.8 (0.8–0.8) | 4.4 (4.4–4.4) | 856.5 (856.5–856.6) | 2.0 (1.6–2.3) |

**fight**

| | passages | instructions (M/image) | cycles (M/image) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 66.9 (66.9–66.9) | 18.5 (17.7–19.9) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 17.2 (16.9–17.4) | 17.7 (17.6–19.2) | 43.9 (42.7–44.5) | 7.3 (7.1–7.4) | 13.1 (12.3–14.7) | 5.1 (4.8–6.0) | 1154.8 (1152.8–1156.6) | 2.1 (2.1–2.6) |
| dolphin | 2 | 30.1 (29.6–30.6) | 12.0 (10.2–13.9) | 59.4 (59.2–59.7) | 16.7 (16.7–16.7) | 18.6 (18.4–18.8) | 280.2 (180.4–380.1) | 33.7 (33.6–33.8) | 5.7 (5.6–5.7) | 6.0 (4.8–7.1) | 4.3 (4.1–4.4) | 1022.1 (1020.4–1023.7) | 1.8 (1.7–1.8) |
