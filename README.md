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

On Windows, Imagine looks for a new version once an hour and offers to install it. On Linux, download the new AppImage
from the same page.

The interface follows your system: English, French, or one of 33 other languages, where texts not translated yet stay in
English. To change it, go to Edit › Preferences › Interface ›
UI Language, then restart Imagine.

## File formats

- **Open photos and documents** in PNG, JPEG, JPEG 2000, JPEG XL, WebP, TIFF, BMP, GIF, OpenEXR, HDR, PDF or PSD format.
  Imagine also opens raw files from supported cameras, along with HEIF, HEIC and AVIF images.
- **Keep your layers** in an `.imagine`, PSD or layered TIFF file. The `.imagine` format also keeps masks and selections.
- **Export a flattened image** as PNG, JPEG, JPEG 2000, JPEG XL, AVIF, WebP, TIFF, BMP or PDF.

## Good to know

- Keep a copy of your originals. Support for PSD and layered TIFF is recent.
- CMYK, Lab, 16-bit and 32-bit images can be edited, but Filter Factory filters still compute in 8 bits.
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
