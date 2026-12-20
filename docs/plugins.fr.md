# Modules externes WebAssembly

[English](plugins.md)

Imagine exécute des **filtres écrits en WebAssembly**, avec la même interface que PhotoCraft (ABI v1) : un
fichier `.wasm` fait pour l'un marche dans l'autre. Il exécute aussi les formules des [filtres Filter Factory](#filtres-filter-factory)
(`.8bf`, `.afs`). Les autres modules externes natifs de Photoshop (`.8bf` compilés, CEP, UXP) ne sont pas pris en charge.

## Installation

- **Modules externes › Gérer les modules externes… › Installer…** : vérifie le module puis le copie dans le
  dossier des modules externes d'Imagine (un module de même identifiant est remplacé), ou
- déposer soi-même les fichiers `*.wasm` dans ce dossier (**Afficher le dossier** dans la même boîte :
  `~/.local/share/Imagine/Imagine/plugins` sous Linux, `%APPDATA%\Imagine\Imagine\plugins` sous Windows), ou
- choisir un dossier dans **Edition › Préférences › Modules externes › Dossier de modules externes
  supplémentaires**, comme dans Photoshop.

Les deux dossiers sont lus au lancement et à chaque changement de la préférence (sans les sous-dossiers). Un
fichier qui n'est pas un module valide est sauté et nommé dans la barre d'état. Les filtres installés sont dans
**Filtre › Modules externes**, en bas du menu Filtre, par ordre alphabétique (comme PhotoCraft).

**Modules externes › Gérer les modules externes…** (le menu Modules externes de Photoshop, entre Affichage et
Fenêtre) liste les modules installés : nom, type, version, auteur, fichier. Décocher un module le désactive : il reste
dans son dossier mais quitte les menus, y compris aux lancements suivants. **Désinstaller** supprime son fichier du
dossier d'Imagine ; un module d'un dossier supplémentaire se retire de ce dossier. « Panneau Modules externes » et
« Parcourir les modules externes… », qui servent dans Photoshop aux modules UXP et à la boutique d'Adobe, sont grisés.

Un filtre à réglages ouvre une boîte construite
d'après son manifeste ; ses valeurs sont retenues. Son aperçu montre le calque : molette pour zoomer, glisser pour
se déplacer, **Ajuster**, **100 %**, et une ligne **Avant/après** à tirer à gauche ou à droite (double-clic : au
milieu). Il ne calcule que la zone visible, à la résolution affichée ; le document change à OK. Filtre › Dernier filtre
refait aussi un module externe.

## Le bac à sable

Les modules tournent dans [WAMR](https://github.com/bytecodealliance/wasm-micro-runtime) (interpréteur), avec :

| Limite | Valeur |
|---|---|
| Imports de l'hôte | aucun (ni WASI, ni fichiers, ni réseau, ni horloge, ni hasard) : un module qui importe quoi que ce soit est refusé |
| Taille du module | 32 Mio |
| Mémoire linéaire | 512 Mio par instance, 2 Gio pour toutes les bandes d'une exécution |
| Instructions | 50 M par appel + 4 000 par échantillon pour `pc_filter` (au plus 2³¹ − 1 par appel, compteur de WAMR) |
| Durée | 60 s par exécution, vérifiée entre les bandes |
| Pile d'appels | 256 Kio de pile de l'interpréteur |

Imagine traite autant de bandes à la fois que le budget de 2 Gio en contient : un module qui déclare un maximum de
mémoire plus petit (`-Wl,--max-memory=…` avec wasm-ld) utilise donc plus de cœurs (4 au plus sans déclaration).

Chaque bande (256 × 256 pixels plus les marges) tourne dans une instance neuve. Pièges, budgets épuisés,
manifestes invalides, pointeurs hors limites et codes de retour non nuls deviennent un message d'erreur ; le
document n'est pas modifié et aucun état d'historique n'est ajouté. Les échantillons rendus NaN ou infinis gardent
leur ancienne valeur ; les autres sont ramenés entre 0 et 1, sauf les couleurs d'un document 32 bits.

Une fonction de démarrage est permise : Imagine l'appelle lui-même, avec 20 M d'instructions au plus.

## ABI v1

Un module est un module WebAssembly (MVP, plus mémoire en bloc, extension de signe, valeurs multiples,
conversions saturantes ; ni SIMD ni mémoire 64 bits), sans import, avec ces exportations :

| Exportation | Signature | Rôle |
|---|---|---|
| `memory` | mémoire | La mémoire linéaire du module. |
| `pc_abi_version` | `() -> i32` | Rend `1`. |
| `pc_manifest` | `() -> i64` | `(longueur << 32) \| adresse` du manifeste JSON en UTF-8 (64 Kio au plus). |
| `pc_alloc` | `(taille) -> adresse` | Un bloc de `taille` octets que l'hôte peut écrire, ou `0`. Jamais libéré. |
| `pc_filter` | `(buf, buf_len, width, height, channels, format, params, params_len) -> i32` | Filtre les pixels sur place ; `0` = réussite. |

Le manifeste, les pixels et les paramètres sont décrits dans [la version anglaise](plugins.md#manifest) (mêmes
règles que PhotoCraft). En bref : `id` (1 à 64 caractères `A-Z a-z 0-9 . _ -`), `name` (libellé du menu), `kind`
`"filter"`, `params` dans l'ordre de la boîte (`number`, `int`, `bool`, `choice`, avec `unit: "px"` pour une
longueur), `overlap` (0 à 256 pixels de contexte autour de chaque bande), `area` (`"content"` ou `"canvas"`). Les
pixels arrivent en flottants petit-boutistes, dans les couches mêmes du document (RVB, CMJN, Lab ou gris, puis l'alpha
non prémultiplié ; une seule couche pour un masque ou une couche alpha), entre 0 et 1 ; `params` reçoit les
valeurs vérifiées en JSON, plus `_image` (position et taille de la bande dans le document). Quand l'aperçu est
réduit, les réglages `unit: "px"` et `_image` sont réduits d'autant (entiers arrondis, bornés par `min..max`) ; un
`min` positif limite la réduction. OK donne toujours les valeurs choisies.

L’extension facultative du manifeste `"imagineLayerCopy": true` demande à Imagine de conserver la source et de
placer le résultat sur une copie du calque de pixels, en un état d’historique. Le module reçoit alors
toujours du RVB, quel que soit le mode du document. Les hôtes ABI v1 qui ignorent cette extension appliquent le filtre selon leurs règles habituelles.

Deux autres champs facultatifs organisent les commandes sans changer les paramètres reçus par le filtre.
Dans la définition d’un paramètre, `"imagineSection": "Lissage"` l’affiche sous l’onglet Lissage.
Les onglets suivent l’ordre de leur première apparition. Les paramètres sans section restent visibles.
À la racine du manifeste, `"imaginePresets": {"Doux": {"rayon": 3}}` ajoute un préréglage.
Les paramètres omis reprennent leur valeur par défaut. Imagine accepte jusqu’à 64 préréglages,
avec un nom de 1 à 64 caractères imprimables par préréglage ou section. Un nom de paramètre inconnu,
une valeur hors plage ou un type incorrect rend le manifeste invalide.

## Filtres Filter Factory

Imagine exécute aussi les filtres faits avec **Filter Factory** d'Adobe (le module à formules livré avec Photoshop 3
à 5). Seules leurs formules sont lues et interprétées : le code d'un fichier `.8bf` n'est jamais chargé ni exécuté.

- **Filtres `.8bf` produits par Filter Factory** (filtres autonomes « Créer… », pour Windows ou Mac OS, et ceux
  du Filter Factory de Premiere) : Imagine cherche dans le fichier la ressource PARM qui garde les quatre formules,
  le titre, la catégorie, le copyright, les noms et valeurs des curseurs. Tout autre `.8bf` (un module compilé) est
  refusé et nommé dans la barre d'état. Les filtres autonomes enregistrés par FilterFoundry avec protection
  (données chiffrées) ne sont pas lus.
- **Fichiers de réglages** `.afs` et `.txt` (première ligne `%RGB-1.0`, huit valeurs de curseurs, puis les quatre
  formules, chacune terminée par une ligne vide) et `.pff` (Premiere : bleu, vert, rouge, alpha) : le titre est le
  nom du fichier, la catégorie « Filter Factory », et la boîte montre les curseurs que les formules lisent
  (Contrôle 0 à 7, Table 0 à 3).

Ils s'installent comme les modules WebAssembly (Gérer les modules externes… › Installer…, dossier des modules externes, dossier
supplémentaire). Comme dans Photoshop, chaque filtre est dans un sous-menu du menu Filtre au nom de sa catégorie, en
bas du menu (ou dans le sous-menu existant de ce nom). Un filtre créé avec boîte de réglages montre ses curseurs (une
table montre ses deux curseurs sous son nom) et le même aperçu que les autres modules ; sinon, il s'applique tout de
suite avec ses valeurs. Filtre › Dernier filtre le refait.

Le langage suit Filter Factory 3.0.4 pour Windows, avec les tables et les arrondis relevés par FilterFoundry :
entiers de 32 bits (une division par zéro donne 0), les opérateurs du C avec les priorités de Filter Factory
(`&& ||` au même niveau, `& ^ |` au suivant ; comme dans Filter Factory, `?:`, `&&` et `||` évaluent toujours tous
leurs opérandes), `?:`, la virgule, les commentaires `//`, les constantes hexadécimales ;
les variables `r g b a c i u v x y z X Y Z d D m M R G B A C I U V` ; les fonctions `src rad ctl val map min max abs
add sub dif rnd mix scl sqr sin cos tan r2x r2y c2d c2m get put cnv rst`. Les ajouts de FilterFoundry sont aussi
compris (`rmax`, `xmin`…, `pow`, `sqrt`, `src0`, `cnv1`…). X × Y est le rectangle de la sélection, ou toute la zone
de travail ; un calque donne quatre couches, l'arrière-plan trois (`a` vaut 0 et l'alpha est gardé), un masque de
fusion ou une couche alpha une seule (le gris, dans `r`). Un filtre qui emploie `rnd`, `rst` ou `put` est calculé
pixel par pixel dans l'ordre, sur un seul cœur, pour donner chaque fois la même image ; les autres utilisent tous
les cœurs. `rst` (fonction non documentée) suit FilterFoundry, qui ne reproduit pas exactement Filter Factory. L'aperçu calcule un pixel de la pleine taille par pixel affiché : `x`, `y`, `X`, `Y` et `src` gardent leur
sens à tous les zooms.

## Exemples

- [Retouche beauté](../examples/plugins/beauty-retouch-c) fournit le module prêt à installer, ses sources en C et un guide des réglages et des techniques étudiées.
- [`examples/plugins/posterize-c`](../examples/plugins/posterize-c) : un module en C sans bibliothèque standard,
  avec les quatre types de réglages ; `./build.sh` le construit avec `clang --target=wasm32`.
- `examples/plugins/invert-rs` de PhotoCraft (Rust, `no_std`) ; sa version construite, `tests/fixtures/invert.wasm`,
  sert aux tests d'Imagine.
