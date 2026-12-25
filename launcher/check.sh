#!/bin/sh
# Checks the launcher's code: Biome for the page, clang-format for the C++ (its warnings come with build.sh). --fix corrects what it can.
set -e
cd "$(dirname "$0")"
if [ "$1" = --fix ]; then biome="check --write" format=-i; else biome=check format="--dry-run --Werror"; fi
npx --yes @biomejs/biome@2.6.12 $biome web
xcrun clang-format $format main.cpp shell_mac.mm shell.hpp disc.cpp disc.h
