#!/usr/bin/env bash
# Écrit l'include NSIS des fichiers installés (macro RemoveInstalledFiles), à partir du dossier Imagine de l'archive :
# l'installateur s'en sert pour remplacer la version précédente, le désinstalleur pour ne supprimer que ce qu'il a
# installé (jamais tout le dossier choisi).
# Usage : filelist.sh <dossier Imagine> <sortie.nsh>
set -euo pipefail
src=$1
out=$2
win() { printf '%s' "$1" | tr '/' '\\'; }
{
    echo '!macro RemoveInstalledFiles'
    while IFS= read -r -d '' entry; do
        name=${entry#"$src"/}
        if [[ -d $entry ]]; then
            echo "  RMDir /r \"\$INSTDIR\\$(win "$name")\""
        elif [[ -f $entry ]]; then
            echo "  Delete \"\$INSTDIR\\$(win "$name")\""
        fi
    done < <(find "$src" -mindepth 1 -maxdepth 1 -print0 | sort -z)
    echo '!macroend'
} > "$out"
