Imagine 0.26.0 improves PSD and PSB editing and preserves more data when you save a project in Imagine format.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.26.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.26.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.26.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.26.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.26.0/packaging/arch/PKGBUILD).

## What's new

- **CMYK and Lab** adjustment layers now have channel controls for Levels, Curves and Channel Mixer.
- **Smart Filters** support all 47 Filter Gallery effects and custom Shadows/Highlights settings. Double-click Displace to supply a missing map.
- **Linked Smart Objects** can carry a cached copy. Relink the source explicitly to resume tracking changes.
- **Shapes** keep gradient and pattern strokes and can have no fill. Color samplers and slice groups survive edits.
- Saving as `.imagine` keeps unknown PSD blocks for the next export. Some settings, including Grain, Clarity and Dehaze and stack mode, use Imagine extensions. Include the composite image for other readers. Native Photoshop compatibility has not been verified.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.26.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.26.0/todo.md) (in French).

## Français

Imagine 0.26.0 améliore l’édition des PSD et PSB et conserve davantage de données lors d’un passage par le format Imagine.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.26.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.26.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.26.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.26.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.26.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **CMJN et Lab** disposent de réglages par couche pour Niveaux, Courbes et Mélangeur de couches.
- Les **filtres dynamiques** prennent en charge les 47 effets de la galerie et les valeurs personnalisées de Tons foncés/Tons clairs. Double-cliquez sur Dispersion pour remplacer une carte manquante.
- Les **objets dynamiques liés** peuvent conserver une copie du contenu. Rééditez le lien au fichier pour suivre les modifications de la source.
- Les **formes** peuvent rester sans fond et conserver leurs contours en dégradé ou en motif. Les échantillonnages et groupes de tranches survivent aux modifications.
- Le passage par `.imagine` conserve les blocs PSD inconnus. Certains réglages, dont Grain, Clarté et correction du voile et le mode d’empilement, utilisent des extensions Imagine. Incluez l’image fusionnée pour les autres lecteurs. La compatibilité avec Photoshop reste à vérifier.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.26.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.26.0/todo.md).
