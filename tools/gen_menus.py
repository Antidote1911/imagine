#!/usr/bin/env python3
"""Produit src/ui/menucatalog.inc à partir de l'arborescence des menus de Photoshop.

Entrées : tools/photoshop_menus.tsv (chemin, libellé, raccourci, identifiant) et tools/menus_fr.tsv
(libellé anglais, libellé de la version française de Photoshop). Un libellé sans traduction reste en anglais ;
« Sous-menu/Libellé » donne la traduction propre à un sous-menu.
À relancer après toute modification de l'un des deux fichiers : python3 tools/gen_menus.py
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent
fr = {}
tr_file = root / "menus_fr.tsv"
if tr_file.exists():
    for line in tr_file.read_text(encoding="utf-8").splitlines():
        if "\t" in line:
            en, french = line.split("\t", 1)
            fr[en] = french.strip()

def c(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'

out = ["// Fichier produit par tools/gen_menus.py : ne pas modifier à la main.",
       "// { chemin du menu (niveaux séparés par /), libellé ou --- pour un séparateur, raccourci, identifiant,",
       "//   chemin et libellé de la version anglaise }"]
missing = 0
for line in (root / "photoshop_menus.tsv").read_text(encoding="utf-8").splitlines():
    if not line or line.startswith("#"):
        continue
    path, label, shortcut, ident = line.split("\t")
    # « - » devant le chemin : commande sans ligne de menu (raccourcis seulement), comme dans PhotoCraft
    hidden = "-" if path.startswith("-") else ""
    parts = path.lstrip("-").split("/")
    missing += sum(1 for p in parts + [label] if p != "---" and p not in fr)
    path_fr = hidden + "/".join(fr.get(p, p) for p in parts)
    out.append("{%s, %s, %s, %s, %s, %s}," % (c(path_fr), c(fr.get(parts[-1] + "/" + label, fr.get(label, label))), c(shortcut), c(ident), c(path), c(label)))
(root.parent / "src" / "ui" / "menucatalog.inc").write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"{len(out) - 3} entrées, {missing} libellés sans traduction")
