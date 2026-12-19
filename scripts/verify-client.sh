#!/bin/sh
# Checks like the updater does that a client MSI is signed with one of the keys
# in RegisterUI/Updater/update-keys.pem.
#
#   scripts/verify-client.sh DoubleCheck-2.7.0.msi FOLDER
#
# FOLDER has update.txt and update.sig (see sign-client.sh).
set -eu

[ $# -eq 2 ] || { sed -n '2,7p' "$0"; exit 2; }
msi=$1 folder=$2
keys=$(cd "$(dirname "$0")/.." && pwd)/RegisterUI/Updater/update-keys.pem

grep -qx "sha256 $(openssl dgst -sha256 -r "$msi" | cut -d' ' -f1)" "$folder/update.txt" ||
    { echo "update.txt is not about $msi" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
awk -v folder="$work" '/^-----BEGIN PUBLIC KEY-----/ { n++; on = 1 } on { print > (folder "/" n ".pem") } /^-----END PUBLIC KEY-----/ { on = 0 }' "$keys"
for key in "$work"/*.pem; do
    [ -e "$key" ] || { echo "There is no key in $keys (scripts/new-update-key.sh)" >&2; exit 1; }
    if openssl dgst -sha256 -verify "$key" -signature "$folder/update.sig" "$folder/update.txt" > /dev/null 2>&1; then
        echo "Signed: $(sed -n 2p "$folder/update.txt"), $(sed -n 4p "$folder/update.txt")"
        exit 0
    fi
done
echo "The signature is not from a key in $keys" >&2
exit 1
