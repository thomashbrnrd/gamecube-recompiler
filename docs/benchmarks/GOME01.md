# GOME01 face à Dolphin

Produit par `tools/bench_dolphin.py GOME01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-25 — 2026-12-25, first measure, one run

Commit `c1e8421+`, Apple M4, Dolphin 2609.

**match**

| | passages | instructions (M/image) | cycles (M/image) | cœurs rapides (% du temps) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 1 | 119.2 (119.2–119.2) | 26.5 (26.5–26.5) | 97.0 (97.0–97.0) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 17.6 (17.6–17.6) | 22.3 (22.3–22.3) | 48.6 (48.6–48.6) | 8.1 (8.1–8.1) | 24.9 (24.9–24.9) | 3.9 (3.9–3.9) | 1001.8 (1001.8–1001.8) | 2.6 (2.6–2.6) |
| dolphin | 1 | 45.4 (45.4–45.4) | 13.6 (13.6–13.6) | 90.1 (90.1–90.1) | 59.9 (59.9–59.9) | 16.7 (16.7–16.7) | 18.6 (18.6–18.6) | 28.3 (28.3–28.3) | 34.8 (34.8–34.8) | 5.8 (5.8–5.8) | 8.9 (8.9–8.9) | 3.0 (3.0–3.0) | 861.7 (861.7–861.7) | 1.8 (1.8–1.8) |
