# <img src="resources/app/imagine-48.png" width="40" height="40" alt="Icône d'Imagine" align="top"> Imagine

[![Version](https://img.shields.io/github/v/release/Antidote1911/imagine?label=version)](https://github.com/Antidote1911/imagine/releases/latest)
[![Téléchargements](https://img.shields.io/github/downloads/Antidote1911/imagine/total?label=t%C3%A9l%C3%A9chargements)](https://github.com/Antidote1911/imagine/releases)
![Plateformes](https://img.shields.io/badge/plateformes-Linux%20%7C%20Windows-lightgrey)
[![Licence](https://img.shields.io/badge/licence-MIT%20%2F%20Apache--2.0-blue)](#licence)

[English version](README.md)

**Imagine est un éditeur d'images gratuit et libre pour Linux et Windows, organisé comme Photoshop.** Les outils, les
panneaux, les menus et les raccourcis sont là où on les attend : si vous connaissez Photoshop, vous pouvez commencer
tout de suite.

![Imagine avec une image ouverte](docs/screenshot-fr.png)

**[Télécharger la dernière version](https://github.com/Antidote1911/imagine/releases/latest)** ·
[Site web](https://antidote1911.github.io/imagine/fr/) · [Toutes les fonctions](docs/features.fr.md) · [Raccourcis clavier](docs/shortcuts.fr.md) ·
[Modules externes](docs/plugins.fr.md)

## Ce que vous pouvez faire

- **Travailler avec des calques** : groupes, masques de fusion, masques d'écrêtage, 27 modes de fusion et styles de
  calque (ombres, lueurs, contours, biseautage…).
- **Modifier sans perdre l'original** : les calques de réglage, les objets dynamiques et les filtres dynamiques se
  changent ou se retirent à tout moment.
- **Retoucher des photos** : supprimer un objet, corriger la peau, dupliquer une zone, enlever les yeux rouges,
  remplir une zone d'après son entourage.
- **Corriger la lumière et les couleurs** : Niveaux, Courbes, Teinte/Saturation, Noir et blanc et bien d'autres, avec
  un aperçu en direct.
- **Sélectionner avec précision** : lasso, baguette magique, sélection rapide, ou un clic pour le sujet, le ciel ou
  un objet.
- **Peindre et dessiner** : pinceaux personnalisables, pression du stylet, symétrie, lissage du trait, motifs et
  dégradés.
- **Ajouter du texte et des formes** : le texte reste modifiable, avec styles de caractères et de paragraphes, texte
  déformé, plume et formes vectorielles.
- **Appliquer des filtres** : flou, netteté, distorsion, Fluidité, correction de l'objectif et les 47 effets de la
  Galerie de filtres.
- **Transformer** : recadrer, redresser, déformer, corriger la perspective ou plier une image avec la Déformation de
  la marionnette.
- **Automatiser** : enregistrer vos étapes sous forme d'actions et les rejouer sur tout un dossier d'images.

## Installation

Prenez le fichier de votre système sur la
[page de téléchargement](https://github.com/Antidote1911/imagine/releases/latest) :

| Système | Fichier | Que faire |
|---|---|---|
| Windows | `Imagine-…-windows-x64-setup.exe` | Lancer l'installateur. Il ne demande pas de droits d'administrateur. |
| Windows, sans installation | `Imagine-…-windows-x64.zip` | Le décompresser où vous voulez, puis lancer `imagine.exe`. |
| Linux | `Imagine-…-linux-x86_64.AppImage` | Rendre le fichier exécutable (`chmod +x`), puis le lancer. |

Sous Windows, Imagine cherche une nouvelle version une fois par heure et propose de l'installer. Sous Linux,
téléchargez la nouvelle AppImage sur la même page.

L'interface suit la langue du système : français, anglais ou l'une de 33 autres langues, où les textes pas encore traduits
restent en anglais. Pour en changer, allez dans Edition ›
Préférences › Interface › Langue de l'interface, puis relancez Imagine.

## Formats de fichiers

- **Ouvrir une photo ou un document** en PNG, JPEG, JPEG 2000, JPEG XL, WebP, TIFF, BMP, GIF, OpenEXR, HDR, PDF ou PSD.
  Imagine ouvre aussi les RAW des appareils compatibles, ainsi que les fichiers HEIF, HEIC et AVIF.
- **Conserver les calques** dans un fichier `.imagine`, PSD ou TIFF à calques. Le format `.imagine` garde
  aussi les masques et les sélections.
- **Exporter une image aplatie** en PNG, JPEG, JPEG 2000, JPEG XL, AVIF, WebP, TIFF, BMP ou PDF.

## Bon à savoir

- Gardez une copie de vos originaux. La prise en charge des PSD et des TIFF à calques est récente.
- Les images CMJN, Lab, 16 et 32 bits se modifient, mais les filtres Filter Factory calculent encore en 8 bits.
- Les commandes qui ne sont pas encore prêtes apparaissent grisées dans les menus.

## Modules externes

Imagine peut recevoir des filtres supplémentaires, les modules externes. Par exemple, le module
[Retouche beauté](examples/plugins/beauty-retouch-c) corrige le teint, les rougeurs et les brillances de la peau.
Pour en installer un, allez dans Modules externes › Gérer les modules externes… › Installer….
[En savoir plus sur les modules externes](docs/plugins.fr.md).

## En savoir plus

- [Toutes les fonctions](docs/features.fr.md) : la liste détaillée, par thème
- [Raccourcis clavier](docs/shortcuts.fr.md)
- [Modules externes](docs/plugins.fr.md) : les installer et en écrire
- [Compiler Imagine](docs/building.fr.md) : construction, organisation des sources, traductions
- [Feuille de route](todo.md) : avancement et écarts avec Photoshop

Un bogue, une idée ? [Ouvrez un ticket](https://github.com/Antidote1911/imagine/issues).

## Licence

Imagine est un logiciel libre, sous licence [MIT](LICENSE-MIT) ou [Apache 2.0](LICENSE-APACHE), au choix.
Les composants tiers sont listés dans [NOTICE](NOTICE).
