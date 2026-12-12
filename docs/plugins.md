# WebAssembly plug-ins

[Français](plugins.fr.md)

Imagine runs **filter plug-ins written in WebAssembly**, with the same interface as PhotoCraft (ABI v1): a
`.wasm` file built for one works in the other. Native Photoshop plug-ins (`.8bf`, CEP, UXP) are not supported.

## Installing

- **Filter › Plug-ins › Install Plug-in…**: checks the module, then copies it into Imagine's plug-ins folder
  (a module with the same id is replaced), or
- put `*.wasm` files in that folder yourself (**Filter › Plug-ins › Show Plug-ins Folder**: (`~/.local/share/Imagine/Imagine/plugins` on Linux,
  `%APPDATA%\Imagine\Imagine\plugins` on Windows), or
- choose a folder in **Edit › Preferences › Plug-ins › Additional Plug-ins Folder**, as in Photoshop.

Both folders are read at startup and whenever the preference changes (not recursively). A file that is not a
valid plug-in is skipped and named in the status bar. Installed filters appear in **Filter › Plug-ins**, at
the bottom of the Filter menu, sorted by name, above Install Plug-in… (as in PhotoCraft). A filter with parameters opens a dialog generated from its manifest,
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
samples are clamped to 0–1 (Imagine documents are 8-bit RGB).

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
included. In Imagine they are always RGBA (straight alpha): `channels` = 4 and
`format` = `8 | 1 << 8 | 3 << 16` (depth 8, alpha, RGB). The selection is applied by the host afterwards.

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
result on a separate pixel layer in one history step. It targets the RGB composite. ABI v1 hosts that ignore
this extension use their usual filter output behaviour.

## Examples

- [Beauty retouch](../examples/plugins/beauty-retouch-c) includes the ready-to-install `beauty-retouch.wasm`, C source and build script. Three-scale smoothing, edge threshold, redness, shine and the skin mask can be adjusted.
- [`examples/plugins/posterize-c`](../examples/plugins/posterize-c): a plug-in in C without the standard
  library, with the four kinds of parameters; `./build.sh` builds it with `clang --target=wasm32`.
- PhotoCraft's `examples/plugins/invert-rs` (Rust, `no_std`); its build, `tests/fixtures/invert.wasm`, is used by
  Imagine's tests.
