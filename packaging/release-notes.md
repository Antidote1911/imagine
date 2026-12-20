Imagine 0.25.0 fixes a crash when sampling with the Clone Stamp and adds optional, local crash reports.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.25.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.25.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.25.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.25.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.25.0/packaging/arch/PKGBUILD).

## What's new

- **Clone Stamp and Healing Brush** now check the source when you sample, preview or paint. If a group has no pixel target, select a pixel layer or choose All Layers to sample the composite.
- **Painting, retouching and adjustments** handle empty layers, groups, masks and channels more reliably. Switching targets cancels a pending preview on its original layer.
- **Crash reports** are off by default. Enable them in Edit › Preferences › Performance before reproducing a problem. After an unexpected exit, Imagine shows the recent actions, editing context and available crash information on the next launch.
- Open **Help › Crash Reports** to review, copy, save or delete a report. The last 100 events and up to ten reports stay on your computer. Imagine excludes image content, document paths, layer names and typed text. Nothing is sent automatically.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.25.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.25.0/todo.md) (in French).

## Français

Imagine 0.25.0 corrige un plantage lors du prélèvement avec le tampon de clonage et ajoute des rapports de plantage locaux et facultatifs.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.25.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.25.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.25.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.25.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.25.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Le tampon de clonage et le pinceau correcteur** vérifient la source au prélèvement, pendant l’aperçu et au début du trait. Si le groupe sélectionné ne fournit pas de pixels, sélectionnez un calque de pixels ou choisissez Tous les calques pour prélever sur l’image fusionnée.
- **La peinture, les retouches et les réglages** gèrent mieux les calques vides, les groupes, les masques et les couches. Lorsque vous changez de cible, Imagine annule l’aperçu en cours sur le calque d’origine.
- **Le diagnostic des plantages** est désactivé par défaut. Activez-le dans Édition › Préférences › Performances avant de reproduire un problème. Après une fermeture inattendue, Imagine présente au lancement suivant les dernières actions, le contexte de travail et les informations disponibles sur le plantage.
- Ouvrez **Aide › Rapports de plantage** pour consulter, copier, enregistrer ou supprimer un rapport. Les 100 derniers événements et jusqu’à dix rapports restent sur votre ordinateur. Le journal exclut les images, les chemins des documents, les noms de calques et les textes saisis. Rien n’est envoyé automatiquement.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.25.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.25.0/todo.md).
