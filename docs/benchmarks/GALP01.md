# GALP01 face à Dolphin

Produit par `tools/bench_dolphin.py GALP01 --save` ; médiane (min–max). Méthode : en-tête du script.

## 2026-12-25 — 2026-12-25, first measure, one run

Commit `c1e8421+`, Apple M4, Dolphin 2609.

**fight**

| | passages | instructions (M/image) | cycles (M/image) | cœurs rapides (% du temps) | images/s | durée d'image p50 (ms) | p99 (ms) | pire (ms) | CPU (% d'un cœur) | CPU (ms/image) | énergie CPU (mJ/image) | GPU (ms/image) | mémoire (Mo) | charge machine |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ours | 1 | 31.7 (31.7–31.7) | 16.0 (16.0–16.0) | 21.1 (21.1–21.1) | 60.0 (60.0–60.0) | 16.7 (16.7–16.7) | 18.1 (18.1–18.1) | 21.2 (21.2–21.2) | 44.5 (44.5–44.5) | 7.4 (7.4–7.4) | 3.0 (3.0–3.0) | 3.7 (3.7–3.7) | 944.7 (944.7–944.7) | 2.5 (2.5–2.5) |
| dolphin | 1 | 25.3 (25.3–25.3) | 9.7 (9.7–9.7) | 83.1 (83.1–83.1) | 58.2 (58.2–58.2) | 16.6 (16.6–16.6) | 20.0 (20.0–20.0) | 403.6 (403.6–403.6) | 28.3 (28.3–28.3) | 4.9 (4.9–4.9) | 5.1 (5.1–5.1) | 3.0 (3.0–3.0) | 807.9 (807.9–807.9) | 1.5 (1.5–1.5) |
