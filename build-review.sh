#!/usr/bin/env bash
set -euo pipefail

HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
KEY_FILE="${HGSDK_KEY_FILE:-$HOME/.config/ubuntu-system-health/hgsdk.key}"
HEADER="$HERE/review_key.h"

python3 - "$KEY_FILE" "$HEADER" <<'PY'
import json
import os
import pathlib
import stat
import sys

source = pathlib.Path(sys.argv[1])
target = pathlib.Path(sys.argv[2])
st = source.stat()
if not stat.S_ISREG(st.st_mode) or st.st_uid != os.getuid() or st.st_mode & 0o077:
    raise SystemExit("API key file must be owned by this user and mode 600.")
key = source.read_text(encoding="utf-8").strip()
if not key:
    raise SystemExit("API key file is empty.")
fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
with os.fdopen(fd, "w", encoding="utf-8") as f:
    f.write("#define HGSDK_REVIEW_KEY " + json.dumps(key) + "\n")
PY

cleanup() { rm -f -- "$HEADER"; }
trap cleanup EXIT

make -C "$HERE" clean APP=ubuntu-system-health-review >/dev/null
make -C "$HERE" APP=ubuntu-system-health-review
