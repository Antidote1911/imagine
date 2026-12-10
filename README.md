# Imagine

[Version française](README.fr.md)

A layer-based image editor written in C++ 20 and Qt 6. Panels can be docked and detached
(Qt Advanced Docking System). The goal is to match the features of PhotoCraft with a responsive
interface; progress is tracked in [todo.md](todo.md) (in French).

Looking like Photoshop is a priority: panels, options and tools are laid out as they are in Photoshop.
The interface is in French for now.

## Status (version 0.1)

- Interface laid out like Photoshop: options bar, toolbar (all 71 tools, 5 of them working), complete
  menus in French (commands not done yet are greyed out), panels of the "Essentials" workspace
- Tabbed documents, layers with opacity, visibility and 13 blend modes
- Brush and eraser (size, hardness, opacity, flow), pen pressure, eyedropper, hand, zoom
- History of 100 states
- Opens the formats Qt can read; saves PNG, JPEG, WebP, TIFF, BMP

Main limit: there is no layered file format yet. A document with several layers is saved flattened.

## Building

You need CMake 3.24, a C++ 20 compiler and Qt 6.5 or newer. Qt Advanced Docking System is downloaded
at configure time.

```sh
./build.sh            # builds build/imagine
./build.sh --test     # builds, then runs the tests
./build.sh --sanitize --test   # with AddressSanitizer and UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

## Layout

| Folder | Contents |
|---|---|
| `src/core` | core without Qt: pixel tiles, layers, blend modes, brush, history |
| `src/ui` | Qt interface: window, document view, panels |
| `tests` | `core_test` (core) and `ui_test` (interface, off-screen) |

## Shortcuts

They are the same as in Photoshop.

| Key | Action |
|---|---|
| B, E, I, H, Z | brush, eraser, eyedropper, hand, zoom |
| Space or middle button | pan the view |
| Wheel | scroll; with Ctrl: horizontal; with Alt: zoom |
| Alt + click (brush) | pick a color |
| [ and ] | brush size |
| X, D | swap colors, black and white |
| Ctrl+Z, Ctrl+Shift+Z | undo, redo |

## Menus

The menu tree is in `tools/photoshop_menus.tsv`, its French labels in `tools/menus_fr.tsv`. After a
change: `python3 tools/gen_menus.py`.

## Licenses

Imagine is licensed under either MIT or Apache 2.0, at your option (`LICENSE-MIT`, `LICENSE-APACHE`),
like PhotoCraft. Third-party material is listed in `NOTICE`.

Qt Advanced Docking System is under LGPL 2.1; Qt under LGPL 3; the Lucide icons under the ISC license
(`licenses/LICENSE-lucide.txt`). The menu tree comes from PhotoCraft's menu catalogue (MIT or Apache 2.0).
