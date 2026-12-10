# Imagine

[Version française](README.fr.md)

A layer-based image editor written in C++ 20 and Qt 6. Panels can be docked and detached
(Qt Advanced Docking System). The goal is to match the features of PhotoCraft with a responsive
interface; progress is tracked in [todo.md](todo.md) (in French).

Looking like Photoshop is a priority: panels, options and tools are laid out as they are in Photoshop.
The interface is in French for now.

## Status (version 0.1)

- Interface laid out like Photoshop: options bar, toolbar (all 71 tools, 15 of them working), complete
  menus in French (commands not done yet are greyed out), panels of the "Essentials" workspace
- Tabbed documents, layers with opacity, visibility and 13 blend modes; each layer has its own position and
  keeps what falls outside the document (Move tool)
- Locked "Background" layer as in Photoshop (opaque, always at the bottom; becomes a layer with a click on its
  lock or a double-click)
- Layer groups (pass through or isolated, with a mask), opened or closed in the Layers panel; layer locks
  (transparent pixels, image pixels, position, all); several layers selected at once (Ctrl + click,
  Shift + click) to group, merge, delete or move them
- Selections: rectangle, ellipse, single row, single column, lasso, polygonal lasso; add, subtract, intersect;
  select all, deselect, reselect, inverse; the brush and the eraser respect the selection
- Cut, copy, paste (system clipboard), clear; fill, paint bucket, gradient
- Layer masks: reveal or hide all or the selection, from transparency, apply, delete, enable, link; paint them
  with the brush, eraser, fill, paint bucket and gradient
- Free transform (scale, rotate, skew, move) of a layer or of the selection, with repeat; arbitrary image rotation
- Crop tool, image size, canvas size, trim, reveal all, rotation and flip of the image or of a layer
- Brush and eraser (size, hardness, opacity, flow), pen pressure, eyedropper, hand, zoom
- History (50 states by default)
- Recent files, preferences (tooltips, wheel zoom, recent file list length, history states, GPU), editable
  keyboard shortcuts (Edit > Keyboard Shortcuts…)
- GPU display (OpenGL), merged image computed in tiles on several cores and at several scales: smooth zoom
  and scrolling on large images
- Layered file format `.imagine` (layers, positions, masks, selection)
- Opens the formats Qt can read; saves PNG, JPEG, WebP, TIFF, BMP (flattened image)

## Building

You need CMake 3.24, a C++ 20 compiler, zlib and Qt 6.5 or newer. Qt Advanced Docking System is downloaded
at configure time.

```sh
./build.sh            # builds build/imagine
./build.sh --test     # builds, then runs the tests
./build.sh --sanitize --test   # with AddressSanitizer and UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

To install system-wide (binary, desktop entry, icon, `.imagine` file type, AppStream data):

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build
sudo cmake --install build
```

On Arch Linux, `packaging/arch/PKGBUILD` builds the `imagine-git` package from this repository
(`cd packaging/arch && makepkg -si`).

Without a usable GPU the display falls back to software on its own; the "Use Graphics Processor" box of the preferences (Performance) or `IMAGINE_SOFTWARE=1` forces it.

## Layout

| Folder | Contents |
|---|---|
| `src/core` | core without Qt: pixel tiles, layers, blend modes, selection, brush, fills, geometry and transforms, history, display pyramid, `.imagine` format |
| `src/ui` | Qt interface: window, document view (OpenGL or software), panels |
| `tests` | `core_test` (core) and `ui_test` (interface, off-screen) |

## Shortcuts

They are the same as in Photoshop.

| Key | Action |
|---|---|
| V, M, L | move, rectangular or elliptical marquee, lasso (Shift + letter: next tool of the group) |
| B, E, G, I, H, Z | brush, eraser, gradient or paint bucket, eyedropper, hand, zoom |
| Ctrl+X, Ctrl+C, Ctrl+Shift+C, Ctrl+V, Ctrl+Shift+V, Del | cut, copy, copy merged, paste, paste in place, clear |
| Shift+F5; Alt or Ctrl + Backspace | fill; fill with the foreground or background color |
| C; Enter or double-click, Esc (crop) | crop tool; commit, cancel |
| Ctrl+Alt+I, Ctrl+Alt+C | image size, canvas size |
| Click, Shift + click, Ctrl + click on a thumbnail (Layers panel) | target the layer or its mask, disable the mask, load as selection |
| Ctrl + click, Shift + click on a row (Layers panel) | add a layer to the selection, select a range |
| Ctrl+G, Ctrl+Shift+G, Ctrl+E | group layers, ungroup, merge (layer down, group, or selected layers) |
| Ctrl+/ | lock layers |
| Ctrl+K, Ctrl+Alt+Shift+K | preferences, keyboard shortcuts |
| Ctrl+T, Ctrl+Shift+T | free transform, repeat the last transform |
| Shift, Alt, Ctrl (free transform) | toggle proportions or 15° steps, from the center, skew on a side handle |
| Enter or double-click, Esc, arrows (free transform) | commit, cancel, move by 1 px (10 with Shift) |
| Shift, Alt, Shift + Alt when pressing (selection) | add, subtract, intersect |
| Shift, Alt while dragging (selection) | square or circle, from the center |
| Enter, Esc, Backspace (polygonal lasso) | close, cancel, remove the last point |
| Arrows (move) | 1 px; with Shift: 10 px |
| Ctrl+A, Ctrl+D, Ctrl+Shift+D, Ctrl+Shift+I | select all, deselect, reselect, inverse |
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

Qt Advanced Docking System is under LGPL 2.1; Qt under LGPL 3; zlib under the zlib license; the Lucide icons under the ISC license
(`licenses/LICENSE-lucide.txt`). The menu tree comes from PhotoCraft's menu catalogue (MIT or Apache 2.0).
