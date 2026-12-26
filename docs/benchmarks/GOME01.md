# GOME01 face à Dolphin

Produit par `tools/bench_dolphin.py GOME01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-25 — 2026-12-25, first measure, one run

Commit `c1e8421+`, Apple M4, Dolphin 2609.

**match**

| | passages | instructions (M/image) | cycles (M/image) | cœurs rapides (% du temps) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 1 | 119.2 (119.2–119.2) | 26.5 (26.5–26.5) | 97.0 (97.0–97.0) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 17.6 (17.6–17.6) | 22.3 (22.3–22.3) | 48.6 (48.6–48.6) | 8.1 (8.1–8.1) | 24.9 (24.9–24.9) | 3.9 (3.9–3.9) | 1001.8 (1001.8–1001.8) | 2.6 (2.6–2.6) |
| dolphin | 1 | 45.4 (45.4–45.4) | 13.6 (13.6–13.6) | 90.1 (90.1–90.1) | 59.9 (59.9–59.9) | 16.7 (16.7–16.7) | 18.6 (18.6–18.6) | 28.3 (28.3–28.3) | 34.8 (34.8–34.8) | 5.8 (5.8–5.8) | 8.9 (8.9–8.9) | 3.0 (3.0–3.0) | 861.7 (861.7–861.7) | 1.8 (1.8–1.8) |

## 2026-12-26 — code loaded in play translated, game profile

Commit `d10205f+`, Apple M4, Dolphin 2609.

**match**

| | passages | instructions (M/image) | cycles (M/image) | cœurs rapides (% du temps) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 3 | 38.0 (38.0–39.6) | 11.9 (11.7–12.7) | 96.4 (96.3–97.7) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 17.3 (17.2–17.7) | 18.5 (17.7–18.6) | 35.4 (33.7–37.0) | 5.9 (5.6–6.2) | 7.3 (6.9–7.7) | 4.5 (4.2–4.5) | 1008.6 (1006.8–1009.0) | 1.6 (1.5–2.8) |
| dolphin | 3 | 45.3 (45.3–45.6) | 11.6 (11.6–14.4) | 90.7 (90.5–91.2) | 59.9 (59.5–60.0) | 16.7 (16.6–16.7) | 18.9 (18.1–20.6) | 20.8 (19.5–198.5) | 36.3 (33.8–36.9) | 6.1 (5.7–6.2) | 6.7 (6.7–10.0) | 4.1 (2.8–4.5) | 857.3 (856.3–857.9) | 1.6 (1.5–1.7) |
