#!/bin/sh
# Creates a key that signs updates of the Windows client, and adds its public
# half to RegisterUI/Updater/update-keys.pem, which is built into the client.
#
#   scripts/new-update-key.sh ~/somewhere/doublecheck-update-key.pem
#
# openssl asks for a passphrase to protect the file with. Whoever has the file
# and the passphrase can install programs as SYSTEM on every machine with
# DoubleCheck: keep both out of the repository, and a copy of the file offline.
# Without the key there are no more automatic updates; a second key made
# beforehand, whose file is kept elsewhere, takes over then. How GitHub gets the
# key: docs/development.md, Releases.
set -eu

[ $# -eq 1 ] || { sed -n '2,13p' "$0"; exit 2; }
key=$1
keys=$(cd "$(dirname "$0")/.." && pwd)/RegisterUI/Updater/update-keys.pem
[ ! -e "$key" ] || { echo "$key exists already" >&2; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)
case "$(cd "$(dirname "$key")" && pwd)/" in
    "$root"/*) echo "Keep the key outside the repository" >&2; exit 1 ;;
esac

umask 077
trap '[ $? -eq 0 ] || { rm -f "$key"; echo "No key was created. Try again." >&2; }' EXIT
echo "Choose a passphrase of at least 12 characters. It is asked for three times; nothing shows while you type."
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -aes256 -out "$key"
echo "The passphrase once more, to read the public key:"
public=$(openssl pkey -in "$key" -pubout)
printf '\n%s\n' "$public" >> "$keys"
echo "Created $key. Its public key is in $keys: commit that file."
