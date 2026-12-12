# Modules externes WebAssembly

[English](plugins.md)

Imagine exécute des **filtres écrits en WebAssembly**, avec la même interface que PhotoCraft (ABI v1) : un
fichier `.wasm` fait pour l'un marche dans l'autre. Les modules externes natifs de Photoshop (`.8bf`, CEP, UXP)
ne sont pas pris en charge.

## Installation

- **Filtre › Modules externes › Installer un module externe…** : vérifie le module puis le copie dans le dossier
  des modules externes d'Imagine (un module de même identifiant est remplacé), ou
- déposer soi-même les fichiers `*.wasm` dans ce dossier (**Filtre › Modules externes › Afficher le dossier des
  modules externes** : (`~/.local/share/Imagine/Imagine/plugins`
  sous Linux, `%APPDATA%\Imagine\Imagine\plugins` sous Windows), ou
- choisir un dossier dans **Edition › Préférences › Modules externes › Dossier de modules externes
  supplémentaires**, comme dans Photoshop.

Les deux dossiers sont lus au lancement et à chaque changement de la préférence (sans les sous-dossiers). Un
fichier qui n'est pas un module valide est sauté et nommé dans la barre d'état. Les filtres installés sont dans
**Filtre › Modules externes**, en bas du menu Filtre, par ordre alphabétique, au-dessus de « Installer un module
externe… » (comme PhotoCraft). Un filtre à réglages ouvre une boîte construite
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
leur ancienne valeur ; tous sont ramenés entre 0 et 1 (les documents d'Imagine sont en RVB 8 bits).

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
pixels arrivent en flottants petit-boutistes, RVBA (alpha non prémultiplié), entre 0 et 1 ; `params` reçoit les
valeurs vérifiées en JSON, plus `_image` (position et taille de la bande dans le document). Quand l'aperçu est
réduit, les réglages `unit: "px"` et `_image` sont réduits d'autant (entiers arrondis, bornés par `min..max`) ; un
`min` positif limite la réduction. OK donne toujours les valeurs choisies.

L’extension facultative du manifeste `"imagineLayerCopy": true` demande à Imagine de conserver la source et de
placer le résultat sur une copie du calque de pixels, en un état d’historique. Elle cible la couche composite
RVB. Les hôtes ABI v1 qui ignorent cette extension appliquent le filtre selon leurs règles habituelles.

## Exemples

- [Retouche beauté](../examples/plugins/beauty-retouch-c) fournit le module prêt à installer, ses sources en C et un guide des réglages et des techniques étudiées.
- [`examples/plugins/posterize-c`](../examples/plugins/posterize-c) : un module en C sans bibliothèque standard,
  avec les quatre types de réglages ; `./build.sh` le construit avec `clang --target=wasm32`.
- `examples/plugins/invert-rs` de PhotoCraft (Rust, `no_std`) ; sa version construite, `tests/fixtures/invert.wasm`,
  sert aux tests d'Imagine.
