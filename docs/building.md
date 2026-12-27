# Building Imagine

[Français](building.fr.md) · [Back to the README](../README.md)

[![Build](https://img.shields.io/github/actions/workflow/status/Antidote1911/imagine/release.yml?label=build)](https://github.com/Antidote1911/imagine/actions/workflows/release.yml)

This page is for people who want to compile Imagine or change its code. To just use it, download a
[ready-to-use build](https://github.com/Antidote1911/imagine/releases/latest).

## Requirements

- CMake 3.24 or newer
- C and C++ 20 compilers
- Qt 6.5 or newer
- zlib
- libjpeg-turbo (JPEG encoding and decoding, including JPEG strips and tiles in TIFF, `libjpeg-dev` on Ubuntu)
- libwebp with its mux and demux libraries (`libwebp-dev` on Ubuntu)
- libjxl and libjxl_threads for JPEG XL images (`libjxl-dev` on Ubuntu)
- OpenJPEG for JPEG 2000 images (`libopenjp2-7-dev` on Ubuntu)
- LibRaw (camera raw input, `libraw-dev` on Ubuntu)
- On Linux, optional libunwind (`libunwind-dev` on Ubuntu) for crash stacks. Without it, native
  capture records only the faulting instruction.
- libheif with HEVC and AV1 decoders and an AV1 encoder for AVIF export. On Ubuntu 24.04, install
  `libheif-dev`, `libheif-plugin-libde265`, `libheif-plugin-dav1d` and `libheif-plugin-aomenc`.
- HarfBuzz 2.0 or newer (OpenType menus)
- Little CMS 2 (ICC profiles); downloaded and built when the system does not have it

Qt Advanced Docking System (dockable panels) and the WebAssembly Micro Runtime (WAMR, plug-ins) are downloaded at
configure time, along with PDFium (PDF reading): a prebuilt library with a pinned hash, for Linux x86-64 and ARM64 and
Windows x86-64. `-DIMAGINE_PDF=OFF` builds without it: Imagine still writes PDF files but no longer opens them.

## Compiling and testing

```sh
./build.sh                     # builds build/imagine
./build.sh --test              # builds, then runs the tests
./build.sh --sanitize --test   # with AddressSanitizer and UndefinedBehaviorSanitizer
./build/imagine photo.jpg
```

The interface tests run off-screen with Imagine's dark theme. The test runner ignores
`QT_QPA_PLATFORMTHEME` so field sizes and button order stay independent of the desktop theme.
Use the following command to capture the
main window, menus and About dialog. The test runner creates the destination directory if needed.

```sh
IMAGINE_CAPTURES=build/captures ./build/ui_test paintUndoLayers appIcon
```

Omit the test names to run the full interface suite and save all available screenshots.

To check your own PSD and PSB files, list one absolute path per line in a text file and run
`IMAGINE_PSD_CORPUS=paths.txt ./build/core_test`. The test opens each file, saves it in Imagine format
and exports it back to its original format in memory. It compares dimensions, groups, names and
recognized layer types. It also checks that editing text on a path preserves the path reference.
The original files stay untouched.

## Publishing a release

Prepare a commit titled `Release Imagine X.Y.Z` on `master`. Update the version number in
CMake, the PKGBUILD, the NSIS file, the AppStream metadata and the bilingual notes in
`packaging/release-notes.md`. Record the changes in `todo.md`.

Push it, then run `tools/tag_release.sh`. The script checks that the version matches everywhere, tags
that commit as `vX.Y.Z` and pushes the tag. The tag starts
[Release](https://github.com/Antidote1911/imagine/actions/workflows/release.yml), which builds and
publishes the Linux and Windows packages. Later commits wait for the next version. Existing tags are
left untouched. If the build fails, rerun **Release** on that tag.

## Comparing Filter Gallery output

Use a build with tests and the user interface enabled. Run `tools/photoshop_gallery.jsx` twice on
the same opaque 8-bit RGB image. Each output folder should contain `original.png` and 47 renders
with the default settings.

```sh
cmake --build build --target measure_gallery
./build/measure_gallery --textures series-a series-b > measurements.csv
```

Without `--textures`, the CSV reports per-pixel differences and counts the pixels that changed
between Photoshop runs. For random grain, `--textures` also compares RGB histograms and contrast
in four directions at distances of 1, 4 and 16 pixels. Compare each `ecart_` column with the
adjacent `variation_` column to see how Imagine’s error compares with the difference between
the references. Values use a 0–255 scale. Blank cells indicate that the image is too small
for that distance.

## Reading a crash report

The JSON report includes the build, system, recent operations and active target. A session that
ended without a recorded fatal signal or exception is marked `interrupted`. An unfinished step is
a clue for reproduction. Confirm the cause independently. Reports and temporary journals are stored
in `diagnostics` under Imagine’s local application data directory.

Use the symbols ZIP from the exact build or the matching Arch package’s `.debug` file. The offline
tool checks the ELF build ID or the Windows executable fingerprint before running `addr2line`.

```sh
python3 tools/diagnose_crash.py report.json --symbols Imagine-VERSION-linux-x86_64-symbols.zip
python3 tools/diagnose_crash.py report.json --events 100
```

For Windows use the Windows symbols ZIP and, if needed, `--addr2line x86_64-w64-mingw32-addr2line`.
Rebuilding the same version can change addresses. Keep symbols for each build. For local builds,
choose `RelWithDebInfo` and pass the unstripped executable to `--symbols`.

## Installing system-wide

This installs the program, its desktop entry, its icon, the `.imagine` file type and the AppStream data:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build
sudo cmake --install build
```

On Arch Linux, `packaging/arch/PKGBUILD` builds the `imagine-git` package from this repository:

```sh
cd packaging/arch && makepkg -si
```

## Environment variables

| Variable | Effect |
|---|---|
| `IMAGINE_LANG=en` or `IMAGINE_LANG=fr` | forces a language without touching the preferences |
| `IMAGINE_SOFTWARE=1` | forces software display, without the graphics card |

Without a usable graphics card, the display falls back to software on its own. The "Use Graphics Processor" box in
the preferences (Performance) does the same as `IMAGINE_SOFTWARE=1` when it is unchecked.

## Source layout

| Folder | Contents |
|---|---|
| `src/core` | core without Qt: pixel tiles, layers, blend modes, selection, brush, fills, geometry and transforms, history, display pyramid, `.imagine` format |
| `src/ui` | Qt interface: window, document view (OpenGL or software), panels |
| `tests` | `core_test` (core) and `ui_test` (interface, off-screen, in `tests/ui`) |

The files under `src/ui/mainwindow*.cpp` group `MainWindow` methods by topic.
For example, `mainwindowcommands.cpp` maps commands to their handlers and
`mainwindowstates.cpp` controls when they are available. The `mainwindow*_p.h` headers are private.

Progress and the differences with Photoshop are tracked in [todo.md](../todo.md) (in French).

## Menus

The menu tree is in `tools/photoshop_menus.tsv`, its French labels in `tools/menus_fr.tsv`. After a change:

```sh
python3 tools/gen_menus.py
```

## Translations

The sources are written in French; `translations/imagine_en.ts` holds the English version (Qt Linguist). After
changing interface texts, run this command, then fill in the new entries:

```sh
lupdate -source-language fr_FR -locations none -no-obsolete src -ts translations/imagine_en.ts
```

The 33 other languages come from PhotoCraft's catalogues ([craft-i18n](https://github.com/storytold/craft-i18n)). They
map Imagine's English texts to their translations in `translations/languages`; a text without one stays in English. With
a clone of craft-i18n at the revision given by PhotoCraft's `craft-i18n.rev`, regenerate them after the English file or
the menus change:

```sh
python3 tools/gen_languages.py ../craft-i18n
```

## Plug-ins

The plug-in interface is described in [plugins.md](plugins.md).

## Licenses of the components

| Component | License |
|---|---|
| Qt | LGPL 3 |
| Qt Advanced Docking System | LGPL 2.1 |
| zlib | zlib license |
| libjpeg-turbo | [IJG](../licenses/README-ijg.txt), [BSD](../licenses/LICENSE-libjpeg-turbo.txt) |
| libwebp | [BSD](../licenses/LICENSE-libwebp.txt) |
| libjxl | [BSD](../licenses/LICENSE-libjxl.txt) and [patents](../licenses/PATENTS-libjxl.txt) |
| OpenJPEG | [BSD](../licenses/LICENSE-openjpeg.txt) |
| libheif | [LGPL 3](../licenses/LICENSE-LGPL-3.0.txt) ([GPL 3](../licenses/LICENSE-GPL-3.0.txt)) |
| libaom | [BSD](../licenses/LICENSE-aom.txt) · [AOMedia](../licenses/PATENTS-aom.txt) |
| LibRaw | LGPL 2.1 ([LGPL](../licenses/LICENSE-LGPL-2.1.txt)) |
| HarfBuzz | Old MIT ([text](../licenses/LICENSE-harfbuzz.txt)) |
| Little CMS | MIT ([text](../licenses/LICENSE-lcms2.txt)) |
| Built-in ICC profiles, from PhotoCraft | CC0 (public domain) |
| WAMR | Apache 2.0 with the LLVM exception ([text](../licenses/LICENSE-wamr.txt)) |
| Lucide icons | ISC ([text](../licenses/LICENSE-lucide.txt)) |
| Dynamic Text icon, from PhotoCraft | MIT or Apache 2.0 |
| Menu tree, from PhotoCraft's menu catalogue | MIT or Apache 2.0 |

All third-party material is listed in [NOTICE](../NOTICE).
