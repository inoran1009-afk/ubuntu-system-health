#!/usr/bin/env bash
set -eu

key_file="$HOME/.config/ubuntu-system-health/hgsdk.key"
install -d -m 700 "$(dirname "$key_file")"

python3 - "$key_file" <<'PY'
import getpass
import os
import sys
import tempfile

path = sys.argv[1]
key = getpass.getpass("Honeygain SDK API key (input hidden): ").strip()
if not key:
    raise SystemExit("No key entered; nothing was changed.")
confirm = getpass.getpass("Confirm API key: ").strip()
if key != confirm:
    raise SystemExit("The entries did not match; nothing was changed.")

directory = os.path.dirname(path)
fd, temp_path = tempfile.mkstemp(prefix=".hgsdk-key-", dir=directory)
try:
    os.fchmod(fd, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(key + "\n")
    os.replace(temp_path, path)
except Exception:
    try:
        os.unlink(temp_path)
    except OSError:
        pass
    raise
print("API key saved with mode 600; it was not printed.")
PY
