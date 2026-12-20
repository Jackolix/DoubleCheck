#!/usr/bin/env bash
# Tells CI which components a commit changes, as lines "server=true" for
# $GITHUB_OUTPUT. Run it in a checkout with the full history.
#
#   scripts/changed-components.sh <base>   compare HEAD with the commit <base>
#   scripts/changed-components.sh          no base: everything counts as changed
#
# When a component starts to use files of another folder, add them here.
set -euo pipefail

# shellcheck disable=SC2034  # read as ${!component}
{
server='^(server|api)/'
web='^(web|api)/'
client='^(windows-credential-provider|RegisterUI|installer)/|^(Directory\.Build\.targets|\.gitmodules|\.gitattributes|LICENSE|THIRD_PARTY_NOTICES\.txt)$'
image='^(server|web|api)/|^(Dockerfile|\.dockerignore|LICENSE|THIRD_PARTY_NOTICES\.txt)$'
}
# A change to CI itself tests everything.
all='^(\.github/workflows/ci\.yml|scripts/changed-components\.sh)$'

base=${1:-}
if [ -n "$base" ]; then
  files=$(git diff --name-only --no-renames "$base" HEAD)
  echo "Changed since $base:" >&2
  echo "${files:-(nothing)}" >&2
fi

for component in server web client image; do
  if [ -z "$base" ] || grep -qE "${!component}|$all" <<<"$files"; then
    echo "$component=true"
  else
    echo "$component=false"
  fi
done
