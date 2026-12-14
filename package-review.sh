#!/usr/bin/env bash
set -euo pipefail

HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
VERSION="$(tr -d '\r\n' < "$HERE/VERSION")"
ARCH="amd64"
STAGE="$(mktemp -d)"
trap 'rm -rf -- "$STAGE"; rm -f -- "$HERE/ubuntu-system-health-review"' EXIT

bash "$HERE/build-review.sh"
ROOT="$STAGE/ubuntu-system-health"
install -D -m 755 "$HERE/ubuntu-system-health-review" "$ROOT/usr/lib/ubuntu-system-health/ubuntu-system-health"
install -D -m 755 /dev/stdin "$ROOT/usr/bin/ubuntu-system-health" <<'LAUNCHER'
#!/bin/sh
exec /usr/lib/ubuntu-system-health/ubuntu-system-health "$@"
LAUNCHER
install -D -m 644 "$HERE/ubuntu-system-health.desktop" "$ROOT/usr/share/applications/ubuntu-system-health.desktop"
install -D -m 644 "$HERE/README-review.txt" "$ROOT/usr/share/doc/ubuntu-system-health/README-review.txt"

mkdir -p "$ROOT/DEBIAN"
cat > "$ROOT/DEBIAN/control" <<CONTROL
Package: ubuntu-system-health
Version: $VERSION
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: Ubuntu System Health <noreply@users.noreply.github.com>
Depends: libc6 (>= 2.35), libgtk-3-0
Description: Local system health monitor with optional Honeygain SDK
 A GTK utility showing local CPU, memory, disk, uptime, and network interface
 status. Honeygain bandwidth sharing remains opt-in and can be disabled in-app.
CONTROL

mkdir -p "$HERE/dist"
dpkg-deb --root-owner-group --build "$ROOT" "$HERE/dist/ubuntu-system-health_"$VERSION"_"$ARCH".deb"
echo "Created: $HERE/dist/ubuntu-system-health_"$VERSION"_"$ARCH".deb"
