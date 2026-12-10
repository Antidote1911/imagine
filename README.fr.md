# Imagine

[English version](README.md)

Éditeur d'images à calques, en C++ 20 et Qt 6. Les panneaux sont ancrables et détachables
(Qt Advanced Docking System). L'objectif est d'aligner les fonctions de PhotoCraft, avec une interface
réactive ; l'avancement est suivi dans [todo.md](todo.md).

La ressemblance avec Photoshop est une priorité : les panneaux, les options et les outils sont organisés
comme dans Photoshop.

## État (version 0.1)

- Interface disposée comme Photoshop : barre d'options, barre d'outils (les 71 outils, 5 faits), menus complets
  en français (commandes non faites grisées), panneaux de l'espace de travail « Les indispensables »
- Documents en onglets, calques avec opacité, visibilité et 13 modes de fusion
- Pinceau et gomme (taille, dureté, opacité, flux), pression du stylet, pipette, main, zoom
- Historique de 100 états
- Ouverture des formats lus par Qt ; enregistrement en PNG, JPEG, WebP, TIFF, BMP

Limite principale : il n'y a pas encore de format à calques. Un document à plusieurs calques s'enregistre
aplati.

## Construction

Il faut CMake 3.24, un compilateur C++ 20 et Qt 6.5 ou plus récent. Qt Advanced Docking System est
téléchargé à la configuration.

```sh
./build.sh            # produit build/imagine
./build.sh --test     # compile puis lance les tests
./build.sh --sanitize --test   # avec AddressSanitizer et UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

## Organisation

| Dossier | Contenu |
|---|---|
| `src/core` | cœur sans Qt : tuiles de pixels, calques, modes de fusion, pinceau, historique |
| `src/ui` | interface Qt : fenêtre, vue du document, panneaux |
| `tests` | `core_test` (cœur) et `ui_test` (interface, hors écran) |

## Raccourcis

Ce sont ceux de Photoshop.

| Touche | Action |
|---|---|
| B, E, I, H, Z | pinceau, gomme, pipette, main, zoom |
| Espace ou bouton du milieu | déplacer la vue |
| Molette | défilement ; avec Ctrl : horizontal ; avec Alt : zoom |
| Alt + clic (pinceau) | prélever une couleur |
| [ et ] | taille du pinceau |
| X, D | permuter les couleurs, noir et blanc |
| Ctrl+Z, Ctrl+Maj+Z | annuler, rétablir |

## Menus

L'arborescence des menus est dans `tools/photoshop_menus.tsv`, ses libellés français dans
`tools/menus_fr.tsv`. Après une modification : `python3 tools/gen_menus.py`.

## Licences

Imagine est sous licence MIT ou Apache 2.0, au choix (`LICENSE-MIT`, `LICENSE-APACHE`), comme PhotoCraft.
Les éléments tiers sont listés dans `NOTICE`.

Qt Advanced Docking System est sous LGPL 2.1 ; Qt sous LGPL 3 ; les icônes Lucide sous licence ISC
(`licenses/LICENSE-lucide.txt`). L'arborescence des menus vient du catalogue de PhotoCraft (MIT ou Apache 2.0).
