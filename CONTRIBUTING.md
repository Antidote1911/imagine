# Imagine

Éditeur d'images à calques en C++ 20 et Qt 6 (panneaux : Qt Advanced Docking System). L'avancement et
l'inventaire des fonctions sont dans `todo.md`.

## Priorité : un portage fidèle de PhotoCraft

PhotoCraft (clone dans `../photocraft`, en Rust) est la seule référence : Imagine en est le portage en C++ et Qt. Noms
des outils, réglages de base, plages des curseurs, calculs et boîtes sont les siens, sauf ses bugs. L'organisation, que
PhotoCraft reprend de Photoshop, reste la même :

- **Outils** : mêmes outils, même ordre dans la barre d'outils, mêmes groupes (outils cachés sous un même
  bouton), mêmes raccourcis clavier, mêmes touches de modification.
- **Barre d'options** : en haut, sous les menus ; elle montre les options de l'outil actif, dans le même
  ordre que Photoshop.
- **Panneaux** : mêmes panneaux, mêmes noms, même contenu et même disposition des commandes à l'intérieur ;
  disposition par défaut de l'espace de travail « Les indispensables ».
- **Menus** : même arborescence, même ordre, mêmes séparateurs, mêmes raccourcis (catalogue : section 3 de
  `todo.md`).
- **Boîtes de dialogue** : mêmes réglages, mêmes noms, même ordre.
- **Vocabulaire** : celui de la version française de Photoshop (calque, masque de fusion, tracé, forme…).

En cas de doute, la référence est PhotoCraft (règles dans `crates/engine-core/src/cmd/`, `crates/algo/src/`,
`crates/color/src/`), pas une idée plus simple ou plus commode. Quand Qt règle déjà un problème que PhotoCraft implante à la main
(texte, polices, widgets, saisie…), on garde la version de Qt. La dernière révision examinée est `ddaf9d7ebd`
(PhotoCraft 0.24.6, 27 décembre 2026). On ne grise pas une fonction et on ne laisse pas un écart par
prudence. Tout écart qui reste est noté dans `todo.md` avec sa raison.

## Règles de l'interface

- Une fonction de Photoshop qui n'est pas encore faite reste **présente et grisée** à sa place (commande de
  menu, outil, bouton de panneau, réglage de la barre d'options). On ne la retire pas et on ne la remplace
  pas par autre chose.
- **Menus** : l'arborescence est dans `tools/photoshop_menus.tsv`, les libellés français dans
  `tools/menus_fr.tsv`. `python3 tools/gen_menus.py` produit `src/ui/menucatalog.inc` (ne pas le modifier à
  la main). Pour rendre une commande active : ajouter son identifiant dans `MainWindow::handlers()`. Un chemin précédé de
  `-` donne une commande sans ligne de menu (raccourci seulement), comme celles que PhotoCraft garde hors des menus.
- **Outils** : la table est dans `src/ui/toolstate.cpp` (nom français, icône, touche, `done`), les groupes
  de la barre d'outils dans `toolGroups()`. Un outil fait passe à `done = true` et reçoit sa page dans
  `src/ui/optionsbar.cpp`.
- **Icônes** : fichiers SVG du jeu Lucide dans `resources/icons` (licence ISC), chargés par `icons::get()`.
- **Panneaux** : créés dans `MainWindow::createDocks()` dans la disposition « Les indispensables ». Changer
  les panneaux demande d'augmenter `kLayoutVersion`, sinon l'ancienne disposition enregistrée est relue.
- **ADS** : version v5.1.1 avec les deux correctifs de `cmake/patch-qtads.cmake` (les mêmes que dans
  Hydra64 et DollyDbg ; un correctif ajouté ici est à reporter là-bas).

## Affichage et calcul

- Les pixels sont calculés sur le processeur, par tuiles (`src/core`) : c'est la seule source de vérité pour
  l'enregistrement, la fusion et l'export. La carte graphique sert à l'affichage et aux aperçus en direct.
- Hors du RVB 8 bits, chaque tuile garde aussi les valeurs exactes du document (`core/nativepixels.h`) : un calcul les
  modifie par les fonctions `…native`, ou en 8 bits et `Session::commit` ne convertit alors que les pixels changés.
- Au repos, une tuile de masque ou de couche alpha ne garde qu'une valeur par pixel (`Tile::gray`) : la lire par
  `readCoverage`, `readRect` ou `at()`, jamais par `px`, qui est alors vide.
- La vue lit l'image fusionnée dans une pyramide (`core/pyramid.h`) et la dessine par `GlView` (OpenGL ou
  OpenGL ES 2 : nuanceurs compatibles avec les deux) ou par QPainter en repli. Toute modification de pixels
  passe par `Session::pixelsChanged`, qui invalide les tuiles touchées.
- Les tests tournent hors écran, donc en affichage logiciel. Pour contrôler l'affichage par la carte
  graphique : `./build/imagine --capture fenetre.png image.png`.

## Suivi

- `todo.md` est tenu à jour à chaque changement : cocher ce qui est fait (section de la base, outils,
  commandes de menu), mettre à jour la ligne « Avancement », noter tout écart avec Photoshop dans
  « Écarts qui restent ».
- `README.md` (anglais, version par défaut) et `README.fr.md` (français) présentent le logiciel à l'utilisateur
  final : courts, sans détail technique. Le détail va dans `docs/`, en anglais (`.md`) et en français (`.fr.md`) :
  `features` (liste des fonctions), `shortcuts` (raccourcis), `plugins` (modules externes), `building`
  (compilation, sources, traductions). Les deux langues sont mises à jour ensemble.
- Site GitHub Pages : accueil dans `site/` (`home.html`, textes anglais et français dans `texts.json`), documentation
  tirée de `docs/`, nombres d'outils et de commandes tirés de la ligne « Avancement » de `todo.md`.
  `python3 tools/build_site.py` (module Python `markdown`) le construit dans `build-site/` et vérifie les liens ;
  `.github/workflows/pages.yml` le publie à chaque push sur `master`.

## Conventions

- Sources, commentaires et textes de l'interface en français.
- `src/core` ne dépend pas de Qt ; `src/ui` contient l'interface.
- Chaque fonction ajoutée vient avec son test (`tests/core_test.cpp`, `tests/ui/test_NN.cpp`).
- Construction et tests : `./build.sh --test` ; vérification mémoire : `./build.sh --sanitize --test`.
- Contrôle de l'aspect sans écran : `./build/imagine --capture fenetre.png image.png` (thème sombre), ou
  `IMAGINE_CAPTURES=dossier ./build/ui_test` (fenêtre et tous les menus).
- Pas de commit sans demande.
- Rédiger en anglais le titre et la description de chaque commit.
