#!/usr/bin/env bash
# Replaces assets/certificates/cacert.pem by the bundle pinned in versions.env.
# To update: set CACERT_DATE and CACERT_SHA256 from https://curl.se/docs/caextract.html
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
. "$root/scripts/versions.env"
new=$(mktemp)
trap 'rm -f "$new"' EXIT
curl -fsSL --retry 3 -o "$new" "https://curl.se/ca/cacert-$CACERT_DATE.pem"
echo "$CACERT_SHA256  $new" | sha256sum -c -
install -m 644 "$new" "$root/assets/certificates/cacert.pem"
echo "$(grep -c 'BEGIN CERTIFICATE' "$new") root certificates, $CACERT_DATE"
