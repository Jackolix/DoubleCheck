#!/bin/sh
# Signs a client MSI, so that machines accept it as an update.
#
#   scripts/sign-client.sh 2.7.0 DoubleCheck-2.7.0.msi KEY FOLDER
#
# Writes update.txt (version, size and SHA-256 of the MSI) and update.sig (the
# signature of update.txt) to FOLDER. Releases use scripts/publish-release.sh.
set -eu

[ $# -eq 4 ] || { sed -n '2,7p' "$0"; exit 2; }
version=$1 msi=$2 key=$3 folder=$4

echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || { echo "Not a version: $version" >&2; exit 1; }
[ "$(head -c 8 "$msi" | od -An -tx1 | tr -d ' \n')" = d0cf11e0a1b11ae1 ] || { echo "Not an MSI: $msi" >&2; exit 1; }
# The same text as server/internal/clientmsi and DoubleCheckUpdate.cpp
printf 'DoubleCheck client update 1\nversion %s\nsize %s\nsha256 %s\n' "$version" \
    "$(wc -c < "$msi" | tr -d ' ')" "$(openssl dgst -sha256 -r "$msi" | cut -d' ' -f1)" > "$folder/update.txt"
openssl dgst -sha256 -sign "$key" -out "$folder/update.sig" "$folder/update.txt"
"$(dirname "$0")/verify-client.sh" "$msi" "$folder"
