#!/bin/bash
# Apply this fork's OpenGP5 patches (opengp5-patches/*.patch) to the opengp5 submodule; skips any already applied.
# build.sh runs it. Run it yourself before tools/simulate.py on a fresh checkout.
set -euo pipefail
cd "$(dirname "$0")/.."
for p in opengp5-patches/*.patch; do
  if git -C opengp5 apply --reverse --check "../$p" 2>/dev/null; then continue; fi   # already in
  git -C opengp5 apply "../$p" && echo "applied $p"
done
