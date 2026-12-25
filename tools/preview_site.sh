#!/bin/sh
# Serves docs/ as GitHub Pages builds it, on http://localhost:8767/gamecube-recompiler/ (or $PORT). Needs Docker; the first run installs Jekyll.
cd "$(dirname "$0")/.." || exit 1
exec docker run --rm -p "127.0.0.1:${PORT:-8767}:4000" -v "$PWD/docs:/site:ro" -v mako-pages-gems:/usr/local/bundle -w /tmp \
  -e PAGES_REPO_NWO=thomashbrnrd/gamecube-recompiler ruby:3.3 sh -c '
    printf "source \"https://rubygems.org\"\ngem \"github-pages\", group: :jekyll_plugins\ngem \"webrick\"\n" > Gemfile
    bundle install --quiet && exec bundle exec jekyll serve -s /site -d /tmp/site -H 0.0.0.0 --force_polling'
