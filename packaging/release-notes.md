Imagine 0.22.0 brings type controls into a more compact Properties panel. You can now format selected characters, adjust paragraph spacing and change text orientation without switching panels.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.22.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.22.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.22.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.22.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.22.0/packaging/arch/PKGBUILD).

## What's new

- **Properties** keeps the controls and scroll position steady as you drag a value or preview a layer style. Collapse individual sections to make room. All 16 adjustment layers now fit in a panel just 315 pixels wide.
- **Type layers** have Character, Paragraph and Type Options sections. Change fonts, leading, tracking, color, OpenType features and anti-aliasing. The controls follow the characters or type layers you select.
- **Transform** shows the combined bounds of selected layers. With the Path Selection tool, you can move or resize just the selected components. You can also edit line arrowheads and frame strokes in Properties.
- **History** shows a thumbnail for each snapshot, so you can recognize the state you want to restore.
- **Keyboard shortcuts** now offer separate options for legacy undo and channel shortcuts. Enable legacy undo and restart Imagine to toggle between two history states with Ctrl+Z. The channel setting takes effect as soon as you confirm it.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.22.0/todo.md) (in French).

## Français

Imagine 0.22.0 réunit les réglages du texte dans un panneau Propriétés plus compact. Vous pouvez mettre en forme les caractères sélectionnés, régler les espacements des paragraphes et changer l’orientation du texte sans quitter le panneau.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.22.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.22.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.22.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.22.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.22.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Propriétés** conserve la position des champs et du défilement quand vous faites glisser une valeur ou prévisualisez un style de calque. Repliez les sections pour gagner de la place. Les 16 calques de réglage tiennent désormais dans un panneau de 315 pixels de large.
- **Les calques de texte** disposent des sections Caractère, Paragraphe et Options de texte. La police, l’interlignage, l’approche, la couleur, les fonctions OpenType et le lissage suivent les caractères ou les calques de texte sélectionnés.
- **Transformer** affiche les dimensions communes des calques sélectionnés. Avec l’outil Sélection de tracé, déplacez ou redimensionnez les seuls composants choisis. Vous pouvez aussi modifier les pointes de flèche d’un trait et le contour d’un cadre dans Propriétés.
- **L’historique** affiche une vignette pour chaque instantané afin de repérer facilement l’état à restaurer.
- **Les raccourcis clavier** proposent deux options distinctes pour retrouver les anciens raccourcis d’annulation et de sélection des couches. Activez les anciens raccourcis d’annulation et relancez Imagine pour alterner entre deux états avec Ctrl+Z. Les raccourcis des couches changent dès la validation.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.22.0/todo.md).
