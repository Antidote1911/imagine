#!/usr/bin/env bash
# tag_release.sh [--check] : vérifie la version préparée par le dernier commit « Release Imagine X.Y.Z » de origin/master, pose l'étiquette
# vX.Y.Z sur ce commit et la pousse ; release.yml construit et publie alors les paquets. --check : vérifie seulement.
set -euo pipefail
cd "$(dirname "$0")/.."
git fetch -q origin master
commit=$(git log -1 --first-parent --format=%H --extended-regexp --grep='^Release Imagine [0-9]+\.[0-9]+\.[0-9]+$' origin/master)
version=$(git show -s --format=%s "$commit" | sed -nE 's/^Release Imagine ([0-9]+\.[0-9]+\.[0-9]+)$/\1/p')
[[ -n $version ]] || { echo "Aucun commit de version" >&2; exit 1; }
contient() { git show "$commit:$1" | grep -F -- "$2" >/dev/null || { echo "$1 : « $2 » absent" >&2; exit 1; }; }
contient CMakeLists.txt "project(Imagine VERSION $version LANGUAGES CXX)"
contient packaging/arch/PKGBUILD "pkgver=$version"
contient packaging/windows/imagine.nsi "-DVERSION=$version "
contient packaging/linux/io.github.antidote1911.Imagine.metainfo.xml "<release version=\"$version\""
contient packaging/release-notes.md "Imagine-$version-windows-x64-setup.exe"
echo "Imagine $version (${commit:0:8}) : numéros de version concordants"
[[ ${1:-} != --check ]] || exit 0
if [[ -n $(git ls-remote --tags origin "refs/tags/v$version") ]]; then echo "v$version existe déjà"; exit 0; fi
git tag -a "v$version" "$commit" -m "Imagine $version"
git push origin "refs/tags/v$version"
