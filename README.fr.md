# Imagine

[English version](README.md)

Éditeur d'images à calques, en C++ 20 et Qt 6. Les panneaux sont ancrables et détachables
(Qt Advanced Docking System). L'objectif est d'aligner les fonctions de PhotoCraft, avec une interface
réactive ; l'avancement est suivi dans [todo.md](todo.md).

La ressemblance avec Photoshop est une priorité : les panneaux, les options et les outils sont organisés
comme dans Photoshop.

## État (version 0.1)

- Interface disposée comme Photoshop : barre d'options, barre d'outils (les 71 outils, 15 faits), menus complets
  en français (commandes non faites grisées), panneaux de l'espace de travail « Les indispensables »
- Documents en onglets, calques avec opacité, visibilité et 13 modes de fusion ; chaque calque a sa position
  et garde ce qui sort du document (outil Déplacement)
- Calque « Arrière-plan » verrouillé comme dans Photoshop (opaque, toujours en bas ; il devient un calque par
  un clic sur son cadenas ou un double-clic)
- Groupes de calques (passe-transmission ou isolés, avec masque), ouverts ou fermés dans le panneau Calques ;
  verrous (pixels transparents, pixels de l'image, position, tout) ; plusieurs calques sélectionnés à la fois
  (Ctrl + clic, Maj + clic) pour les associer, les fusionner, les supprimer ou les déplacer
- Sélections : rectangle, ellipse, rangée, colonne, lasso, lasso polygonal ; ajouter, soustraire, intersection ;
  tout sélectionner, désélectionner, resélectionner, intervertir ; le pinceau et la gomme respectent la sélection
- Couper, copier, coller (presse-papiers du système), effacer ; remplir, pot de peinture, dégradé
- Masques de fusion : tout faire apparaître ou masquer, d'après la sélection ou la transparence, appliquer,
  supprimer, activer, lier ; ils se peignent au pinceau, à la gomme, au pot de peinture, au dégradé et par Remplir
- Transformation manuelle (échelle, rotation, inclinaison, déplacement) d'un calque ou de la sélection, avec
  répétition ; rotation paramétrée de l'image
- Outil Recadrage, taille de l'image, taille de la zone de travail, rogner, tout faire apparaître, rotation et
  symétrie de l'image ou d'un calque
- Pinceau et gomme (taille, dureté, opacité, flux), pression du stylet, pipette, main, zoom
- Historique (50 états par défaut)
- Fichiers récents, préférences (info-bulles, zoom à la molette, longueur de la liste des fichiers récents,
  états d'historique, processeur graphique), raccourcis clavier modifiables (Edition › Raccourcis clavier…)
- Affichage par la carte graphique (OpenGL), image fusionnée calculée par tuiles sur plusieurs cœurs et à
  plusieurs échelles : zoom et défilement fluides sur les grandes images
- Format à calques `.imagine` (calques, positions, masques, sélection)
- Ouverture des formats lus par Qt ; enregistrement en PNG, JPEG, WebP, TIFF, BMP (image aplatie)

## Construction

Il faut CMake 3.24, un compilateur C++ 20, zlib et Qt 6.5 ou plus récent. Qt Advanced Docking System est
téléchargé à la configuration.

```sh
./build.sh            # produit build/imagine
./build.sh --test     # compile puis lance les tests
./build.sh --sanitize --test   # avec AddressSanitizer et UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

Pour installer sur le système (programme, entrée de menu, icône, type de fichier `.imagine`, données
AppStream) :

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build
sudo cmake --install build
```

Sous Arch Linux, `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis ce dépôt
(`cd packaging/arch && makepkg -si`).

Sans carte graphique utilisable, l'affichage passe seul en mode logiciel ; la case « Utiliser le processeur graphique » des préférences (Performances) ou `IMAGINE_SOFTWARE=1` le force.

## Organisation

| Dossier | Contenu |
|---|---|
| `src/core` | cœur sans Qt : tuiles de pixels, calques, modes de fusion, sélection, pinceau, remplissages, géométrie et transformations, historique, pyramide d'affichage, format `.imagine` |
| `src/ui` | interface Qt : fenêtre, vue du document (OpenGL ou logiciel), panneaux |
| `tests` | `core_test` (cœur) et `ui_test` (interface, hors écran) |

## Raccourcis

Ce sont ceux de Photoshop.

| Touche | Action |
|---|---|
| V, M, L | déplacement, rectangle ou ellipse de sélection, lasso (Maj + lettre : outil suivant du groupe) |
| B, E, G, I, H, Z | pinceau, gomme, dégradé ou pot de peinture, pipette, main, zoom |
| Ctrl+X, Ctrl+C, Ctrl+Maj+C, Ctrl+V, Ctrl+Maj+V, Suppr | couper, copier, copier avec fusion, coller, coller en place, effacer |
| Maj+F5 ; Alt ou Ctrl + Retour arrière | remplir ; remplir avec la couleur de premier plan ou d'arrière-plan |
| C ; Entrée ou double-clic, Échap (recadrage) | outil Recadrage ; valider, annuler |
| Ctrl+Alt+I, Ctrl+Alt+C | taille de l'image, taille de la zone de travail |
| Clic, Maj + clic, Ctrl + clic sur une vignette (panneau Calques) | cibler le calque ou son masque, désactiver le masque, récupérer la sélection |
| Ctrl + clic, Maj + clic sur une ligne (panneau Calques) | ajouter un calque à la sélection, sélectionner une plage |
| Ctrl+G, Ctrl+Maj+G, Ctrl+E | associer les calques, dissocier, fusionner (avec le calque inférieur, le groupe ou les calques sélectionnés) |
| Ctrl+/ | verrouiller les calques |
| Ctrl+K, Ctrl+Alt+Maj+K | préférences, raccourcis clavier |
| Ctrl+T, Ctrl+Maj+T | transformation manuelle, répéter la dernière transformation |
| Maj, Alt, Ctrl (transformation) | inverser les proportions ou pas de 15°, depuis le centre, inclinaison sur un côté |
| Entrée ou double-clic, Échap, flèches (transformation) | valider, annuler, déplacer de 1 px (10 avec Maj) |
| Maj, Alt, Maj + Alt à l'appui (sélection) | ajouter, soustraire, intersection |
| Maj, Alt pendant le tracé (sélection) | carré ou cercle, à partir du centre |
| Entrée, Échap, Retour arrière (lasso polygonal) | fermer, abandonner, retirer le dernier point |
| Flèches (déplacement) | 1 px ; avec Maj : 10 px |
| Ctrl+A, Ctrl+D, Ctrl+Maj+D, Ctrl+Maj+I | tout sélectionner, désélectionner, resélectionner, intervertir |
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

Qt Advanced Docking System est sous LGPL 2.1 ; Qt sous LGPL 3 ; zlib sous licence zlib ; les icônes Lucide sous licence ISC
(`licenses/LICENSE-lucide.txt`). L'arborescence des menus vient du catalogue de PhotoCraft (MIT ou Apache 2.0).
