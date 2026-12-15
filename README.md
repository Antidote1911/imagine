# <img src="resources/app/imagine-48.png" width="40" height="40" alt="Imagine icon" align="top"> Imagine

[![Release](https://img.shields.io/github/v/release/Antidote1911/imagine?label=release)](https://github.com/Antidote1911/imagine/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/Antidote1911/imagine/release.yml?label=build)](https://github.com/Antidote1911/imagine/actions/workflows/release.yml)
[![Downloads](https://img.shields.io/github/downloads/Antidote1911/imagine/total)](https://github.com/Antidote1911/imagine/releases)
[![License](https://img.shields.io/badge/license-MIT%20%2F%20Apache--2.0-blue)](#licenses)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt)
![Platforms](https://img.shields.io/badge/platform-Linux%20%7C%20Windows-lightgrey)

[Version française](README.fr.md)

A layer-based image editor written in C++ 20 and Qt 6. Panels can be docked and detached
(Qt Advanced Docking System). The goal is to match the features of PhotoCraft with a responsive
interface; progress is tracked in [todo.md](todo.md) (in French).

Looking like Photoshop is a priority: panels, options and tools are laid out as they are in Photoshop.
The interface is available in English and French, with the vocabulary of the matching version of Photoshop.

![Imagine with an image open](docs/screenshot-en.png)

## Download

Ready-to-use builds are on the [Releases](https://github.com/Antidote1911/imagine/releases) page:

- **Linux**: `Imagine-<version>-linux-x86_64.AppImage` — make it executable (`chmod +x`) and run it.
- **Windows**: `Imagine-<version>-windows-x64-setup.exe` — the installer (for the current user, no administrator rights;
  Start menu and desktop shortcuts, uninstall from Installed apps), or `Imagine-<version>-windows-x64.zip` — unzip it
  anywhere and run `imagine.exe`. On Windows, Imagine checks GitHub for a new version once a day (Help › Check for
  Updates…): « Install » downloads it, checks its SHA-256 checksum, installs it and restarts Imagine.

The language follows the system on first launch (French if the system is in French, English otherwise);
change it in Edit › Preferences › Interface › UI Language (takes effect on the next launch).

## Status (version 0.8)

- Interface laid out like Photoshop: options bar, toolbar (all 71 Photoshop tools, all working), complete
  menus in English or French (commands not done yet are greyed out), panels of the "Essentials" workspace with the column of
  panels collapsed to icons (an icon or tab dragged out becomes a regular panel); PhotoCraft's look: its own title bar holding the menus, flat fields, drop shadow
  under the image
- Tabbed documents, layers with opacity, visibility and all 27 Photoshop blend modes; each layer has its own position and
  keeps what falls outside the document (Move tool)
- Locked "Background" layer as in Photoshop (opaque, always at the bottom; becomes a layer with a click on its
  lock or a double-click)
- Layer groups (pass through or isolated, with a mask), opened or closed in the Layers panel; layer locks
  (transparent pixels, image pixels, position, all); several layers selected at once (Ctrl + click,
  Shift + click) to group, merge, delete or move them
- Selections: rectangle, ellipse, single row, single column, lasso, polygonal lasso, magic wand; add, subtract,
  intersect; feather; select all, deselect, reselect, inverse; Select › Modify (border, smooth, expand,
  contract, feather), grow, similar; the brush and the eraser respect the selection
- Pencil (hard edge, auto erase); eraser in brush, pencil or block mode
- Airbrush build-up
- Paint symmetry (vertical, horizontal, dual axis, diagonal, radial, mandala)
- Stroke smoothing (Smoothing % with Pulled String Mode, Stroke Catch-Up, Catch-Up on Stroke End, Adjust for Zoom)
- Brushes panel with the General Brushes presets; Edit › Define Brush Preset turns the selection into a sampled tip
- Brush Settings panel (F5): tip angle, roundness and flips, Shape Dynamics, Scattering, Color Dynamics and Transfer, with a stroke preview
- Retouching tools (rules from PhotoCraft, measured on Photoshop): Blur, Sharpen (Protect Detail), Smudge
  (finger painting), Dodge and Burn (range, exposure, Protect Tones), Sponge (desaturate or saturate,
  Vibrance), Color Replacement and Background Eraser (sampling, limits, tolerance); Alt swaps Dodge and Burn, Blur and Sharpen
- Magic Eraser (tolerance, contiguous, all layers, opacity; the Background becomes Layer 0)
- Clone Stamp (Alt-click sets the source; Aligned; sample current layer, current and below, or all layers) and the
  Clone Source panel: five sources, even in another document, offset, scale, angle, flips and the source overlay
- History Brush and the eraser's Erase to History, from the document as it was opened
- Healing Brush: Alt+click sets the source (shared with the Clone Stamp); the copied texture takes the colour
  and lighting around the stroke (Poisson blending, from PhotoCraft); Replace mode, Aligned, Sample
- Content-Aware fill (multi-scale PatchMatch, after PhotoCraft): Edit › Fill › Content-Aware, Spot Healing Brush
  (its default type) and the Patch tool
- Content-Aware Move: drag a selection; its old place is filled from its surroundings (Move) or kept (Extend)
- Mixer Brush (`B`): wet paint that picks up and blends the layer's colours
- Artboard tool (`V`): draw artboards (or place them with a click, in preset sizes) that clip their layers and paint
  their background; the canvas grows to hold them; dragging an artboard moves it with its contents; Layer › New ›
  Artboard…, Artboard from Group and Artboard from Layers…
- Frame tool (`K`): draw a frame (rectangle, ellipse, triangle, polygon, custom shape, with a stroke); drawn over a
  layer, it takes that layer as its image, clipped to the shape; dragging inside a frame moves its image; Layer ›
  New › Frame from Layers… and Convert to Frame
- Adjustment Brush (`B`): paint an adjustment (Levels, Curves, Exposure…) where you want it; the stroke makes the
  adjustment layer and paints its mask (Add, Subtract), "Choose an object" applies it to an object in one click,
  Overlay shows the painted areas
- Selection Brush (`L`): a brush stroke paints the selection (Alt subtracts)
- Art History Brush (`Y`): oriented dabs paint the source history state in eight styles
- Magnetic Lasso (`L`): the border snaps to the image's edges as the pointer moves
- Note tool (`I`) and Notes panel: notes with an author and a colour, kept in the document
- Count tool (`I`): numbered markers in count groups, kept in the document and its history
- Quick Selection tool (`W`): the selection grows to the image's edges from a brush stroke
- Patterns: Patterns panel, Edit › Define Pattern, Fill and Paint Bucket with a pattern, Pattern Stamp tool
  (`S`), pattern source of the Healing Brush, Pattern fill layer
- Gradients panel and gradient picker: gradient presets in groups, with colour and opacity stops
- Adjustments panel: one click adds an adjustment layer
- Histogram panel: channels, source, statistics, level under the pointer
- Navigator panel: thumbnail with the view frame, zoom field and slider
- Properties panel: document (canvas size and orientation, rulers, grids, guides), layer (Transform W/H/X/Y, Align and
  Distribute, Quick Actions), layer mask and vector mask (Density, Feather, Refine, mask buttons)
- Layer mask display: Alt + click its thumbnail shows it alone, `\` shows it as a red overlay; Mask Options… sets
  the overlay colour and opacity
- Info panel (F8): color under the pointer, position, selection size, document size; Color Sampler tool (up to
  10 points, saved with the document); each readout and each point has its own mode (actual, grayscale, RGB, Web,
  HSB, CMYK, Lab, total ink, opacity)
- Remove tool: paint over an object (or around it) and it is replaced by its surroundings
- Spot Healing Brush: the stroke is filled from around it (Content-Aware, Create Texture or Proximity Match)
  and blended in
- Patch: lasso a selection, then drag it to repair it from elsewhere (Source) or to copy it there
  (Destination), blended in
- Red Eye: click on a red pupil or drag a rectangle around the eye (Pupil Size, Darken Amount)
- Ruler: measure line and protractor (Alt), saved with the document, values in the options bar (in pixels or in the measurement scale's units), Straighten Layer (Alt: no crop)
- Image › Analysis (rules from PhotoCraft): Set Measurement Scale, Select Data Points, Record Measurements (selection: area,
  perimeter, circularity, gray values per 8-connected feature; ruler: length and angle; count), Measurement Log panel with
  CSV export, Place Scale Marker
- Image › Adjustments with live preview: Brightness/Contrast, Levels, Curves, Exposure, Vibrance, Hue/Saturation, Color Balance,
  Black & White, Photo Filter, Channel Mixer, Gradient Map, Selective Color, Shadows/Highlights,
  Color Lookup (.cube), HDR Toning, Match Color, Replace Color, Invert, Posterize, Threshold,
  Desaturate, Equalize (formulas measured on Photoshop, from PhotoCraft); Levels and Curves black, gray and white point
  eyedroppers that sample the image, from the dialog as from the Properties panel; Auto and Auto Color Correction
  Options (algorithm, snap neutral midtones, target colors and clipping); Black & White Auto; Replace Color with
  Add/Subtract from Sample and Localized Color Clusters; Curves pencil mode (draw, Shift for straight segments,
  Smooth, back to points); Tab / Shift+Tab hide the panels; shape layer strokes (color, width, solid/dashed/dotted, inside/center/outside, caps
  and corners); Gradient Editor (presets, smoothness, color and opacity
  stops, midpoints) and the Perceptual, Linear, Classic and Smooth interpolation methods, for the Gradient tool,
  Gradient Map, gradient fill layers and Gradient Overlay
- Filter menu with live preview (rules from PhotoCraft): Average, Blur, Blur More, Box, Gaussian, Motion,
  Radial, Surface, Smart, Shape and Lens Blur; Blur Gallery (Field, Iris, Tilt-Shift, Path, Spin); Add Noise, Despeckle, Dust & Scratches, Median, Reduce Noise; Sharpen, Sharpen More,
  Sharpen Edges, Unsharp Mask, Smart Sharpen; Twirl, Pinch, Spherize, Ripple, Wave, Polar Coordinates, Displace, Shear,
  ZigZag; Facet, Fragment, Mosaic, Color Halftone, Crystallize, Mezzotint, Pointillize; Clouds, Difference
  Clouds, Fibers, Lens Flare, Lighting Effects; Diffuse, Emboss, Find Edges, Solarize, Tiles, Trace Contour, Wind, Oil Paint, Extrude; High Pass, Minimum, Maximum,
  Offset, Custom, HSB/HSL; De-Interlace, NTSC Colors; Last Filter (Ctrl+Alt+F)
- Filter Gallery: the 47 filters of Photoshop's gallery (Artistic, Brush Strokes, Distort, Sketch, Stylize,
  Texture) stacked as effect layers (eye, new, delete, drag to reorder), with thumbnails and a zoomable preview;
  also as a smart filter
- Adjustment layers: the 16 of Photoshop (Layer › New Adjustment Layer and the Layers panel button), with mask,
  opacity and blend mode; edited live in the Properties panel (clip to layer, hold for previous state, reset, visibility,
  delete); saved in `.imagine`
- Fill layers: Solid Color and Gradient (five styles, angle, scale, align with layer); Layer › Rasterize
- Clipping masks (Ctrl+Alt+G, Alt+click on the line between two layers, "Use Previous Layer to Create Clipping Mask"; adjustment layers can be a base); fill opacity
- Advanced blending: channels, knockout (none, shallow, deep), Blend If with split sliders, and the five group options (blend interior effects, blend clipped layers, transparency shapes, layer and vector masks hide effects)
- Painting modes as in Photoshop: every blend mode for the brush, paint bucket, gradient and Fill, plus Behind
  and Clear
- Cut, copy, paste (system clipboard), paste in place, paste into and outside a selection, clear; fill, paint bucket, gradient
- Layer masks: reveal or hide all or the selection, from transparency, apply, delete, enable, link; paint them
  with the brush, eraser, fill, paint bucket and gradient
- Free transform (scale, rotate, skew, move) of a layer or of the selection, with repeat; arbitrary image rotation
- Paths: Pen, Freeform Pen and Curvature Pen (`P`), Add, Delete and Convert Anchor Point, Path Selection and Direct Selection (`A`); Paths panel (work path, saved paths, fill, stroke, load as selection with Ctrl+Enter, make work path from the selection); paths follow crops, resizes and rotations
- Layer styles: drop shadow, inner shadow, outer and inner glow, bevel and emboss, satin, color, gradient and pattern overlays, stroke; Layer Style dialog with live preview, global light, copy/paste/clear style, scale effects, hide all effects, rasterize style, create layers from the effects; `fx` and the effects list in the Layers panel; Styles panel (presets, New Style)
- Channels panel: RGB, Red, Green, Blue and alpha channels (`Ctrl+2` to `Ctrl+9`), one channel shown alone or as a colored overlay, painting into a channel, Save Selection and Load Selection, Channel Options
- Selection tools: drag inside the selection or use the arrow keys to move its outline; Space while drawing moves the shape; Alt when releasing the Lasso switches to straight segments
- Layer › Hide Layers, Link Layers (linked layers move together), Select Linked Layers
- Edit › Purge (Undo, Clipboard, Histories, All)
- Edit › Transform › Distort and Perspective (Ctrl-drag a corner for free corners)
- File › Scripts › Image Processor (JPEG into a « JPEG » subfolder, optional fit, copyright)
- File › Scripts › Load Files into Stack (one layer per file, first file on top)
- File › Package (a folder with the document and its Links folder)
- Edit › Search (Ctrl+F: menu commands and tools, accents and case ignored)
- Edit › Find and Replace Text (all layers or the selected ones, forward or backward, match case, whole word, ignore accents)
- Photoshop's Color Picker (field and slider for H, S, B, L, a, b, R, G, B; HSB, Lab, RGB, CMYK and hex fields; Only Web Colors)
- Character Styles and Paragraph Styles panels: create, apply, overrides ("+"), clear override, redefine, options,
  delete; the styles are kept in the document
- Type › Replace All Missing Fonts, Resolve Missing Fonts, Save and Load Default Type Styles
- Type › Warp Text: the fifteen styles, horizontal or vertical, bend and distortions, with live preview
- Type › OpenType: ligatures, alternates, swash, ordinals, fractions, numerals, stylistic sets
- View › Show › Smart Guides while moving a layer
- View › Pixel Aspect Ratio: Photoshop's presets and a custom factor, with aspect ratio correction
- Glyphs panel: the font's characters by category, recently used glyphs, double-click to insert
- Paragraph panel: the seven alignments (justify included), indents, space before and after
- Character panel: leading, tracking, kerning, scales, baseline shift, faux bold and italic, caps, super/subscript, underline, strikethrough
- Type › Font Preview Size: a sample of each font in the font list
- Layers panel filter (kind, name, effect, mode, attribute, colour, selected); Select › Find Layers, Isolate Layers
- Window › Arrange: tile documents (2-up to 6-up, tile all), cascade or float them
- Edit › Menus: hide menu commands or give them a colour
- Edit › Toolbar: reorder tool groups, move tools to Extra Tools (the « … » button)
- File › Export › Color Lookup Tables (.CUBE, from the adjustment layers)
- File › Export › Paths to Illustrator (.ai)
- File › Scripts › Statistics (median, mean, maximum… of a stack of images)
- File › Automate › Contact Sheet II (folder, files or open documents; captions as type layers; optional flattening)
- File › Open As (format chosen in the dialog, whatever the extension) and File › Automate › Fit Image
- Window › Arrange: Match Zoom, Location, Rotation and All across open documents
- View › Flip Horizontal: mirrors the view of a document without changing its pixels
- Workspaces: Essentials, Photography, Painting, Pixel Art, Graphic and Web, Motion; each keeps its changes until reset; new, delete and lock
- Status bar: editable zoom field and the document information menu (sizes, dimensions, current tool, layer count…)
- Right-click menus: Layers panel (layer, group, several layers, thumbnail, mask, vector mask, effects), canvas (per tool), document tab
- Double-click a type layer's thumbnail, or a text with the Move tool, to edit it; scroll bars on the document
- Layer › Copy CSS (class, background, opacity, position, size and z-index as Photoshop writes them)
- File › Export › Export Preferences (Quick Export format, quality, location in a `name-assets` folder, metadata)
- File › File Info (Basic: title, author, description, keywords, copyright; kept as XMP in PNG files)
- File › Print and Print One Copy (position, scale to media, crop and registration marks, labels, emulsion down, negative; printer or PDF)
- File › Export › Export As and Layer › Export As (PNG, JPG, GIF; image and canvas size, Scale All with suffixes)
- Edit › Content-Aware Scale (seam carving, with Amount, an alpha channel or skin tones to protect)
- Edit › Puppet Warp: pins on a mesh over the layer's opaque pixels, deformed as rigidly as possible (Rigid,
  Normal, Distort), with Density, Expansion, Show Mesh, pin depth and fixed rotation (Alt-drag); Alt-click
  removes a pin, Ctrl+Z steps back through the pins, Enter applies; View › Show › Mesh shows or hides the mesh, and
  View › Show › Edit Pins hides the Blur Gallery pins
- Edit › Perspective Warp: in Layout mode, draw planes along the image's perspective (a corner dropped near another
  plane's corner snaps and links them); in Warp mode, drag the corners and the image follows; automatic
  straightening of near-vertical and near-horizontal edges, Shift-click to straighten one edge
- File › Automate › Crop and Straighten Photos (each photo of a scan opens upright in its own document)
- Edit › Transform › Warp: Bézier grid with splits, 3 × 3 to 5 × 5 grids and the fifteen warp styles
- View › Screen Mode: standard, full screen with menu bar, full screen (`F`, `Shift+F`)
- Layer › Combine Shapes (unite, subtract, intersect, exclude, merge components)
- Filter › Render › Flame, Picture Frame and Tree (PhotoCraft's renderers)
- File › Automate › Lens Correction: corrects a folder of images, the generic profile picked from the EXIF focal length (PhotoCraft's rules)
- Filter › Lens Correction (`Ctrl+Shift+R`): Remove Distortion, Straighten, Move Grid tools; distortion, chromatic aberration, vignette, perspective, angle, scale, auto scale, edge modes, generic lens profiles (PhotoCraft's model)
- Filter › Liquify (`Ctrl+Shift+X`): Forward Warp, Reconstruct, Smooth, Twirl, Pucker, Bloat, Push Left, Freeze and Thaw Mask, mask options, mesh display, save and load, backdrop (PhotoCraft's algorithms)
- File › Scripts › Flatten All Layer Effects
- Select › Transform Selection
- Select › Color Range (sampled colors in Lab, hue families, tones, skin tones; localized color clusters)
- View › Actual Size, Print Size, Fit Layer(s) on Screen; Show › Pixel Grid, Selection Edges, Layer Edges
- Layer › Delete › Hidden Layers
- Image › Apply Image and Calculations (new channel, new document or selection)
- File › Export › Layers to Files (BMP, JPEG, TIFF, PNG-24; visible layers only, trim)
- File › Export › Artboards to Files (BMP, JPEG, PDF, TIFF, PNG-24) and Artboards to PDF (one multi-page document or
  one per artboard, ZIP or JPEG encoding): overlapping areas, background, artboard name in a border; View › Fit
  Artboard on Screen, Show › Artboard Guides, Clear Selected Artboard Guides
- Smart Objects, embedded or linked: Layer › Smart Objects (convert, New Smart Object via Copy, Edit Contents in its
  own tab, Replace and Export Contents, Relink, Update Modified Content, Embed, Convert to Linked, Convert to Layers,
  Reset Transform, Stack Mode), File › Open as Smart Object, Place Embedded and Place Linked; transforms are lossless
  (always resampled from the contents), copies share their contents, a linked file that changed is updated when you
  come back to Imagine; Layers panel badge and Smart Object filter; Statistics, Load Files into Stack, frames and
  Package use them
- Smart Filters: a Filter menu command applied to a Smart Object becomes a smart filter, redone at each render;
  Layers panel rows (filter mask, each filter with its eye, double-click to edit it or its Blending Options),
  Layer › Smart Filter (disable, filter mask, Blending Options, clear), Filter › Last Filter; saved with their
  settings
- Layer Comps panel: layer visibility, position and appearance recorded and restored, Last Document State, update one
  property, warning for deleted layers; File › Export › Layer Comps to Files
- Actions panel: records menu commands with their dialog settings, plays them back (accelerated, step by step, with a
  pause), steps and dialogs turned on or off, stops, Insert Menu Item, function keys, Button Mode, sets saved and
  loaded; File › Automate › Batch (folder or opened files, save and close or folder, file naming, error log)
- Layer › Arrange › Reverse; Layer › Quick Export as PNG (the layer alone, trimmed)
- Image › Duplicate; Layer › Rename Layer; Layer › Matting (Defringe, Remove Black Matte, Remove White Matte)
- Edit › Stroke (inside, center or outside, mode and opacity)
- Edit › Fade (opacity and mode of the last filter, adjustment, fill or stroke)
- Quick Mask mode (`Q`, toolbar button): paint the selection as a red overlay
- Auto Tone, Auto Contrast and Auto Color; Merge Visible; Select › All Layers
- Image Size with resolution, physical units and the Resample option
- New Document dialog laid out like Photoshop (categories and presets, recent sizes and clipboard, units, orientation, resolution, background contents)
- New Layer dialog (clipping mask, color, mode, opacity, fill with neutral color); layer colors (right-click the eye)
- Move tool with a selection: moves the selected pixels (Alt duplicates them, arrow keys nudge them); without a selection, Alt + drag duplicates the layer and Shift + click with Auto-Select adds a layer to the selection
- Rulers (`Ctrl+R`), guides (drag from the rulers, New Guide, New Guide Layout, New Guides From Shape, lock, clear, edit selected), grid (`Ctrl+'`), Extras (`Ctrl+H`) and snapping (`Ctrl+Shift+;`) to guides, grid, layers, slices and document bounds
- Move tool: Auto-Select (layer or group, Ctrl for a single click), Show Transform Controls, align and distribute buttons; Layer › Align and Layer › Distribute
- Slices (`C`): Slice and Slice Select tools (draw, select, move, resize, stacking order, promote, divide, align and distribute, Slice Options), layer-based slices, View › Lock Slices and Clear Slices; slices are saved in `.imagine` files
- Object Selection (`W`): drag a rectangle or a lasso around an object, or click it (Object Finder); Select › Subject and the « Select Subject » buttons find the most salient object (PhotoCraft's GrabCut and saliency method); Layer › Mask All Objects turns the objects found into the layer mask
- Window › Arrange › New Window: a second view of the same document (own zoom, scroll and rotation)
- View › Pattern Preview (the document tiled around itself, moves wrap at the canvas edges, PhotoCraft's rule) and Pixel Art Preview (crisp pixels at every zoom)
- View › Proof Setup and Proof Colors (`Ctrl+Y`): CMYK plates, Legacy Macintosh RGB, colour blindness (protanopia, deuteranopia), per window (PhotoCraft's rules)
- Select › Convert to Shape: the selection outline becomes a shape layer filled with the foreground colour (PhotoCraft's rule)
- Select › Sky: blue, overcast or sunset sky, also seen through branches (PhotoCraft's method)
- Select › Focus Area…: the in-focus parts of the image, with In-Focus Range, Image Noise Level, Soften Edge and Photoshop's six outputs (PhotoCraft's method)
- Type: Horizontal and Vertical Type and the two Type Mask tools (`T`): a click starts point text, a drag a paragraph box; font, style, size, anti-aliasing, alignment and colour in the options bar and in the floating Contextual Task Bar under the text being typed (font, size, colour, alignment, Warp Text; drag it by its grip, pin or reset its position, Window › Contextual Task Bar); Ctrl+Enter commits, Esc cancels; text layers stay editable through resizing and transforms; Type menu: anti-aliasing, orientation, Create Work Path, Convert to Shape, point/paragraph conversion, Rasterize Type Layer
- Shapes: Rectangle, Ellipse, Triangle, Polygon (with stars), Star, Line (with arrowheads) and Custom Shape (34 built-in shapes from PhotoCraft, Shapes panel, Edit › Define Custom Shape) (`U`), in Shape mode (shape layers), Path mode or Pixels mode; Shift for squares, circles and 45° lines, Alt to draw from the centre, a click opens « Create Rectangle »; shape layers can be edited with the path tools and transformed with Free Transform
- Vector masks: Layer › Vector Mask (Reveal All, Hide All, Current Path, Delete, Enable, Link) and Layer › Rasterize › Shape, Fill Content and Vector Mask
- Perspective Crop tool (`C`): drag a box or click four corners, move each corner, Enter straightens the quad
- Crop tool, image size, canvas size, trim, reveal all, rotation and flip of the image or of a layer
- Brush and eraser (size, hardness, opacity, flow), pen pressure for size and opacity, eyedropper, hand, zoom
- Zoom tool: Photoshop's zoom stops on click, Scrubby Zoom (drag left or right), zoom marquee (with Scrubby Zoom off, or
  with Shift), continuous zoom while the button is held, Zoom All Windows, Resize Windows to Fit (floating documents),
  Fill Screen; Hand: Scroll All Windows (or Shift); double-click the Zoom tool: 100%, the Hand: Fit on Screen
- History (50 states by default)
- Recent files, preferences (tooltips, wheel zoom, animated zoom, zoom resizes windows, zoom clicked point to center, recent file list length, history states, GPU), editable
  keyboard shortcuts (Edit > Keyboard Shortcuts…)
- Tool options are kept from one launch to the next: active tool, colours, brushes (tip and dynamics included)
- Tool Presets panel and picker: a tool with its options (and optionally its colour) under a name
- Modifier Keys panel: latch Shift, Ctrl and Alt for touch and pen input on the image
- GPU display (OpenGL), merged image computed in tiles on several cores and at several scales: smooth zoom
  and scrolling on large images
- WebAssembly filter plug-ins, with PhotoCraft's interface (ABI v1: the same `.wasm` works in both), run in a
  sandbox (WAMR interpreter: no imports, instruction, memory and time budgets): Filter › Plug-ins, Plugins ›
  Manage Plugins… (install, enable, uninstall), dialog generated from the manifest with a zoomable before/after preview, Edit › Preferences ›
  Plug-ins › Additional Plug-ins Folder. See [docs/plugins.md](docs/plugins.md)
- Filter Factory filters: the formulas of `.8bf` filters made by Adobe's Filter Factory (never their code) and of
  `.afs` settings files, interpreted as in Filter Factory 3.0.4; one Filter submenu per category, as in Photoshop.
  See [docs/plugins.md](docs/plugins.md#filter-factory-filters)
- The [beauty retouch plug-in](examples/plugins/beauty-retouch-c) evens out skin tone, local redness and shine on a separate layer: fine, medium and large smoothing, adjustable skin mask that can be displayed.
- Menus taller than the screen scroll (arrows at the top and bottom) instead of running off the bottom
- Layered file format `.imagine` (layers, positions, masks, selection)
- Opens the formats Qt can read; saves PNG, JPEG, WebP, TIFF, BMP (flattened image)

## Building

You need CMake 3.24, C and C++ 20 compilers, zlib and Qt 6.5 or newer. Qt Advanced Docking System and the
WebAssembly Micro Runtime (WAMR) are downloaded at configure time.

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

Translations: the sources are written in French; `translations/imagine_en.ts` holds the English version
(Qt Linguist). After changing interface texts, run `lupdate -source-language fr_FR -locations none -no-obsolete src -ts translations/imagine_en.ts` and
fill in the new entries. `IMAGINE_LANG=en` or `IMAGINE_LANG=fr` forces a language without touching the
preferences.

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
| V, M, L, W | move, rectangular or elliptical marquee, lasso, magic wand (Shift + letter: next tool of the group) |
| B, E, G, I, H, Z | brush or pencil, eraser, gradient or paint bucket, eyedropper, hand, zoom |
| O | dodge, burn or sponge |
| S, Y | clone stamp, history brush |
| Ctrl+X, Ctrl+C, Ctrl+Shift+C, Ctrl+V, Ctrl+Shift+V, Del | cut, copy, copy merged, paste, paste in place, clear |
| F5 | Brush Settings panel |
| Shift+F5; Alt or Ctrl + Backspace | fill; fill with the foreground or background color |
| C; Enter or double-click, Esc (crop) | crop tool; commit, cancel |
| Ctrl+Alt+I, Ctrl+Alt+C | image size, canvas size |
| Ctrl+L, Ctrl+M, Ctrl+U, Ctrl+B, Ctrl+Alt+Shift+B | levels, curves, hue/saturation, color balance, black & white |
| Ctrl+I, Ctrl+Shift+U | invert, desaturate |
| Click, Shift + click, Ctrl + click on a thumbnail (Layers panel) | target the layer or its mask, disable the mask, load as selection |
| Ctrl + click, Shift + click on a row (Layers panel) | add a layer to the selection, select a range |
| Ctrl+G, Ctrl+Shift+G, Ctrl+E | group layers, ungroup, merge (layer down, group, or selected layers) |
| Ctrl+/ | lock layers |
| Ctrl+K, Ctrl+Alt+Shift+K | preferences, keyboard shortcuts |
| Tab, Shift+Tab | hide or show the panels, tools and options bar; the panels only |
| Ctrl+Alt+P, Ctrl+Alt+S, F12 | close the other documents, save a copy, revert to the saved file |
| Ctrl+Alt+Z | toggle the last history state |
| R; Shift (drag), Esc | rotate view; 15° steps, reset |
| Ctrl+T, Ctrl+Shift+T | free transform, repeat the last transform |
| Shift, Alt, Ctrl (free transform) | toggle proportions or 15° steps, from the center, skew on a side handle |
| Enter or double-click, Esc, arrows (free transform) | commit, cancel, move by 1 px (10 with Shift) |
| Shift, Alt, Shift + Alt when pressing (selection) | add, subtract, intersect |
| Shift, Alt while dragging (selection) | square or circle, from the center |
| Enter, Esc, Backspace (polygonal lasso) | close, cancel, remove the last point |
| Arrows (move) | 1 px; with Shift: 10 px |
| Ctrl+A, Ctrl+D, Ctrl+Shift+D, Ctrl+Shift+I, Shift+F6 | select all, deselect, reselect, inverse, feather |
| Space or middle button | pan the view |
| Ctrl+Space, Alt+Space (click or drag) | zoom in, zoom out, whatever the tool |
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

Qt Advanced Docking System is under LGPL 2.1; Qt under LGPL 3; zlib under the zlib license; WAMR under Apache 2.0
with the LLVM exception (`licenses/LICENSE-wamr.txt`); the Lucide icons under the ISC license
(`licenses/LICENSE-lucide.txt`). The menu tree comes from PhotoCraft's menu catalogue (MIT or Apache 2.0).
