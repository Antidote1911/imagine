# Keyboard shortcuts

[Français](shortcuts.fr.md) · [Back to the README](../README.md)

The shortcuts are the same as in Photoshop. This page lists the main ones; the others are shown next to each command
in the menus. You can change them in Edit › Keyboard Shortcuts… (Ctrl+Alt+Shift+K).

## Home screen

| Key | Action |
|---|---|
| Ctrl+N, Ctrl+O | create a document, open a file |
| Ctrl+V | open the clipboard image in a new document |
| Enter or Space | open the selected recent file |
| Delete | remove the selected file from the list without deleting it from disk |
| Esc | return to the editor |

## Tools

Tap a letter to keep the new tool or hold it to use the tool temporarily. For example, hold **R**,
drag to rotate the view and release **R** to return to the brush. If you release the key while
dragging, the switch waits until you finish the gesture. Hold a second letter to use that tool until
both keys are up. **Shift + letter** keeps the new tool. Tools of different groups can share a letter; Shift + letter then
cycles through them in toolbar order. Set the delay in **Preferences › Tools**
(200 to 2,000 ms).

| Key | Action |
|---|---|
| V, M, L, W | move, rectangular or elliptical marquee, lasso, magic wand (Shift + letter: next tool of the group) |
| B, E, G, I, H, Z | brush or pencil, eraser, gradient / paint bucket / outline fill, eyedropper, hand, zoom |
| O | dodge, burn or sponge |
| S, Y | clone stamp, history brush |

## Painting and color

| Key | Action |
|---|---|
| [ and ]; with Shift | brush size; hardness |
| Alt + right-drag | brush size and hardness |
| Alt + letter, F10 | open a menu or move to the menus; a row's underlined letter picks it |
| Double-click an adjustment slider | restore its default value |
| Shift + Alt + right-click | color picker on the image |
| Ctrl + right-click | layers under the pointer, with every tool |
| Enter (Brush) | Opacity field |
| Shift + click beside the image (Paint Bucket) | pasteboard color |
| hold Alt + Shift (Clone Stamp) | show the source overlay |
| Page Up, Page Down | scroll by one screen (Ctrl: sideways; Shift: 10 points) |
| Home, End | go to the top left, bottom right corner of the image |
| Key left of 1, held (Brush, Pencil) | erase |
| Ctrl + Enter, with Shift, Alt or both (path tools) | path to selection: replace it, add, subtract, intersect |
| Ctrl + click on the image, with Curves open | Add a point to the curve; with Shift, to Red, Green and Blue |
| Alt + an adjustment in the Image menu | Open it with its last settings |
| Shift, Line tool | Keep the line on the axis within 30°, otherwise at 45° |
| Ctrl + Shift + Q (while editing type) | tracking to 0 |
| Ctrl + Shift + X (while editing type) | horizontal scale to 100% |
| Ctrl + Alt + Shift + X (while editing type) | vertical scale to 100% |
| Ctrl + Alt + Shift + A (while editing type) | automatic leading |
| Layers panel, Opacity and Fill: Enter, Escape | commit, cancel; the keyboard goes back to the image |
| Shift + right-click | modes of the painting tool |
| Alt + click a toolbar slot | next tool in the group |
| Ctrl + Alt + Shift + N | new layer without a dialog |
| , and . | previous, next brush preset |
| ← and → (painting tools) | rotate the tip |
| Shift + click | straight line from the last point |
| Alt + click (brush) | pick a color |
| Ctrl (shape tools) | use the Path Selection tool while held |
| Alt + click (shape tools, Shape mode) | pick the foreground color and the fill, with no shape layer active |
| Shift + click (Type tool, several root layers selected) | new text above the topmost one |
| Alt + click (Mixer Brush) | load the image under the brush tip or the color at the pointer, depending on the load setting |
| X, D | swap colors, black and white |
| Digits (Blur tool) | Strength |
| Shift + plus or minus, Shift+Alt+letter | cycle through blend modes or choose one for the tool or selected layers, even during Free Transform |
| F5 | Brush Settings panel |
| Shift+F5; Alt or Ctrl + Backspace; Ctrl+Alt+Backspace | fill; fill with the foreground or background color; fill from history |

## View

| Key | Action |
|---|---|
| Space or middle button | pan the view |
| Space + right-click; with Ctrl or Alt | Hand tool menu; Zoom tool menu |
| Wheel | scroll; with Shift: one page; with Ctrl: horizontal; with Alt: zoom by 10% |
| Ctrl+Space, Alt+Space (click or drag) | zoom in, zoom out, whatever the tool |
| Ctrl, Alt with the Hand tool (click or drag) | zoom in, zoom out |
| Ctrl+Tab, Ctrl+Shift+Tab | next, previous document, in opening order |
| Ctrl-drag in the Navigator thumbnail | fit the outlined area on release, Esc to cancel |
| Ctrl-click in the Navigator thumbnail | zoom in one step and center the view on the chosen point |
| Drag across the Histogram graph | keep a range of levels selected, click or press Esc to clear it |
| ← or → in the Histogram | adjust the upper end of the range, hold Shift to adjust the lower end |
| Double-click the Histogram graph | count every pixel without using the cache |
| Ctrl+Alt+=, Ctrl+Alt+- | zoom in, zoom out, with Zoom Resizes Windows inverted for that zoom |
| R; Shift (drag), Esc | rotate view; 15° steps, reset |
| Ctrl+Y, Ctrl+Shift+Y | proof colors, gamut warning |
| Tab, Shift+Tab | hide or show the panels, tools and options bar; the panels only. Move the pointer to the edge to reveal them |

## Selections

| Key | Action |
|---|---|
| Ctrl+A, Ctrl+D, Ctrl+Shift+D, Ctrl+Shift+I, Shift+F6 | select all, deselect, reselect, inverse, feather |
| Shift, Alt, Shift + Alt when pressing (selection) | add, subtract, intersect |
| Shift, Alt while dragging (selection) | square or circle, from the center |
| Enter, Esc, Backspace (Polygonal or Magnetic Lasso) | Close, cancel, remove the last point |
| Alt-click, Alt-drag, Alt+Enter (Magnetic Lasso) | Place a straight segment, draw freehand, close with a straight line |
| Alt + drag (Polygonal Lasso), Alt (Lasso) | Draw freehand, draw straight segments |
| Ctrl+Alt + drag (tools that borrow Move) | Move a copy |
| [ or ], Shift+[ or Shift+] (Magnetic Lasso) | Change the width by one pixel, set the width to 1 or 256 pixels |
| Alt, Shift-click (Selection Brush) | Switch between adding and subtracting for one stroke, draw a straight line from the previous endpoint |
| Esc, Enter (Selection Brush) | Finish the stroke at the current point, focus the opacity field between strokes |
| Hold N (Object Selection) | Preview all detected objects. Change this key in Keyboard Shortcuts › Tools › Toggle Preview Mode |
| Shift-click, Alt-click, hold Ctrl (Color Range) | Add a sample, subtract a sample, switch the thumbnail between Image and Selection temporarily |
| Ctrl+Alt+R | Select and Mask |
| W, R, B, L, H, Z (Select and Mask) | Quick Selection and Object Selection, Refine Edge Brush, Brush, Lasso and Polygonal Lasso, Hand, Zoom |
| O, M, V, A, T, K, Y, F (Select and Mask) | Onion Skin, Marching Ants, Overlay, On Black, On White, Black & White, On Layers, next view |
| J, P, X held, E, [ and ] (Select and Mask) | show edge, show original, image without the view, add or subtract, brush size |
| Shift + ↑ or ↓, Ctrl + ↑ or ↓ (number field in a dialog or panel) | ten steps, a tenth of a step |
| B, L, H, Z (Content-Aware Fill) | Sampling Brush, Lasso, Hand, Zoom |
| E, [ and ], Ctrl+H (Content-Aware Fill) | next tool mode, brush size, hide the sampling area tint |

## Channels

| Key | Action |
|---|---|
| Ctrl+2 | Target the composite channel (every ink in a Multichannel document) |
| Ctrl+3 through Ctrl+9 | Target the color channels, then the alpha channels in panel order |
| Ctrl+Alt+2 | Load the composite image’s luminosity as a selection |
| Ctrl+Alt+3 through Ctrl+Alt+9 | Load a channel as a selection |
| Key left of 1 | Show or hide the color channels |
| Ctrl+\ | Target the active layer’s mask |

In **Edit › Keyboard Shortcuts**, select **Use Legacy Channel Shortcuts** and click **OK**.
Ctrl plus the grave accent targets the composite channel. Ctrl+1 through Ctrl+9 target the
channels starting with the first color channel. In grayscale images, Ctrl+1 also targets Gray
and Ctrl+2 targets the first alpha channel. Add Alt to load a channel as a selection.
Ctrl+Alt+0 still zooms to 100%.

These keys work in RGB at all bit depths. In CMYK, Lab and grayscale, they apply in 8-bit
documents when the layer mask is not targeted. Other modes keep the standard shortcuts.

## Editing, transforming and cropping

With **Use Legacy Undo Shortcuts** enabled in Edit › Keyboard Shortcuts, restart Imagine to change
the first two rows below. Ctrl+Z alternates between Undo and Redo. Ctrl+Alt+Z steps back and
Ctrl+Shift+Z steps forward. After one or more steps, Ctrl+Z switches between the starting state
and the state you reached.

| Key | Action |
|---|---|
| Ctrl+Z, Ctrl+Shift+Z | undo, redo |
| Ctrl+Alt+Z | toggle the last history state |
| Ctrl+X, Ctrl+C, Ctrl+Shift+C, Ctrl+V, Ctrl+Shift+V, Del | cut, copy, copy merged, paste, paste in place, clear |
| Ctrl+Insert, Shift+Insert | copy, paste |
| Arrows (move) | 1 px; with Shift: 10 px |
| Ctrl+arrows (tools that Ctrl turns into Move) | move the layer by 1 px; with Shift: 10 px |
| Right-click far from the box (Free Transform) | apply the transformation |
| Ctrl+T, Ctrl+Shift+T | free transform, repeat the last transform |
| Ctrl+Alt+T, Ctrl+Alt+Shift+T | transform a copy, repeat the last transform on a copy |
| Shift, Alt, Ctrl (free transform) | toggle proportions or 15° steps, from the center, skew on a side handle |
| Enter or double-click, Esc, arrows (free transform) | commit, cancel, move by 1 px (10 with Shift) |
| Insert, H (Puppet Warp) | place a pin under the pointer or at the mesh center, hide or show the pins |
| Page Up, Page Down, Home, End (Puppet Warp) | select the previous, next, first or last pin |
| Arrows (Puppet Warp) | move the last selected pin by 1 px (10 with Shift) in the direction shown on screen |
| Shift-click, Ctrl+A, Delete (Puppet Warp) | toggle a pin in the selection, select all pins, delete selected pins |
| Alt-click, Alt-drag (Puppet Warp) | remove a pin, rotate the nearest selected pin |
| Esc, Enter (Puppet Warp) | cancel the current drag or exit without applying, commit the warp |
| Page Up, Page Down (Perspective Warp) | cycle through the corners of all planes |
| Arrows (Perspective Warp) | move a corner or, in Layout mode, the selected edge or plane by 1 px (10 with Shift) |
| Shift-click, Esc (Perspective Warp) | straighten an edge in Warp mode, cancel the current drag or exit without applying |
| C; Enter or double-click, Esc (crop) | crop tool; commit, cancel |
| P (crop in progress) | switch between moving the photo and moving the box in Classic Mode |
| Arrows, Shift+arrows (crop) | move the photo or box by 1 or 10 pixels in the direction shown on screen |
| Page Down / Page Up, arrows (Perspective Crop) | select the box, a corner or an edge, then move it by 1 pixel or 10 with Shift |
| Tool letters, Ctrl + Z (Perspective Crop) | no effect once the quad is complete; Enter applies, Escape cancels |
| Escape (Frame tool) | while drawing, create the frame as it stands |
| O, Shift+O, X, H (crop box) | cycle overlays or orientations, swap width and height, show or hide the cropped area (H in default mode) |

## Type and paths

| Key | Action |
|---|---|
| Ctrl+Enter or Esc, Ctrl+. (typing) | commit, cancel |
| Ctrl (typing) | move or transform the box |
| Ctrl + drag the box's center (typing) | move the rotation center |
| Alt + drag down and to the right (Type or Type Mask) | specify the paragraph box dimensions before typing |
| Shift, Alt, Ctrl while dragging a frame handle (paragraph type) | keep the proportions, resize from the center, suspend snapping |
| Ctrl+Backspace, Ctrl+H, Ctrl+Alt+V (typing) | delete the next character (several in a row are undone in one step), hide or show the highlight, paste type attributes |
| Ctrl+Shift+H, Ctrl+Shift++, Ctrl+Alt+Shift++ (typing) | small caps, superscript, subscript |
| Esc (Count tool, button held) | cancel the marker being placed or moved |
| Assign in Keyboard Shortcuts › Type | toggle point/paragraph text |
| Arrows, Shift + arrows (Path Selection) | move selected components by 1 or 10 px |
| Shift + Up or Down (options bar field) | move by ten steps |
| Alt+Shift+, and Alt+Shift+. | rotate the view by 15° to the left, to the right |
| Shortcut of a command while a menu is open | close the menu and run the command |
| Enter, Esc (pen) | finish the path, give it up |
| Click an end of an open path (Pen) | continue that path |
| Esc, then Esc (Freeform Pen) | hide the anchor points of the path, then leave it |
| Delete (Curvature Pen) | delete the selected anchor point |
| Delete, then Delete (Direct Selection) | remove the selected points, then the rest of the subpath |
| Shift or Alt while drawing a custom shape in Path mode | add the shape to the path or subtract it |
| Alt + click a guide (Move) | turn it at the same position; with Ctrl, without keeping it selected |
| Alt + drag a handle (Pen) | move it on its own |
| Alt + click (Add Anchor Point) | select the whole subpath; drag to copy it |
| Ctrl + drag (other tools) | Move tool for a moment |

## Image and adjustments

| Key | Action |
|---|---|
| Ctrl+Alt+I, Ctrl+Alt+C | image size, canvas size |
| Ctrl+Alt+H | switch between the low and high frequency layers after a frequency separation |
| Ctrl+L, Ctrl+M, Ctrl+U, Ctrl+B, Ctrl+Alt+Shift+B | levels, curves, hue/saturation, color balance, black & white |
| Ctrl+I, Ctrl+Shift+U | invert, desaturate |
| Shift-drag, Page Up, Page Down, Esc (Lighting Effects) | move the spotlight target, select the previous or next light, cancel the current drag |
| Page Up, Page Down, Delete (Blur Gallery) | select the previous or next pin or path, delete the selected one while keeping at least one |
| Ctrl+Space, Alt+Space + click or drag (Filter Gallery) | zoom in, zoom out |
| Shift-click (Path Blur), Esc while dragging | add a point to the path, cancel the current drag |
| Alt + Cancel | reset the adjustment and keep the dialog open |

## Layers

| Key | Action |
|---|---|
| Click, Shift + click, Ctrl + click on a thumbnail (Layers panel) | target the layer or its mask, disable the mask, load as selection |
| Tab, Shift + Tab (layer name) | name the next layer, the previous one |
| Ctrl + Shift, Ctrl + Alt, Ctrl + Shift + Alt + click on a thumbnail (Layers panel) | add to the selection, subtract from it, intersect with it |
| Drag along the eyes (Layers panel) | show or hide several rows |
| Esc during a drag along the eyes (Layers and Channels panels) | restore the previous states |
| Tab, Shift+Tab (Opacity and Fill in the Layers panel) | commit and move to the other field |
| Ctrl + click, Shift + click on a row (Layers panel) | add a layer to the selection, select a range |
| `Alt+]` and `Alt+[` | select the layer above or below, skipping the contents of collapsed groups |
| `Alt+Shift+]` and `Alt+Shift+[` | add the layer above or below to the selection |
| `Alt+.` and `Alt+,` | select the top or bottom layer |
| Ctrl+G, Ctrl+Shift+G, Ctrl+E | group layers, ungroup, merge (layer down, group, or selected layers) |
| Ctrl+Alt+Shift+E, Ctrl+Alt+E | merge a copy of the visible layers; of the active layer into the one below, or of the selected layers into a new one |
| Alt + Merge (Layer menu) | the same, keeping the original layers |
| Ctrl+/ | lock layers |
| Ctrl+Shift+/ | open the Lock Layers dialog |
| Tab, arrows or wheel in Blend If | focus a half, move the pair one level (Shift for ten, Alt for that half alone) |
| Home, End, Page Up, Page Down in Blend If | move to the lower or upper limit, increase or decrease by ten levels |
| Esc while dragging in Blend If | cancel the drag and keep the dialog open |
| Alt+P in Levels and Exposure | turn the preview on or off |

## Documents and settings

| Key | Action |
|---|---|
| Ctrl+Alt+P, Ctrl+Alt+S, F12 | close the other documents, save a copy, revert to the saved file |
| Ctrl+D (question when a document closes) | don't save |
| Ctrl+K, Ctrl+Shift+K, Ctrl+Alt+Shift+K | preferences, color settings, keyboard shortcuts |
| Ctrl+Alt at launch (Windows and X11) | choose scratch disks |
| Ctrl+Alt+Shift at launch (Windows and X11) | ask to reset preferences, with confirmation |

## RAW Develop Filter

| Key | Action |
|---|---|
| Z, H | Zoom, Hand |
| Space + drag, middle mouse button | Pan |
| Ctrl + drag, Alt + wheel | Zoom to a rectangle, zoom around the pointer |
| Ctrl + 0, Ctrl + Alt + 0 | Fit in view, actual size |
| Ctrl + plus or minus | Zoom in or out |
| U, O | Shadow and highlight clipping |
| S, then click or drag | Place or move one of nine color samplers |
| Alt + click a sampler | Remove the sampler |
