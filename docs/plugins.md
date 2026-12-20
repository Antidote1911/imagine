# WebAssembly plug-ins

[Français](plugins.fr.md)

Imagine runs **filter plug-ins written in WebAssembly**, with the same interface as PhotoCraft (ABI v1): a
`.wasm` file built for one works in the other. It also runs the formulas of [Filter Factory filters](#filter-factory-filters)
(`.8bf`, `.afs`). Other native Photoshop plug-ins (compiled `.8bf`, CEP, UXP) are not supported.

## Installing

- **Plugins › Manage Plugins… › Install…**: checks the module, then copies it into Imagine's plug-ins folder
  (a module with the same id is replaced), or
- put `*.wasm` files in that folder yourself (**Show Folder** in the same dialog: `~/.local/share/Imagine/Imagine/plugins`
  on Linux, `%APPDATA%\Imagine\Imagine\plugins` on Windows), or
- choose a folder in **Edit › Preferences › Plug-ins › Additional Plug-ins Folder**, as in Photoshop.

Both folders are read at startup and whenever the preference changes (not recursively). A file that is not a
valid plug-in is skipped and named in the status bar. Installed filters appear in **Filter › Plug-ins**, at
the bottom of the Filter menu, sorted by name (as in PhotoCraft).

**Plugins › Manage Plugins…** (Photoshop's Plugins menu, between View and Window) lists the installed plug-ins: name,
type, version, author, file. Unchecking a plug-in disables it: it stays in its folder but leaves the menus, also at
later launches. **Uninstall** deletes its file from Imagine's folder; a plug-in from an additional folder is removed
from that folder by hand. "Plugins Panel" and "Browse Plugins…", which serve UXP plug-ins and Adobe's marketplace in
Photoshop, are greyed out.

A filter with parameters opens a dialog generated from its manifest,
and its values are remembered. Its preview shows the layer: wheel to zoom, drag to pan, **Fit**, **100 %**, and a
**Before/After** line to drag left or right (double-click: back to the middle). Only the visible area is computed, at
the displayed resolution; the document changes on OK. Filter › Last Filter repeats a plug-in too.

## The sandbox

Plug-ins run in [WAMR](https://github.com/bytecodealliance/wasm-micro-runtime) (interpreter), with:

| Limit | Value |
|---|---|
| Host imports | none (no WASI, files, network, clock or randomness): a module that imports anything is refused |
| Module size | 32 MiB |
| Linear memory | 512 MiB per instance, 2 GiB for all the bands of one run |
| Instructions | 50 M per call + 4,000 per sample for `pc_filter` (at most 2³¹ − 1 per call, WAMR's counter) |
| Run time | 60 s per run, checked between bands |
| Call stack | 256 KiB of interpreter stack |

Imagine runs as many bands at once as fit in the 2 GiB budget, so a module that declares a smaller memory maximum
(`-Wl,--max-memory=…` with wasm-ld) uses more cores (at most 4 without a declaration).

Every band (256 × 256 pixels plus the margins) runs in a fresh instance. Traps, exhausted budgets, bad
manifests, out-of-range pointers and non-zero return codes become an error message; the document is left
untouched and no history state is added. Output samples that are NaN or infinite keep their old value; all
samples are clamped to 0–1, except the colours of a 32-bit document.

A start function is allowed: Imagine calls it itself, with at most 20 M instructions.

## ABI v1

A plug-in is a core WebAssembly module (MVP plus bulk memory, sign extension, multi-value, saturating
conversions; no SIMD, no memory64) with no imports and these exports:

| Export | Signature | Meaning |
|---|---|---|
| `memory` | memory | The module's linear memory. |
| `pc_abi_version` | `() -> i32` | Must return `1`. |
| `pc_manifest` | `() -> i64` | `(len << 32) \| ptr` of the UTF-8 manifest JSON (≤ 64 KiB). |
| `pc_alloc` | `(size) -> ptr` | A block of `size` bytes the host may write, or `0`. Never freed. |
| `pc_filter` | `(buf, buf_len, width, height, channels, format, params, params_len) -> i32` | Filters the pixels in place; `0` = success. |

### Manifest

```json
{
  "id": "org.example.tone",
  "name": "Tone",
  "version": "1.0.0",
  "kind": "filter",
  "author": "Example",
  "description": "What it does.",
  "params": {
    "amount": {"type": "number", "min": 0, "max": 100, "default": 50},
    "shift":  {"type": "number", "min": 0, "max": 40, "default": 4, "unit": "px"},
    "steps":  {"type": "int", "min": 1, "max": 16, "default": 4},
    "mono":   {"type": "bool", "default": false},
    "mode":   {"type": "choice", "options": ["soft", "hard"], "default": "soft"}
  },
  "overlap": 0,
  "area": "content"
}
```

- `id`: 1–64 characters from `A-Z a-z 0-9 . _ -`; a module with the same id replaces the old one.
- `name`: the menu label, 1–64 printable characters (blank and invisible characters at the ends are removed).
  Imagine adds "…" to the menu label when the filter has parameters.
- `params`, in dialog order: names are `[A-Za-z0-9_]`, not starting with `_`, not `id`, `layer`, `target` or
  `channel`. Missing values take the default, numbers are clamped to `min..max` (ints rounded), a wrong type or
  an unknown choice is an error. `unit: "px"` marks a length in document pixels.
- `overlap` (0–256): pixels of context needed around each output pixel; each band is padded by `overlap` on
  every side, repeating the edge pixels, and only its inner rectangle is kept.
- `area`: `"content"` (default) filters the layer's non-transparent bounds grown by `overlap`; `"canvas"`
  filters everything, transparent pixels included (for generators).

### Pixels and parameters

`buf` holds `width × height × channels` little-endian `f32` samples, interleaved, row-major, 0–1, margins
included (32-bit documents may hold values above 1). As in PhotoCraft, they are the document's own channels, with no
conversion: RGBA, CMYK + alpha, Lab + alpha, gray + alpha (straight alpha). A layer mask or an alpha channel is a single
gray channel without alpha. `format` = `depth | alpha << 8 | mode << 16`: depth 8, 16 or 32; mode numbered as in PSD files
(1 Grayscale, 3 RGB, 4 CMYK, 7 Multichannel, 8 Duotone, 9 Lab). The selection is applied by the host afterwards.

`params` points at the validated parameters as JSON, plus `_image`:

```json
{"amount": 50, "mode": "soft",
 "_image": {"x": 0, "y": 256, "width": 256, "height": 256, "overlap": 0,
            "canvasWidth": 6000, "canvasHeight": 4000,
            "mode": "rgb", "depth": 8, "alpha": true, "channels": 4}}
```

`x, y` is the document position of the buffer's top-left sample (margins included).

When the preview runs on a reduced copy, `unit: "px"` values and `_image` are divided by the same reduction (ints
rounded, kept within `min..max`), as in PhotoCraft; a positive `min` limits the reduction. OK always gives the values
as chosen.

The optional manifest field `"imagineLayerCopy": true` asks Imagine to keep the original and place the
result on a separate pixel layer in one history step. It always receives sRGB-coded RGBA, whatever the document's mode. ABI v1 hosts that ignore
this extension use their usual filter output behaviour.

Two more optional fields organize the controls without changing the parameters passed to the filter.
Add `"imagineSection": "Smoothing"` to a parameter definition to display it on the Smoothing tab.
Tabs appear in the order they first occur. Parameters with no section remain visible on every tab.
At the top level, `"imaginePresets": {"Soft": {"radius": 3}}` adds a preset. Omitted parameters
return to their defaults. Imagine accepts up to 64 presets. Each preset or section name must contain
1 to 64 printable characters. Unknown parameter names, out-of-range values and incorrect types
make the manifest invalid.

## Filter Factory filters

Imagine also runs filters made with Adobe's **Filter Factory** (the formula plug-in shipped with Photoshop 3 to 5).
Only their formulas are read and interpreted: the code of a `.8bf` file is never loaded nor run.

- **`.8bf` filters made by Filter Factory** ("Make…" standalone filters, for Windows or Mac OS, and those of
  Premiere's Filter Factory): Imagine finds in the file the PARM resource that holds the four formulas, the title,
  category, copyright, slider labels and values. Any other `.8bf` (a compiled plug-in) is refused, and named in the
  status bar. Standalone filters saved by FilterFoundry with protection (encrypted data) are not read.
- **Settings files** `.afs` and `.txt` (first line `%RGB-1.0`, eight slider values, then the four formulas, each
  ended by an empty line) and `.pff` (Premiere: blue, green, red, alpha): the title is the file name, the category
  "Filter Factory", and the dialog shows the sliders the formulas read (Control 0 to 7, Map 0 to 3).

They are installed like WebAssembly plug-ins (Manage Plugins… › Install…, plug-ins folder, additional folder). As in
Photoshop, each filter appears in a submenu of the Filter menu named after its category, at the bottom of the menu
(or in the existing submenu of that name). A filter made with "pop dialog" opens a dialog with its sliders (a map
shows its two sliders under the map's name) and the same preview as the other plug-ins; otherwise it is applied at
once with its stored values. Filter › Last Filter repeats it.

The language follows Filter Factory 3.0.4 for Windows, with the lookup tables and roundings that FilterFoundry
measured: 32-bit integers (a division by zero gives 0), the C operators with Filter Factory's precedences
(`&& ||` on one level, `& ^ |` on the next; as in Filter Factory, `?:`, `&&` and `||` always evaluate all their
operands), `?:`, the comma, `//` comments, hexadecimal constants; the variables
`r g b a c i u v x y z X Y Z d D m M R G B A C I U V`; the functions `src rad ctl val map min max abs add sub dif rnd
mix scl sqr sin cos tan r2x r2y c2d c2m get put cnv rst`. FilterFoundry's additions are understood too (`rmax`,
`xmin`…, `pow`, `sqrt`, `src0`, `cnv1`…). X × Y is the bounding box of the selection, or the whole canvas; a layer
gives four channels, the Background layer three (`a` is 0 and alpha is kept), a layer mask or an alpha channel one
(gray, in `r`). A filter that uses `rnd`, `rst` or `put` is computed pixel by pixel in order, on one core, so that
it gives the same image every time; the others use all cores. `rst` (an undocumented function) follows
FilterFoundry, which does not reproduce Filter Factory exactly. The preview computes one full-size pixel per
displayed pixel, so `x`, `y`, `X`, `Y` and `src` keep their meaning at every zoom level.

## Examples

- [Beauty retouch](../examples/plugins/beauty-retouch-c) includes the ready-to-install `beauty-retouch.wasm`, C source and build script. Three-scale smoothing, edge threshold, redness, shine and the skin mask can be adjusted.
- [`examples/plugins/posterize-c`](../examples/plugins/posterize-c): a plug-in in C without the standard
  library, with the four kinds of parameters; `./build.sh` builds it with `clang --target=wasm32`.
- PhotoCraft's `examples/plugins/invert-rs` (Rust, `no_std`); its build, `tests/fixtures/invert.wasm`, is used by
  Imagine's tests.
