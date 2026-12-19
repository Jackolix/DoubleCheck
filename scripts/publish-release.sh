#!/bin/sh
# Publishes a release. Pushing the tag vX.Y.Z made GitHub build the MSI and a
# draft of the release. This signs that MSI with the key on this computer and
# publishes the draft; GitHub then builds the server with the signed MSI in it.
#
#   scripts/publish-release.sh 2.7.0 ~/somewhere/doublecheck-update-key.pem
#
# Write the release notes into the draft first.
set -eu

[ $# -eq 2 ] || { sed -n '2,8p' "$0"; exit 2; }
version=$1 key=$2 tag=v$1
cd "$(dirname "$0")/.."

[ "$(gh release view "$tag" --json isDraft --jq .isDraft)" = true ] || { echo "$tag is not a draft" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
gh release download "$tag" --pattern "DoubleCheck-$version.msi" --dir "$work"
scripts/sign-client.sh "$version" "$work/DoubleCheck-$version.msi" "$key" "$work"
gh release upload "$tag" "$work/update.txt" "$work/update.sig"
gh release edit "$tag" --draft=false --latest
echo "Published. GitHub now builds the server: gh run list --workflow Release"
