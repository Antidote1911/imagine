# Compiler Imagine

[English](building.md) · [Retour au README](../README.fr.md)

[![Build](https://img.shields.io/github/actions/workflow/status/Antidote1911/imagine/release.yml?label=build)](https://github.com/Antidote1911/imagine/actions/workflows/release.yml)

Cette page s'adresse à ceux qui veulent compiler Imagine ou modifier son code. Pour simplement l'utiliser,
télécharger une [version prête à l'emploi](https://github.com/Antidote1911/imagine/releases/latest).

## Ce qu'il faut

- CMake 3.24 ou plus récent
- des compilateurs C et C++ 20
- Qt 6.5 ou plus récent
- zlib
- libjpeg-turbo (lecture et écriture JPEG, bandes et tuiles JPEG des TIFF, paquet `libjpeg-dev` sous Ubuntu)
- libwebp avec les bibliothèques de multiplexage et de démultiplexage (`libwebp-dev` sous Ubuntu)
- libjxl et libjxl_threads pour les images JPEG XL (`libjxl-dev` sous Ubuntu)
- OpenJPEG pour les images JPEG 2000 (`libopenjp2-7-dev` sous Ubuntu)
- LibRaw (lecture des RAW, paquet `libraw-dev` sous Ubuntu)
- Sous Linux, libunwind (`libunwind-dev` sous Ubuntu) pour remonter la pile d’appels en cas de
  plantage. Sans cette bibliothèque facultative, la capture native se limite à l’instruction fautive.
- libheif avec ses décodeurs HEVC et AV1 et un encodeur AV1 pour l’export AVIF. Sous Ubuntu 24.04,
  installez `libheif-dev`, `libheif-plugin-libde265`, `libheif-plugin-dav1d` et `libheif-plugin-aomenc`.
- HarfBuzz 2.0 ou plus récent (menus OpenType)
- Little CMS 2 (profils ICC) ; téléchargé et construit si le système ne l'a pas

Qt Advanced Docking System (panneaux ancrables) et WebAssembly Micro Runtime (WAMR, modules externes) sont
téléchargés à la configuration, ainsi que PDFium (lecture des PDF) : une bibliothèque toute faite, à l'empreinte fixée,
pour Linux x86-64 et ARM64 et Windows x86-64. `-DIMAGINE_PDF=OFF` compile sans elle : Imagine écrit toujours les PDF mais
ne les ouvre plus.

## Compiler et tester

```sh
./build.sh                     # produit build/imagine
./build.sh --test              # compile puis lance les tests
./build.sh --sanitize --test   # avec AddressSanitizer et UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

Les tests d'interface utilisent le thème sombre d'Imagine et s'exécutent hors écran. Le programme de test
ignore `QT_QPA_PLATFORMTHEME` pour que les dimensions des champs et l’ordre des boutons restent
indépendants du bureau. Pour enregistrer des
captures de la fenêtre, des menus et de la boîte À propos, lancez la commande suivante. Le dossier de
destination est créé au besoin.

```sh
IMAGINE_CAPTURES=build/captures ./build/ui_test paintUndoLayers appIcon
```

Sans les noms des tests, la commande exécute toute la suite d'interface et enregistre toutes les captures.

Pour vérifier vos propres PSD et PSB, créez un fichier texte contenant un chemin absolu par ligne,
puis lancez `IMAGINE_PSD_CORPUS=chemins.txt ./build/core_test`. Le test ouvre chaque fichier, passe par
le format Imagine et réexporte en mémoire dans le format initial. Il compare les dimensions, les groupes,
les noms et les types de calques reconnus. Il vérifie aussi que le lien au tracé survit à une modification
du texte. Les fichiers d’origine restent intacts.

## Publier une version

Préparez sur `master` un commit intitulé `Release Imagine X.Y.Z`. Mettez à jour le numéro de
version dans CMake, le PKGBUILD, le fichier NSIS, les métadonnées AppStream et les notes bilingues
de `packaging/release-notes.md`. Reportez les travaux livrés dans `todo.md`.

Poussez-le, puis lancez `tools/tag_release.sh`. Le script vérifie que la version est la même partout,
pose l’étiquette `vX.Y.Z` sur ce commit et la pousse. L’étiquette démarre
[Release](https://github.com/Antidote1911/imagine/actions/workflows/release.yml), qui construit et publie
les paquets Linux et Windows. Les commits suivants attendent la prochaine version. Une étiquette existante
est laissée intacte. Si la construction échoue, relancez **Release** sur cette étiquette.

## Comparer la Galerie de filtres

Avec une compilation incluant les tests et l’interface, comparez deux séries de PNG obtenues
avec `tools/photoshop_gallery.jsx` sur la même mire opaque RVB 8 bits. Chaque dossier doit
contenir `original.png` et les 47 rendus aux réglages initiaux.

```sh
cmake --build build --target measure_gallery
./build/measure_gallery --textures serie-a serie-b > mesures.csv
```

Sans `--textures`, le CSV indique les écarts par pixel et le nombre de pixels qui varient entre
les deux passages de Photoshop. Pour un grain aléatoire, `--textures` ajoute une comparaison des
histogrammes RVB et du contraste dans quatre directions à 1, 4 et 16 pixels de distance. Comparez
chaque colonne `ecart_` à la colonne `variation_` voisine pour situer l’écart d’Imagine par rapport
aux différences entre les deux références. Les mesures sont exprimées sur 255. Une cellule vide
indique que la mire est trop petite pour cette distance.

## Analyser un rapport de plantage

Le rapport JSON indique la version, la configuration, les dernières opérations et la cible active.
Un arrêt sans signal ou exception identifiable est marqué `interrupted`. Une dernière opération
inachevée aide à reproduire le problème, sans suffire à en établir la cause. Les rapports et les
journaux temporaires se trouvent dans `diagnostics` sous le répertoire local de données d’Imagine.

Pour retrouver les lignes de code, utilisez le ZIP de symboles de la même construction ou le
fichier `.debug` du paquet Arch correspondant. L’outil vérifie l’identifiant ELF ou l’empreinte
du programme Windows avant de lancer `addr2line`. Il ne télécharge rien.

```sh
python3 tools/diagnose_crash.py rapport.json --symbols Imagine-VERSION-linux-x86_64-symbols.zip
python3 tools/diagnose_crash.py rapport.json --events 100
```

Pour Windows, utilisez le ZIP Windows et, si nécessaire, `--addr2line x86_64-w64-mingw32-addr2line`.
Un paquet reconstruit avec le même numéro de version peut avoir d’autres adresses. Conservez ses
propres symboles. Pour une compilation locale, choisissez `RelWithDebInfo` et passez le binaire
non dépouillé à `--symbols`.

## Installer sur le système

Ces commandes installent le programme, son entrée de menu, son icône, le type de fichier `.imagine` et les données
AppStream :

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build
sudo cmake --install build
```

Sous Arch Linux, `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis ce dépôt :

```sh
cd packaging/arch && makepkg -si
```

## Variables d'environnement

| Variable | Effet |
|---|---|
| `IMAGINE_LANG=en` ou `IMAGINE_LANG=fr` | impose une langue sans toucher aux préférences |
| `IMAGINE_SOFTWARE=1` | force l'affichage logiciel, sans la carte graphique |

Sans carte graphique utilisable, l'affichage passe seul en mode logiciel. La case « Utiliser le processeur
graphique » des préférences (Performances), décochée, fait la même chose que `IMAGINE_SOFTWARE=1`.

## Organisation des sources

| Dossier | Contenu |
|---|---|
| `src/core` | cœur sans Qt : tuiles de pixels, calques, modes de fusion, sélection, pinceau, remplissages, géométrie et transformations, historique, pyramide d'affichage, format `.imagine` |
| `src/ui` | interface Qt : fenêtre, vue du document (OpenGL ou logiciel), panneaux |
| `tests` | `core_test` (cœur) et `ui_test` (interface, hors écran, dans `tests/ui`) |

Les fichiers `src/ui/mainwindow*.cpp` regroupent les méthodes de `MainWindow` par sujet.
Par exemple, `mainwindowcommands.cpp` associe les commandes à leurs fonctions et
`mainwindowstates.cpp` règle leur disponibilité. Les en-têtes `mainwindow*_p.h` sont internes.

L'avancement et les écarts avec Photoshop sont suivis dans [todo.md](../todo.md).

## Menus

L'arborescence des menus est dans `tools/photoshop_menus.tsv`, ses libellés français dans `tools/menus_fr.tsv`.
Après une modification :

```sh
python3 tools/gen_menus.py
```

## Traductions

Les sources sont écrites en français ; `translations/imagine_en.ts` contient la version anglaise (Qt Linguist).
Après un changement des textes de l'interface, lancer cette commande puis remplir les nouvelles entrées :

```sh
lupdate -source-language fr_FR -locations none -no-obsolete src -ts translations/imagine_en.ts
```

Les 33 autres langues viennent des catalogues de PhotoCraft ([craft-i18n](https://github.com/storytold/craft-i18n)). Dans
`translations/languages`, elles associent aux textes anglais d'Imagine leur traduction ; un texte sans traduction reste en
anglais. Avec un clone de craft-i18n à la révision que donne `craft-i18n.rev` dans PhotoCraft, les refaire après un
changement du fichier anglais ou des menus :

```sh
python3 tools/gen_languages.py ../craft-i18n
```

## Modules externes

L'interface des modules externes est décrite dans [plugins.fr.md](plugins.fr.md).

## Licences des composants

| Composant | Licence |
|---|---|
| Qt | LGPL 3 |
| Qt Advanced Docking System | LGPL 2.1 |
| zlib | licence zlib |
| libjpeg-turbo | [IJG](../licenses/README-ijg.txt), [BSD](../licenses/LICENSE-libjpeg-turbo.txt) |
| libwebp | [BSD](../licenses/LICENSE-libwebp.txt) |
| libjxl | [BSD](../licenses/LICENSE-libjxl.txt) et [brevets](../licenses/PATENTS-libjxl.txt) |
| OpenJPEG | [BSD](../licenses/LICENSE-openjpeg.txt) |
| libheif | [LGPL 3](../licenses/LICENSE-LGPL-3.0.txt) ([GPL 3](../licenses/LICENSE-GPL-3.0.txt)) |
| libaom | [BSD](../licenses/LICENSE-aom.txt) · [AOMedia](../licenses/PATENTS-aom.txt) |
| LibRaw | LGPL 2.1 ([LGPL](../licenses/LICENSE-LGPL-2.1.txt)) |
| HarfBuzz | Old MIT ([texte](../licenses/LICENSE-harfbuzz.txt)) |
| Little CMS | MIT ([texte](../licenses/LICENSE-lcms2.txt)) |
| Profils ICC intégrés, de PhotoCraft | CC0 (domaine public) |
| WAMR | Apache 2.0 avec l'exception LLVM ([texte](../licenses/LICENSE-wamr.txt)) |
| Icônes Lucide | ISC ([texte](../licenses/LICENSE-lucide.txt)) |
| Icône Texte dynamique, de PhotoCraft | MIT ou Apache 2.0 |
| Arborescence des menus, tirée du catalogue de PhotoCraft | MIT ou Apache 2.0 |

Tous les éléments tiers sont listés dans [NOTICE](../NOTICE).
