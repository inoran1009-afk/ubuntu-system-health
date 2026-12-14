#!/usr/bin/env bash
set -euo pipefail

HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
make -C "$HERE" clean APP=ubuntu-system-health-review >/dev/null
make -C "$HERE" APP=ubuntu-system-health-review
