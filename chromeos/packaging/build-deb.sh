#!/bin/bash
# Builds dist/cloudax_<version>_all.deb for ChromeOS's Linux environment (Debian 12+). No root needed.
#   bash packaging/build-deb.sh
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION=$(python3 -c 'import cloudax; print(cloudax.VERSION)')
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
chmod 755 "$STAGE"

install -d "$STAGE/DEBIAN" "$STAGE/usr/bin" "$STAGE/usr/lib/cloudax/cloudax" "$STAGE/usr/share/applications" \
           "$STAGE/usr/lib/systemd/user" "$STAGE/usr/share/doc/cloudax"
install -m 644 cloudax/*.py "$STAGE/usr/lib/cloudax/cloudax/"
cat > "$STAGE/usr/bin/cloudax" <<'EOF'
#!/bin/sh
PYTHONPATH=/usr/lib/cloudax exec python3 -m cloudax "$@"
EOF
chmod 755 "$STAGE/usr/bin/cloudax"
install -m 644 packaging/com.axaption.CloudAx.desktop "$STAGE/usr/share/applications/"
install -m 644 packaging/cloudax-agent.service "$STAGE/usr/lib/systemd/user/"
for s in 48 256; do
  install -d "$STAGE/usr/share/icons/hicolor/${s}x${s}/apps"
  install -m 644 "packaging/icons/cloudax-$s.png" "$STAGE/usr/share/icons/hicolor/${s}x${s}/apps/com.axaption.CloudAx.png"
done
install -m 644 README.md "$STAGE/usr/share/doc/cloudax/README.md"

SIZE=$(du -sk "$STAGE/usr" | cut -f1)
cat > "$STAGE/DEBIAN/control" <<EOF
Package: cloudax
Version: $VERSION
Architecture: all
Maintainer: Axaption <support@axaption.com>
Installed-Size: $SIZE
Depends: python3 (>= 3.11), python3-gi, gir1.2-gtk-4.0, gir1.2-adw-1, python3-cryptography
Section: net
Priority: optional
Homepage: https://axaption.com
Description: CloudAx — your private device network
 Open folders shared by your Windows PC and Android phone, and share folders
 from this Chromebox with them. Devices talk directly over your network with
 TLS pinned to each device's key; nothing goes through a cloud server.
EOF

mkdir -p dist
OUT="dist/cloudax_${VERSION}_all.deb"
dpkg-deb --root-owner-group -Zxz --build "$STAGE" "$OUT" >/dev/null
echo "Built $OUT ($(du -h "$OUT" | cut -f1))"
