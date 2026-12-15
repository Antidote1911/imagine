# <img src="resources/app/imagine-48.png" width="40" height="40" alt="Imagine icon" align="top"> Imagine

[![Release](https://img.shields.io/github/v/release/Antidote1911/imagine?label=release)](https://github.com/Antidote1911/imagine/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Antidote1911/imagine/total)](https://github.com/Antidote1911/imagine/releases)
![Platforms](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-lightgrey)
[![License](https://img.shields.io/badge/license-MIT%20%2F%20Apache--2.0-blue)](#license)

[Version française](README.fr.md)

**Imagine is a free, open source image editor for Linux and Windows, laid out like Photoshop.** The tools, panels,
menus and shortcuts are where you expect them, so if you know Photoshop you can start right away.

![Imagine with an image open](docs/screenshot-en.png)

**[Download the latest version](https://github.com/Antidote1911/imagine/releases/latest)** ·
[Website](https://antidote1911.github.io/imagine/) · [All features](docs/features.md) · [Keyboard shortcuts](docs/shortcuts.md) · [Plug-ins](docs/plugins.md)

## What you can do with it

- **Work with layers**: groups, masks, clipping masks, 27 blend modes, and layer styles such as shadows, glows,
  strokes and bevels.
- **Edit without losing the original**: adjustment layers, Smart Objects and Smart Filters can be changed or removed
  at any time.
- **Retouch photos**: remove an object, heal skin, clone, fix red eyes, fill an area from its surroundings.
- **Correct light and color**: Levels, Curves, Hue/Saturation, Black & White and more, with a live preview.
- **Select precisely**: lasso, magic wand, quick selection, or one click to select the subject, the sky or an object.
- **Paint and draw**: customizable brushes, pen pressure, symmetry, stroke smoothing, patterns and gradients.
- **Add text and shapes**: text stays editable, with character and paragraph styles, warped text, the pen tool and
  vector shapes.
- **Apply filters**: blur, sharpen, distort, Liquify, lens correction, and the 47 effects of the Filter Gallery.
- **Transform**: crop, straighten, warp, correct perspective, or bend an image with Puppet Warp.
- **Automate**: record your steps as actions and replay them on a whole folder of images.

## Installing

Get the file for your system from the [download page](https://github.com/Antidote1911/imagine/releases/latest):

| System | File | What to do |
|---|---|---|
| Windows | `Imagine-…-windows-x64-setup.exe` | Run the installer. No administrator rights are needed. |
| Windows, without installing | `Imagine-…-windows-x64.zip` | Unzip it anywhere, then run `imagine.exe`. |
| Linux | `Imagine-…-linux-x86_64.AppImage` | Make the file executable (`chmod +x`), then run it. |

On Windows, Imagine looks for a new version once a day and offers to install it. On Linux, download the new AppImage
from the same page.

The interface is in English or French, following your system. To change it, go to Edit › Preferences › Interface ›
UI Language, then restart Imagine.

## File formats

- **Open**: common image formats, including PNG, JPEG, WebP, TIFF, BMP, GIF, OpenEXR, HDR and PDF, and Photoshop files (PSD).
- **Save your work**: the `.imagine` format keeps layers, masks and selections. You can also save as PSD.
- **Save a finished image**: PNG, JPEG, WebP, TIFF, BMP or PDF, with the layers flattened.

## Good to know

Imagine is still young. Before you start, note that:

- PSD support is new: keep a copy of your original files. Camera RAW files are not supported yet.
- CMYK, Lab, 16-bit and 32-bit images can be edited, but retouching tools and external plug-ins still compute in 8 bits.
- Commands that are not ready yet are shown greyed out in the menus.

## Plug-ins

Imagine can be extended with filter plug-ins. The [beauty retouch plug-in](examples/plugins/beauty-retouch-c)
(guide in French), for example, evens out skin tone, redness and shine. To install one, go to
Plugins › Manage Plugins… › Install…. [Learn more about plug-ins](docs/plugins.md).

## Learn more

- [All features](docs/features.md): the detailed list, by theme
- [Keyboard shortcuts](docs/shortcuts.md)
- [Plug-ins](docs/plugins.md): installing and writing them
- [Building Imagine](docs/building.md): compiling, source layout, translations
- [Roadmap](todo.md): progress and differences with Photoshop (in French)

Found a bug or have an idea? [Open an issue](https://github.com/Antidote1911/imagine/issues).

## License

Imagine is free software, under the [MIT](LICENSE-MIT) or [Apache 2.0](LICENSE-APACHE) license, at your option.
Third-party components are listed in [NOTICE](NOTICE).
