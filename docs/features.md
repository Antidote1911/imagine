# Features

[Français](features.fr.md) · [Back to the README](../README.md)

The detailed list of what Imagine does, by theme. Menu commands that are not done yet are visible but greyed out in
the program; the known differences with Photoshop are listed in [todo.md](../todo.md) (in French).

## Interface and workspaces

- Preferences › Interface › **Show Menu Colors** turns off the colors set in Edit › Menus. Close, Save, Exit and Menus cannot be hidden.
- Full screen modes need an open document. Closing the last one returns to standard mode.
- Close All and Close Others offer **Apply to All** while several documents have unsaved changes. Exit asks about each one.
- From the Home screen, create a document, drop an image or reopen a recent file. Switch between grid and list
  views and sort by last opened, name or date created. Right-click a file to open its folder or remove it from
  the list without deleting it from disk.
- Home reads embedded thumbnails from Imagine, PSD and PSB files. If a PSD or PSB has no thumbnail, Home
  can show the merged image for files up to 2,048 pixels per side. The file and the decoded pixels must each
  fit within 64 MiB. To save files without thumbnails, set Image previews to Never in Preferences › File Handling.
  Choose Ask to decide each time you save. For PSD and PSB, you can choose separately whether to include
  the merged image. Cancel leaves the previous file intact. Batch jobs include previews when set to Ask.
- Home keeps small pictures of recent files on disk so that it opens faster. They are deleted when a file leaves the list.
- Use the house button in the options bar or Window › Home to return to Home without closing your documents.
  Press Esc to return to the editor. In Edit › Preferences, General controls whether Home appears automatically
  and Interface lets you hide recent files on Home.
- Help › About Imagine shows the version beside the animated butterfly. Its wings fold up around its body
  and pause fully open between pairs of wingbeats. The Overview tab lists the renderer
  and graphics card, followed by links to the official website and GitHub source code on one line.
  The other tabs contain system information, credits and licenses. Copy information puts the version and
  technical details on the clipboard for a bug report.
- **Crash recovery.** Modified documents are copied every 10 minutes (Preferences › File Handling) to a separate folder,
  `~/.local/state/Imagine/Recovery` on Linux, and reopen at the next launch. Your own files are never touched.
  After the first copy, only the parts that changed are written. Smart object contents opened on their own find their
  parent document again when both are recovered.
- When memory runs short, old history states move to a scratch disk and come back when you need them.
  A very large history saved in a file opens the same way. **Preferences › Performance** sets how much memory Imagine may use, in MB and as a share of the RAM, and shows the ideal range; **Scratch Disks** sets the folders and the largest file size. If the
  first disk is full, unavailable or not responding, the next one in the list is used. The size limit applies to each disk.
- **Crash reports.** To document a problem, enable diagnostics under Edit › Preferences › Performance.
  This is off by default. Reproduce the problem and open Help › Crash Reports. After an interruption,
  Imagine shows the report at the next interactive launch. You can also review the current session.
  The Timeline tab lists the latest actions first, with the tool, layer and target. The JSON report tab
  includes settings, memory usage and the call stack when available. Copy the JSON or save it to a file.
  Include the expected result when sharing a report.
  The local log keeps the last 100 diagnostic events and excludes images, document paths, layer names
  and typed text. Nothing is sent automatically. Exiting normally or turning off diagnostics clears the
  current log. You can review or delete any of the ten most recent reports.
- Interface laid out like Photoshop: options bar, toolbar (all 72 PhotoCraft tools, all working), complete
  menus in English, French or 37 partly translated languages (commands not done yet are greyed out), panels of the "Essentials" workspace with the column of
  panels collapsed to icons (an icon or tab dragged out becomes a regular panel; a panel dragged onto an icon column docks there; the double arrow at
  the top of a column collapses it to icons or expands it); PhotoCraft's look: its own title bar holding the menus, flat fields, drop shadow
  under the image
- Right-click the header strip of a panel column for its settings and **Interface Options…**.
- Workspaces: Core Tools (a toolbar of its own with sixteen slots, the other tools behind « … »), Essentials, Photography, Painting, Pixel Art, Graphic and Web, Motion; each keeps its changes until reset; new, delete and lock
- In **Window › Workspace › New Workspace**, choose what to save with the panels.
  **Keyboard Shortcuts** includes tool keys, **Menus** stores colours and hidden commands,
  and **Toolbar** remembers tool groups and extra tools. Unchecked settings stay unchanged
  when you switch to this workspace.
- **New Document** opens on Recent. The initial size is 1920 × 1080 pixels at 72 ppi. An image on the
  clipboard takes precedence. The six categories offer 44 presets. Choose a physical unit before changing
  resolution to keep the paper size. In pixels, width and height stay fixed.
- In **File › New**, the button next to the name saves a preset without creating a document. The **Saved** tab
  holds up to 256 presets. Select a row to restore its settings, press `F2` to rename it or `Delete` to remove it.
  Double-click a row to create the document. The image keeps the name you typed.
- **Recent** keeps the settings of the last 20 documents you created. Both recent and saved presets restore
  dimensions, units, resolution, color mode, bit depth, profile and background.
- Select **Artboards** to start with an artboard the size of the image and a blank layer. The artboard
  supplies the background color. Web and Mobile presets select this option automatically.
- Under **Advanced Options**, choose a **Pixel Aspect Ratio** from the View menu presets, including your
  custom ratios. Fit on Screen accounts for pixel aspect ratio correction. The dialog remembers the last
  artboard and pixel aspect choices. Selecting a saved or recent preset restores square pixels and clears
  the Artboards checkbox.
- Edit › Search (Ctrl+F) opens a panel on the right of the window: menu commands, tools, panels, brushes, shapes, gradients,
  patterns, styles, swatches and tool presets, accents and case ignored. Point at a result to see where it is.
  For an extra tool, the label points to the “…” button in the toolbar. The panel takes up at most half the window.
  Use the arrow keys to move through available results while keeping focus in the search field. With Qt 6.8 or later,
  Imagine also announces the result count and selected row to screen readers. Enter shows all results, or runs the first one
  if you turn on quick select in the panel's preferences.
- Edit › Menus lets you hide or colour commands. Ctrl-click a menu title to reveal hidden commands in that menu and its submenus until it closes.
  **Menu For: Panel Menus** does the same for panel menus, except the Layers panel menu.
  A whole submenu can be hidden or coloured too, and a hidden command keeps its shortcut.
- File › New from Clipboard opens the copied image as a new document.
- Print settings: position and size in inches, centimeters, millimeters, points or picas; scale from 0.01 to 1500 %.
- In Edit › Keyboard Shortcuts, search within the selected category. The dialog remembers the last category even if you cancel.
  **Panel Menus** lets you assign keys to the commands in the panel menus.
- Large document tabs are on by default. The title shows **[scaled]** when pixel aspect ratio
  correction stretches the document view.
- When the tabs do not fit, a button at the end of the bar lists the documents.
- When space runs out, background tabs shorten their title.
- Tool groups open on hover. To turn this off: Preferences › Tools › "Show Tool Groups on Hover in the Toolbar".
- Use the toolbar arrow to choose one or two columns; the colour swatches are larger in two. Short windows temporarily show extra columns so the bottom buttons stay within reach.
- In two columns, Quick Mask and Screen Mode each have their own row.
- Edit › Toolbar: reorder tool groups, move tools to Extra Tools (the « … » button); the Show row shows or hides the « … » button, the colours, Quick Mask and Screen Mode at once
- Menus taller than the screen scroll (arrows at the top and bottom) instead of running off the bottom
- Status bar: editable zoom field and the document information menu (sizes, dimensions, current tool, layer count…)
- 32-bit Exposure, in that menu: a slider brightens or darkens the preview of a 32-bit document without changing the image. Double-click it to return to zero
- Right-click menus: Layers panel (layer, group, several layers, thumbnail, mask, vector mask, effects), canvas (per tool), document tab
- Without a selection, a right-click with a marquee, a lasso, Quick Selection or Patch opens the menu of the active pixel layer.
- Tool options are kept from one launch to the next: active tool, colours, brushes (tip and dynamics included)
- Each kind of target keeps its own foreground and background colors, as in PhotoCraft: the image; masks and any single channel (alpha, spot, ink); all the inks of a Multichannel document; Quick Mask. They come back with the target. `D` gives white and black on a mask or a channel, black and white on the image or on all inks. The Quick Mask and all-inks colors are not kept between sessions.
- In a Multichannel document, the composite targets every ink: painting, retouching, fills and eight filters (Box, Gaussian, Motion, Radial, Shape and Surface Blur, Displace, Pinch) work on each of them in one step. Adjustments, transforms and the other filters need a single channel. Pasting adds a layer; with a single ink targeted, the paste goes into that ink.
  These eight filters calculate previews in the background and display all updated inks together.
- With Close All, Close Others and Exit, Cancel in Save As brings the document's question back instead of stopping the whole close.
- An action that applies a style keeps its name and takes it from the Styles panel when it plays. The step fails if the style is gone. In an `.atn` file it is written as Photoshop's own event, except for a style added to the existing effects.
- A resized artboard keeps the name of its preset size, in PSD and `.imagine` files too.
- In Quick Mask mode, the first readout of the Info panel gives the value of the mask on a single K line.
- Actions record **Select and Mask** settings, including the output and **Sample All Layers**.
  Imagine saves these settings in Photoshop’s `.atn` format. If you explicitly target a layer mask or use the workspace’s
  retouching tools, Imagine flags the step on export and saves it in its own format to preserve your edits.
  Playback runs without reopening the workspace.
- When a layer has multiple masks, an action that loads a selection from a thumbnail stores the mask’s position
  in an Imagine-specific step. Playback stops if that position no longer exists.
- If a working profile is on a share that does not respond, a conversion waits for the file instead of using another profile.
- Tool Presets panel and picker: a tool with its options (and optionally its colour) under a name.
  A new library starts with 21 presets, including Square Selection, Crop Keeping Pixels and Radial Gradient.
  Each preset changes only the options it stores. For example, Fill All Matching Pixels turns off Contiguous
  and keeps your current tolerance. Updates preserve your saved list, even if you removed every preset.
  The Brush tool remembers your last confirmed Include Color choice for the rest of the session.
- The tool preset picker has an options button with the panel's menu.
- In the panel menu, **Save Tool Presets…** writes the entire library to a PhotoCraft file (`.pcpresets`),
  including presets hidden by the filter. **Load Tool Presets…** appends a set; each preset keeps its name even if it is already in the list.
  **Replace Tool Presets…** offers to save your current list first. To restore the 21 starting presets,
  choose **Reset Tool Presets…**, then **Append** to keep your own presets or **OK** to replace them.
  The menu also lists the last 100 sets you saved. The library holds up to 1,000 presets and each file
  can be up to 16 MiB.
- **Print Size Presets** includes 4 × 6, 5 × 7 and 8 × 10 inches, A3 and A4. The Rectangular Marquee keeps
  the pixel dimensions calculated at 300 ppi. For example, at 150 ppi the 4 × 6 selection measures 8 × 12
  inches. The 4 × 6 crop keeps its physical size at the image resolution. In **Fixed Size** mode, the rectangular marquee stays whole inside the image. Right-click
  the width or height to choose pixels, inches, centimeters, millimeters, points, picas or a percentage of
  the corresponding image dimension.
- **Type Size Presets** offers 9, 12, 24 and 48 points for Inter Regular, Medium and SemiBold and for
  JetBrains Mono Regular. The system substitutes a font if the requested one is missing.
- Choose **Convert to Brush Preset** in the Tool Presets panel menu to add the selected preset to the Brushes
  panel with a stroke preview. The brush keeps any included foreground color. The original stays in the list.
  **Convert All to Brush Presets…** creates a group and offers to remove only the converted tool presets.
  Conversion supports Brush, Pencil, Eraser, Mixer Brush, Clone Stamp, History Brush, Blur and Dodge.
  The 21 starting presets use other tools. To try conversion, create a tool preset with the Brush tool.
- Modifier Keys panel: latch Shift, Ctrl and Alt for touch and pen input on the image
- Recent files, preferences (tooltips, wheel zoom, animated zoom, flick panning, zoom resizes windows, zoom clicked point to center, recent file list length, history states, GPU), editable
  keyboard shortcuts and menus, saved as named sets (Edit > Keyboard Shortcuts…, Edit > Menus…); rich tool tooltips and
  quiet mode (Preferences > Notifications)
- Preferences › General › Image Interpolation: the starting method for Free Transform, Image Rotation, Crop
  and Perspective Crop. Image Size always opens on Automatic.
- **Preferences › General › HUD Color Picker**: choose a hue strip or a hue wheel, in several sizes.
- An opaque GIF with a single frame opens on the Background; others open on a layer.
- In Edit › Keyboard Shortcuts, select a menu command and click **Add Shortcut**. You can add up to
  eight alternatives to its primary shortcut. Click a combination to edit or remove it.
  **Use Default** restores all shortcuts for that command. F2, F3 and F4 also cut, copy and paste.
  Imagine flags shortcuts reserved by your operating system when you enter or import them.
- In the **Tools** category, add more letters from A to Z. Shift + letter cycles through the tools
  sharing that letter. You can also set several keys to hold down for the Object Selection preview.
- Turn on **Use Legacy Undo Shortcuts** in Edit › Keyboard Shortcuts to make Ctrl+Z alternate
  between undoing and redoing the last change. Imagine saves this option immediately, even if you
  cancel the dialog. Restart Imagine for it to take effect. You can step through the history with
  Ctrl+Alt+Z and Ctrl+Shift+Z, then press Ctrl+Z to return to the state where you started.
- **Undo Edit** and **Redo Edit** apply to the current shortcut set. An import or a reassignment
  counts as a single edit. **Reset All…** restores the original shortcuts after confirmation.
  Click **OK** to apply your changes.
- In Edit › Keyboard Shortcuts, click **Import…** to read a Photoshop set (`.kys` or
  `Keyboard Shortcuts.psp`). You can also open the file or drop it into Imagine. Review assigned
  and removed keys and any skipped rows, then click **Import** and **OK** to apply the changes.
  Commands missing from the file keep their keys unless another command takes them.
- In the **Matches** tab of the import preview, uncheck rows to leave them out. Select a row to
  change its target under **Map to**. For an unknown or ambiguous name, pick a suggestion or
  search for a command. The **Changes** tab updates after each choice. Imagine never applies
  suggestions automatically.
- On Windows and macOS, Imagine offers to import the active set from the newest installed version
  of Photoshop at startup. It asks once, only when shortcuts would change and you have no custom
  bindings. Click **Import** or **Don’t Import**. Closing the window without answering postpones
  the question until the next launch.
- **Export as .kys…** saves the shortcuts shown in the dialog, including defaults and pending edits.
  Photoshop sets store only the first letter of each tool. Imagine reports skipped keys and keeps all
  letters in its own named sets. Cancel the dialog after exporting to keep your current shortcuts.
- History (50 states by default); History panel snapshots (the document as opened, New Snapshot from the full document,
  merged layers or the current layer, rename, delete) and History Options
- In **History Options**, enable **Allow Non-Linear History** to try several edits from the same
  state. When you step back and make a new edit, it goes at the end of the list and keeps your
  previous edits available. Right-click a state and choose **Delete** to remove just that state.
  The first state is protected.
- To compare layers without adding a step for each click on the eye icon, turn off **Make Layer
  Visibility Changes Undoable**. Undo and Redo then preserve your choice. Undoing a layer comp or
  snapshot still restores any visibility changes it made.
- Each snapshot in the History panel has a thumbnail of the saved image. The left column still
  selects the History Brush source. Click the thumbnail or name to restore the snapshot.
- After **Clear History** in the History panel, **Undo** restores the list of states and the History
  Brush source without changing the image. A new history step or a purge permanently discards those states.
- History saved with the document (`.imagine`), optional, from the History panel menu: states, snapshots and the source come back when
  you reopen it. What you deleted (layers, cropped areas, old text) then stays in the file: purge the history from the file before
  giving it away. Other formats never contain it.
- Branches: with this option, editing after going back keeps the earlier continuation, listed under the states in the panel.
- In the History panel, New Document opens an independent copy at the state you choose. You can also
  right-click a snapshot to copy it. The original document keeps its full history.
- Edit › Purge (Undo, Clipboard, Histories, All)
  Purge is not recorded in an action.
- File › Close All, Close Others and Exit go from the last document opened to the oldest. From a tab's menu, they start at
  the active tab, then go left, then right.
- Every field in px, %, ° can also be scrubbed: drag on its name, or on the value with the button held (Shift: ten times
  faster, Alt: ten times finer); ranges and starting values are those of PhotoCraft.
  In the options bar, only the name, icon and unit scrub; dragging on the value selects text.
- Tool letters can be changed and are shared within a group; toolbars are saved and loaded (`.tbr`).
  A Customize Toolbar checkbox turns off the letters of hidden extra tools.
- **Preferences › File Handling › Ignore Rotation Metadata** opens JPEG, PNG and still WebP files without turning them
  upright. Placed images and Smart Objects are still turned upright.
- Preferences: Reset All Warning Dialogs (General), Reset Preferences On Quit (General), transparency checkerboard colours and size, colour around the image for each screen mode, documents opened
  as tabs or as floating windows; Guides, Grid & Slices › Path (Path Options and width, shared with the path tools' gear)
  and Controls (Control Color); Search Preferences field (pages filtered, suggested settings, Prev and Next with Alt+P
  and Alt+N); Edit › Customize Save Dialog File Formats (the formats Save As and Save a Copy offer, in their order)
- Each workspace remembers whether its options bar is shown.
- Preferences › Interface › Border: a drop shadow, a one-pixel black line or nothing around the image.
- The **Preferences** search can show every setting it finds and outlines the one you choose.
- The **Preset Manager** also organizes tool presets and contours, and imports Photoshop `.shc` files.
  A contour that mixes corner points and smooth points keeps both, in PSD files too.
- To reset preferences, close other instances of Imagine and hold **Ctrl+Alt+Shift** at launch on
  Windows or X11. On all platforms, including Wayland, you can also run `imagine --reset-preferences`.
  Imagine asks for confirmation and keeps recent files, presets and saved shortcut sets.
- Hold Ctrl+Alt at launch (X11 and Windows) to choose the scratch disks before Imagine opens.
- **Preferences › Scratch Disks** shows the computer's drives and their free space. Tick the ones to use and order them
  with the arrows. Choose **Add disk…** to select a folder.
  Imagine sets aside 5% of each drive’s capacity, with a minimum of 1 GiB. When a drive reaches
  that limit, Imagine tries the next one or keeps the history states in memory.

## Documents, view and navigation

- Double-click the Rotate View tool to return the view to 0°.
- Zoom tool: Photoshop's zoom stops on click, Scrubby Zoom (drag left or right), zoom marquee (with Scrubby Zoom off, or
  with Shift), continuous zoom while the button is held, Zoom All Windows, Resize Windows to Fit (floating documents),
  Fill Screen; Hand: Scroll All Windows (or Shift); double-click the Zoom tool: 100%, the Hand: Fit on Screen
- Zoom goes up to 12,800%. The smallest zoom leaves the image's short side two screen pixels, between 0.1% and 50%.
- **Zoom In** is dimmed at the maximum zoom.
- **Escape** keeps the selection with the Brush, the Pencil, the Move tool and the marquee tools. To remove it, press Ctrl+D. **Image ›
  Image Rotation** removes the selection; **Select › Reselect** brings it back. **Layer Via Cut** takes one layer at a time.
- View › Screen Mode: standard, full screen with menu bar, full screen (`F`, `Shift+F`). In full screen, or once `Tab` has
  hidden the panels, move the pointer to the edge to reveal them
- The Screen Mode button in the toolbar opens a flyout with the three modes.
- View › Actual Size, Print Size, Fit Layer(s) on Screen; Show › Pixel Grid, Selection Edges, Layer Edges
- In **Preferences › Units & Rulers**, **Point/Pica Size** counts 72 or 72.27 points per inch in rulers and sizes.
- Under **Preferences › Units & Rulers**, set print and screen resolutions from 1 to 10,000 ppi.
  Paper presets retain their physical dimensions. Pixel grids use the print resolution. Screen presets
  and the clipboard keep their pixel dimensions at the screen resolution.
- Double-click a ruler to open **Preferences › Units & Rulers**.
- **Fit on Screen** also enlarges small images, and accounts for view rotation and non-square pixels. **Fill Screen** keeps all four
  corners of the view covered. You can also fit selected layers or the active artboard.
  In an unrotated, unflipped view, the scroll bars track the corrected width. Part of the
  image stays visible even when you scroll past its edges.
- Under **Preferences › Enhanced Controls**, pinch to zoom is on by default. Enable **Rotate View
  with Trackpad** for two-finger rotation. Available gestures depend on the driver. Pinching keeps
  the point under your fingers in place.
- Hold **R** to rotate the view and return to the previous tool. Under **Preferences › Tools**, adjust
  the hold time or turn off spring-loaded shortcuts. Clicking the image while holding a key makes
  the switch temporary even before the delay expires.
- **Print Size** divides the whole-number part of your screen resolution setting by the image resolution.
  **Actual Size** uses the physical screen dimensions reported by the system and falls back to the screen
  resolution setting when measurements are unavailable. Both commands change only the zoom.
- Contextual Task Bar (Window › Contextual Task Bar), floating under what it acts on: the selection (Modify selection, Invert, Create mask, Fill, New adjustment layer, Deselect), the targeted layer mask (Subtract from or Add to mask, Density and Feather, Disable mask, Mask view), Free Transform (rotate 90°, flip, Cancel, Done), the Crop tool (presets, Straighten, Cancel, Done), a frame (Import or Replace Image, fitting, stroke colour, width and alignment), a shape layer (Fill, Stroke, stroke width and type, Corner radius of a rectangle, triangle or polygon, Duplicate layer, More properties), the image layer (Select Subject, Free Transform, Add image, More Properties) and the text being typed; drag it by its grip, pin or reset its position
- Swatches: swatches in collapsible groups, .aco, .act and .ase import and export (and .gpl and .acb import), new swatch, new group, rename, delete, reset.
  Double-click a swatch or group or press F2 to edit its name. Press Enter to
  confirm or Escape to cancel.
  Drag a swatch between colors or onto a group title to append it. Drag a title to
  move the entire group. Escape cancels a drag. Clear the search before reordering.
  Search by swatch name, group or RGB code such as `#1A73E8`. Press Escape in the
  field to restore collapsed groups. You can delete individual search results.
  Clear the search field to delete a whole group.
- Panel menu (≡ button of each panel group): tab group, the panel's own rows, float, dock, move to another group, close, move the group up or down
- Window › Arrange: tile documents (2-up to 6-up, tile all), cascade or float them; documents already split keep their panes; Fit on Screen and Fill Screen size a floating window to the document area; drag a tab to another pane, or off the tab bars to float it (Esc cancels); drop a floating window by its title on a tab bar to dock it; drop a tab or a window on a floating window's title bar to join it as a tab; Cascade and Tile lay floating windows out without docking them; the views of one document are numbered ":1", ":2"; Consolidate All to Here in the tab menu keeps the front tab
- Window › Arrange: Match Zoom, Location, Rotation and All across open documents
- Window › Arrange › New Window: a second view of the same document, in a tab beside the first (own zoom, scroll and rotation)
- As you pan across a large photo, each view caches up to 128 MiB of recently
  displayed pixels. The visible area stays available even if it exceeds this limit.
  Imagine redraws discarded tiles when you return to them.
- In **Window › Navigator**, click or drag in the thumbnail to pan the view. Use the field or slider to set
  the zoom level. Hold **Ctrl** and drag a rectangle to fit the selected area in the window on release.
  **Esc** cancels the rectangle. **Ctrl-click** zooms in one step and centers the view on that point.
  To change the frame color, choose **Panel Options…** from the panel menu or right-click the thumbnail.
  Imagine remembers your choice of seven preset colors or a **Custom…** color.
  During **Free Transform**, the thumbnail follows the pixels as you move or warp them
  and shows the layers covering them. The handles and grid stay on the canvas.
- View › Flip Horizontal: mirrors the view of a document without changing its pixels
- **Pixel Aspect Ratio** applies to all views of the document. You can undo and
  redo changes. Imagine, PSD and PSB files retain the ratio. Imagine files also
  keep the custom preset name. Turn off **View › Pixel Aspect Ratio Correction**
  to display square pixels without changing the saved ratio or resampling the image.
- View › Pixel Aspect Ratio lists built-in and custom presets in the same order as the Delete dialog. Deleting a preset keeps the current aspect ratio correction in the document view.
- A custom pixel aspect ratio can be saved without a name.
- Saving a pixel aspect ratio whose factor is already listed renames that entry. Two ratios can share a name.
- View › Show Active Layer Only: the canvas draws only the active layer, the groups that hold it and its clipping base, and follows the active layer; so does the Navigator. The document, its history and the Layers panel do not change
- View › Compare with Original has three views, chosen in the options bar: Split Left/Right, Split Top/Bottom, Original Only. Split Left/Right: the image as it was opened left of a line you can drag, the current image on the right. It follows rotations, crops and size changes. The options bar shows only Zoom, Hand and **Close Comparison**; **Esc**, **Enter**, another tool or an edit ends it. Not available with artboards.
- The fill and stroke menus of shapes and frames also show the Swatches panel’s colors: click one to use it
- View › Pattern Preview (not available with artboards; the document tiled around itself, moves wrap at the canvas edges, PhotoCraft's rule; View › Show › Pattern Preview Tile Bounds outlines the document itself in blue) and Pixel Art Preview (crisp pixels at every zoom)
- View › Show: layer and selection edges, target path, grid, guides and slices are set for each document. A new document takes the last grid and guides you chose, even after a restart
- Each family of blend modes has its own glyph, in the lists and before the name of layers whose mode is not Normal
- While a crop is pending (outside Classic Mode), the Layers panel shows a Crop Preview in place of the layers, and the tab carries that name
- Holding Shift over the image with a marquee tool shows **Add to selection** in the options bar
- With **Extras** off, **View › Show** marks hidden items with a dash. Pattern Preview Tile Bounds keeps its checkmark
  even during Pattern Preview.
- View › Proof Setup and Proof Colors (`Ctrl+Y`): working CMYK or a custom profile, CMYK plates, Legacy Macintosh RGB (with that monitor's primaries in 8 bits), colour blindness (protanopia, deuteranopia), per window (PhotoCraft's rules)
- With Proof Colors on, the tab title names the proof, for example “RGB/8/Cyan”.
- A single ink plate is shown in neutral gray.
- GPU display (OpenGL), merged image computed in tiles on several cores and at several scales: smooth zoom
  and scrolling on large images
- Large brushes: painting, cloning, retouching and the Healing Brush blend are computed on several cores, in 8, 16 and
  32 bits. Layer effects are not computed again when painting leaves the shape of the layer unchanged.
  In 16 and 32 bits, Blur and the Mixer Brush keep up with the pointer up to 1000 px.
- Translucent pixels are mixed with the checkerboard in linear light. In Preferences, the image shows the chosen checkerboard at once; Cancel restores the old one.
- Each document pane has its own status bar.
- **Zoom All Windows** multiplies the zoom of every view by the same factor.
- **Automatically Update Open Documents** (Preferences) reads a file again when another application changes it; a modified document asks
  first.
- A preference brings back the older, single-column **New Document** dialog.
- Window › Arrange › Match Rotation turns each image about its center.

## Color modes, bit depth and profiles

- Image › Mode: Bitmap, Grayscale, Duotone, Indexed Color, RGB, CMYK, Lab and Multichannel; 8, 16 and 32 bits per channel;
  Color Table; the exact values are kept in the document, not just an RGB copy, layer masks and alpha channels included.
  When the new mode cannot keep some adjustment layers, Imagine asks whether to discard them or flatten the image; an action records the choice.
  Bitmap, Duotone and Indexed Color are grayed out in 16-bit Grayscale: switch to 8 bits first
- Merging, adjustments, transforms, fills, gradients, brush, eraser, retouching tools, filters, type, shapes, smart
  objects and WebAssembly plug-ins are computed in the mode and depth of the document; only Filter Factory filters still
  go through 8 bits: see [todo.md](../todo.md)
- As in PhotoCraft, commands that make no sense in a mode or depth are greyed out
- ICC profiles: Edit › Color Settings (`Ctrl+Shift+K`), Assign Profile, Convert to Profile; questions about missing or
  mismatched profiles when opening, and when pasting between two different profiles (convert or keep the values); image shown through the profile of the document and of the screen
- Edit › Color Settings › Blend Text Colors Using Gamma: smooths text edges with a gamma (1.45, on by default)
- View › Gamut Warning (`Ctrl+Shift+Y`) and 32-bit Preview Options; File › Automate › Conditional Mode Change
- In Bitmap mode, Fill and Fill Path stay black and white; opacity is a 50% threshold.

## Rulers, guides, measuring and information

- A channel duplicated inside its document becomes the active channel.
- Create Rectangle (and the other shapes): right-click Width or Height to choose the unit.
- The grid and guides stay visible during a transform or a warp.
- Generate › Image Assets reports a JPEG quality outside 1 to 10 and a scale of 0% in a layer name.
- Renaming a pattern also renames it in the open document that uses it.
- Ruler: drag its line or the protractor's vertex to move all of it, or use the arrow keys (Shift: 10 pixels). Delete clears it. It stays visible
  under other tools; **Extras** hides it.
- View › Extras also hides the color sampler marks; their values stay in the Info panel.
- With the Move tool, Ctrl-click or Shift-click to add a guide to the selection or remove it.
  Edit or clear the selected guides together. Ctrl-drag moves a guide.
- Rulers (`Ctrl+R`), guides (drag from the rulers, New Guide, New Guide Layout, New Guides From Shape, lock, clear, edit selected), grid (`Ctrl+'`), Extras (`Ctrl+H`) and snapping (`Ctrl+Shift+;`) to guides, grid, layers, slices, document bounds and the current selection (edges and center); a selection or shape being drawn follows only guides, the grid and slices
- Image Rotation › Arbitrary… suggests the angle measured with the Ruler. Guides saved by Photoshop in a JPEG or TIFF are kept on
  opening. New Guides From Shape follows the edges of the shape.
- New Guide Layout: presets (5 columns and 3 rows, 8 columns, 12 columns); the last accepted layout comes back when the dialog opens
- Preferences › Interface: canvas color and border for each screen mode and for documents with artboards
- Transform Again also repeats a rotation or flip from the Transform menu.
  It is unavailable when the last transform is a perspective or a distortion and the target contains editable text.
- Save for Web: the HTML page has spacer images only when the table needs them
- The NTSC Colors filter is read and written as a smart filter in PSD files
- **View › Show › Smart Guides** highlights matching edges and centres as you draw shapes,
  rectangular or elliptical selections, or move a layer, selected pixels or a selection outline.
  With the Path Selection tool, guides follow entire path components. With Direct Selection,
  they follow the selected anchor points.
  Shape layers also provide guides and snap targets; a shape with a stroke aligns by its path. Selected pixels do not align
  to other layers. With several layers selected, distances start from their common frame.
- With the **Move** tool, drag a layer near two others to match their spacing or centre it
  between them. Every equal gap of the row appears in the ruler unit. Turn on **Smart Guides**, **Snap**
  and **Snap To › Layers**. Hold **Ctrl** while dragging to suspend snapping.
  At 100% zoom, Smart Guides also show exactly matching gaps when you move a single layer
  with snapping off.
- With snapping on, a dragged layer also lines up with its start position. Visible slices, layer-based ones included,
  attract the Move tool, the Rectangular Marquee, the Rectangle and the Crop.
  The canvas edges and center attract with **Snap To › Document Bounds**.
- With **Smart Guides** on and the **Move** tool selected, hold **Ctrl** without clicking.
  Hover over the background to see the active layer’s margins, or over another layer
  to measure the gaps between them.
- Placing, moving or deleting a color sampler can be undone like any other step.
- With the **Hand** tool, hold `H` and the mouse button to see the whole image. Move the frame, then release to return to your
  zoom level at that spot.
- With the **Move** tool and Show Transform Controls on, at 100%, click a corner to open Free Transform. Drag the other handles.
- Info panel (F8): color under the pointer (in Indexed Color, also its color table entry), position, selection size, document size; Color Sampler tool (up to
  10 points, saved with the document); each readout and each point has its own mode (actual, grayscale, RGB, Web,
  HSB, CMYK, Lab, total ink, opacity)
- The **Eyedropper** and **Color Sampler** share one sample size. The **Magic Wand** remembers a separate
  size. Samplers follow a perspective crop. Undoing the crop restores points outside the frame along
  with their readout modes.
- In the Info panel, the button under a color sampler's number sets its mode, including HSL, and its scale: 8, 16 or 32 bits.
- Open **Panel Options** in the **Info** panel menu to choose both color readouts, their depth (8, 16 or 32 bits)
  and the status rows. For example, show dimensions, profile and layer count together. The status bar keeps its
  own setting. The ruler icon next to X and Y changes the units in the panel and on the document rulers.
- **Show Tool Hints** follows the gesture, pointer and modifier keys for the Brush, Gradient, Eyedropper,
  Polygonal Lasso, Magnetic Lasso, Horizontal Type, Rotate View and Zoom tools. With the Eyedropper,
  Ctrl-drag a color sampler to move it. In the foreground or background Color Picker, click the photo to
  sample a color. Click OK to apply it or Cancel to keep the original color.
- In Indexed Color, Bitmap and Multichannel, **Delete Cropped Pixels** stays checked and dimmed.
- With **Crop** active, **W** and **H** in the Info panel show the crop box dimensions on the photo in ruler
  units. They update as you drag and measure the sides of the box even when you rotate it. The output size
  you choose takes effect when you apply the crop.
- In painting tools that use Alt for the eyedropper, Shift + Alt + click adds a sampler or removes the one under
  the pointer. In the Color Sampler tool, Shift constrains the drag to one axis even when the pointer leaves
  the image. Halfway between two color levels, 8-bit and 16-bit averages round to the even level. In 32-bit
  images, the average preserves fractional levels and highlights.
- In **Window › Histogram**, hover over a level or drag across a range to see its statistics.
  Right-click the graph to choose a view. **Compact View** shows the entire image. In a multilayer
  document, **Expanded View** and **All Channels View** also offer **Selected Layer**.
  When an adjustment layer is active, choose **Adjustment Composite** to see the result up to and
  including that adjustment, without the layers above it. The panel restores your choice when it
  becomes available again. With a selection, only pixels with at least 50% coverage count.
  During an adjustment preview, the outline of the original histogram lets you compare the two states.
  Numbered markers correspond to the color samplers in the Info panel.
- The sampled histogram range clears when you change the source.
- For images larger than 16,777,216 pixels, **Histogram** can sample the image. **Pixels** then shows
  how many points it examined. An active selection, layer style, filter or vector mask that requires
  a full render keeps the count exact. Click the warning triangle, double-click the graph or choose
  **Uncached Refresh** to count every pixel until the next edit. In **Preferences › Performance**,
  set **Cache Levels** from 1 to 8 (default 4) and the **Cache Tile Size** (used from the next launch); three optimize buttons set both. Choose 1 to always count every pixel.
- Ruler: measure line and protractor (Alt), saved with the document, values in the options bar and the Info panel (angle, lengths; in pixels or in the measurement scale's units), Straighten Layer (Alt: no crop)
- Image › Analysis (rules from PhotoCraft): Set Measurement Scale, Select Data Points, Record Measurements (selection: area,
  perimeter, circularity, gray values per 4-connected feature; ruler: length and angle; count), Measurement Log panel,
  Place Scale Marker
- Open **Image › Analysis › Set Measurement Scale › Custom…** and draw a line on the image.
  Pixel Length updates as you drag. Move either endpoint to refine your measurement or hold Shift to
  constrain the angle to multiples of 45°. Escape cancels the current drag. Enter the actual length and
  units, then choose **OK**. The document’s own ruler line stays intact.
- In **Image › Analysis**, save a scale or data point selection under a name. To reuse it in another
  document, choose its name directly under **Set Measurement Scale** or **Select Data Points**.
  Choose **Custom…** to edit or delete a preset. **Default** restores a 1:1 pixel scale or selects every data point.
  **Cancel** leaves the document unchanged and keeps any presets you saved.
- Select **Keep log between sessions** in the Measurement Log to restore measurements
  and document names the next time you open Imagine. By default, the log lasts for
  one session. Clearing the box deletes the local copy and keeps the current rows
  on screen until you quit Imagine.
- In the Measurement Log, select the rows to export or leave them all unselected to export the entire log.
  Choose tab-delimited text (`.txt`, `.tsv`) or CSV (`.csv`). Both formats include the columns used by the exported rows.
- In the Measurement Log, the trash button asks for confirmation. Right-click a row to **Export…** or **Delete** that row alone. The Histogram column shows a check mark.
- In the Measurement Log, the rows you just recorded are already selected.
- In the Measurement Log, white reads as 255 in 8-bit documents, 32,768 in 16-bit documents and 1 in 32-bit
  documents. Measurements in 32-bit documents keep values above 1.
- In the Measurement Log, the median stays empty in 32-bit RGB and Grayscale.
- Use the Count tool (`I`) to place numbered markers in groups, where you release the button. Markers snap to
  pixel centers. Press Escape to cancel placing or moving one. Drag a marker
  to move it or Alt-click to remove it. Adding one turns on View › Show › Count and keeps hidden groups hidden.
  Imagine saves the groups with the document and records changes in History.
- Count markers keep their coordinates when the image is cropped, resized or rotated.
- Note tool (`I`) and Notes panel: notes with an author and a colour, kept in the document; File › Import › Notes brings
  in the notes of a PSD or Imagine document. The options bar button stays pressed while the panel is visible.
  **Esc** keeps the text you typed and leaves the field.
- Rulers in seven units (pixels, inches, centimetres, millimetres, points, picas, percent)
- Dragging the **Eyedropper** onto another document window picks its color.
- With the **Eyedropper**, holding Alt when you press sends the color to the background for the whole drag.
- The left ruler spaces its labels so that every number is written in full.

## Layers and groups

- Tabbed documents, layers with opacity, visibility and all 27 Photoshop blend modes; each layer has its own position and
  keeps what falls outside the document (Move tool)
- Locked "Background" layer as in Photoshop (opaque, always at the bottom; becomes a layer with a click on its
  lock or a double-click)
- Layer groups (pass through or isolated, with a mask), opened or closed in the Layers panel; layer locks; several selected layers dragged together in the Layers panel (Alt: their copies), or onto another document's view or tab to copy them there
  (transparent pixels, image pixels, position, all); several layers selected at once (Ctrl + click,
  Shift + click) to group, merge, delete or move them
- PSD and PSB files are read and written in bands. A document 20,000 or 30,000 pixels wide opens if its pixels fit in three
  quarters of the free memory. When you save one that would need more to reopen, Imagine tells you.
- Imagine, TIFF, PNG and JPEG files are also written in bands, and common large TIFF, PNG and JPEG files are read the same way. If
  writing fails, the previous file is left untouched.
- Imagine files and layered PSD and PSB files remember the selected layers and the active layer.
  Deselect all layers before saving to reopen the document with no layer targeted.
- New Layer dialog (clipping mask, color, mode, opacity, fill with neutral color); layer colors (right-click the eye)
- In the Layers panel, hovering a blend mode shows it on the image before you choose it. Right-click a layer's eye to hide it, or to
  hide all the others; Alt-click the eye also hides the others.
- `Ctrl+/` locks the selected layers entirely, or removes their locks; Layer › Lock Layers… opens the dialog.
- A new style goes after the groups in the Styles panel.
- Rasterize, Convert to Layers and Convert to Embedded act on every selected Smart Object. Replace Contents renames a layer that was
  named after the old file.
- Layer › Hide Layers, Link Layers (linked layers move together), Select Linked Layers
- Layer › Link by Property…: layers share what you check (pixels, transform, opacity and fill, blend mode, adjustments, smart filters, filter mask,
  style, masks). What changes on one changes on the others, in a single history step; the others already show it
  during the stroke, transform or adjustment. Each layer keeps its place.
  A filter set at a place in the image (Liquify, Puppet Warp, mockup…) and the filter mask keep their place on each object; such a filter needs
  the same scale and rotation. When the link is created,
  the active layer gives its values to the others. A locked layer keeps what its lock protects, and the status bar says so. A sign in the
  Layers panel shows the link, its tooltip the properties; the same dialog changes them or unlinks. Layers copied together keep a link of
  their own. The `.imagine` file then needs a version of Imagine that knows these links; a PSD or TIFF keeps each layer's content, without
  the link, with a warning.
- Right-click a thumbnail or the empty area of the Layers panel to change thumbnail size or switch to icons.
  Previews can show the document, the layer’s artboard or just the layer’s pixels.
  Masks remain clickable at all four sizes.
- In the Layers panel menu, **Panel Options…** controls thumbnail size and framing, drag previews,
  the “copy” suffix on duplicates and whether new effects expand. Turn on mask badges to distinguish
  layer masks (a circle) from vector masks (a diagonal line). Even with default fill masks turned off,
  an active selection still creates a mask on a new fill layer. Adjustment layers keep their masks.
- In the Layers panel, choose **Artboard** to show the artboards containing the selected layers. If nothing
  is selected or any selected layer is outside an artboard, all layers remain visible. **Group** lists
  folders and their contents. Both filters keep folders expanded or collapsed as you left them.
- Filter by name, kind, effect, mode, attribute, colour or Smart Object to find layers even in collapsed
  folders. Indentation shows the original depth. **Attribute** offers nine criteria and their opposites,
  including Advanced Blending (excluded channels, Blend If and other blending options).
- Under **Smart Object**, the Library button finds objects linked to library assets in PSD and PSB files.
  Imagine displays the saved rendering without connecting to the library. Saving as PSD or PSB preserves
  the link as long as the rendered pixels are unchanged and stay in place.
- Select › Find Layers, Isolate Layers.
  The Selected filter keeps the layers selected when you turned it on, even if the selection changes, and also
  lists the layers made while it is on. A selected group is listed with everything inside it. Each
  document keeps its own list. Switch the filter off and on to capture the current selection.
- Drag a layer by its name or thumbnail, even if it is not already selected. Release over the centre of the group
  row when an outline appears to put the layer inside. The group can be empty or collapsed.
  To move several layers, select them with Ctrl or Shift and drag any one of them. They keep their order and
  a single Undo puts them all back. Hold Alt to copy the selected layers.
  As you drag, the canvas previews the move or copy, including the effect of a group mask.
  Press Escape to cancel the preview without adding a history step.
- Drop a pixel layer on the row of an empty frame to make it the frame’s image. In a frame that already has an image,
  only a smart object replaces it. The image keeps its place in the document.
- Alt-click a folder triangle to expand or collapse all groups. Right-click the triangle to open or close
  just that group or all the others. To collapse groups and restore their previous state with **Undo**,
  choose **Collapse All Groups** from the Layers panel menu.
- To move a layer out of a group, drop it on the folder’s top edge or just above the layer following the group.
  Below the last child, drag left to move up one or more levels. The insertion line shows the new indent.
  Dropping in the empty space below the list moves the layer to the root, above any locked Background.
- Move tool: Auto-Select (layer or group, Ctrl for a single click), Show Transform Controls, align and distribute buttons; Layer › Align and Layer › Distribute
- **Layer › Align** also counts linked layers: a layer linked to the only selected one moves to it. A lone layer aligns to the
  selection or to its artboard; otherwise the command is grayed out. A layer that extends past the image is measured in full.
- **Layer › Distribute** includes layers linked to the selected layers. If you have a pixel selection
  or linked layers inside a group, linked partners move together.
- Press **V** and drag a shape to move it. Its fill and stroke follow the blue path.
  The arrow keys move the shape by one pixel. Hold **Shift** to move it by ten pixels.
- Move tool with a selection: dragged from inside it, moves the selected pixels (Alt duplicates them, arrow keys nudge them) and keeps them whole,
  even outside the document, until you deselect, switch tools or press Enter; without a selection, Alt + drag duplicates the layer and Shift + click with Auto-Select adds a layer to the selection
- Dragged from outside the selection, the Move tool takes the whole layer, and the selection follows. Alt copies the layer.
- **Eyedropper** › Sample: Current Layer (its color under the mask), Current & Below, All Layers, with or without adjustments.
- **Layer Via Copy** on a shape layer with a selection copies the whole shape, still editable.
- **Layer Via Copy** doesn't copy selected pixels from a layer with Lock All. Without a selection, the whole layer is
  copied, without its locks.
- **Paste Into** and **Paste Outside** keep the pasted layer inside the canvas.
- Artboard tool: right-click inside a board to list the layers under the pointer, with their groups.
- With the Artboard tool, drag the name of an artboard to move it. Inside the artboard, a click selects a layer and a drag moves it,
  with the Move tool.
- **Clear Layer Style** also resets the blend mode, opacity and fill.
- In a Multichannel document, the Move tool moves the background with all its inks.
- Layer › Arrange › Reverse; Layer › Quick Export as PNG (the layer alone, trimmed)
- Layer › Arrange moves several selected layers together, with their clipped layers and groups
- Converting to Grayscale with a single active channel keeps only that channel, after a question
- A layer style pasted into a document of another resolution keeps its printed size
- A layer hidden by the Layers panel filter does not stay selected
- Painting: the Art History Brush paints with the chosen tip; number keys set opacity, flow and smoothing;
  pen tilt lengthens the tip; tool presets keep the custom shape, gradient and pattern; Fill Path accepts the history
- Undo keeps the layers selected just before the undone step. With several layers selected, the Brush and Eraser ask for a single one
- A **transform** that only moves pixels lands on whole pixels.
- **Import Notes** also reads PDF files.
- Artboard guides show only on their artboard; a preference shows those of inactive artboards.
- Right-clicking with the **Slice** tool combines, divides and orders slices.
- **Ctrl+Shift+B** and **Ctrl+Shift+I** use the font's real bold and italic when it has them.
- A layer duplicated to another document goes to the artboard it overlaps.
- Image › Duplicate; Image › Trap (8-bit CMYK, or Multichannel converted from CMYK: each ink spreads under its neighbours at colour edges); Layer › Rename Layer; Layer › Matting (Defringe, Remove Black Matte, Remove White Matte, Color Decontaminate: fringe colours pulled toward the nearby opaque colours, as in Select and Mask)
- **Color Decontaminate** also corrects fringes outside the canvas while preserving layer transparency.
  Both this command and **Decontaminate Colors** in Select and Mask retain the document’s precision,
  including individual CMYK inks and 32-bit highlights.
- Layer › Delete › Hidden Layers, including layers clipped to a hidden layer
- Layer Comps panel: layer visibility, position and appearance recorded and restored, Last Document State, update one
  property, warning for deleted layers; File › Export › Layer Comps to Files
- Layer › Duplicate Layer: name, destination document and chosen artboard, for one or several layers (dimmed in Indexed Color, Bitmap and Multichannel); the source document stays active after a copy to another one; an action finds that document by name and, if it isn't open, makes the copy in the active document; an artboard copied to another document lands beside what is there and grows its canvas; a single layer can also be copied into an artboard of the same document
- In the Layers panel, **Create New Group** puts the selected layers in the group. Ctrl + click creates an empty group
  below the active layer, Alt + click opens the dialog.
- Move tool: a press on an artboard's name selects the board and switches to the Artboard tool
- Move tool: a box dragged from an empty area selects the layers it touches; Ctrl borrows the tool from the others; layer
  bounds are shown on hover
- Clipping masks follow layers that are added, moved, grouped or deleted
- A plain pixel layer has short menus in the Layers panel. Preferences › Interface › "Show Simplified Context and
  Flyout Menus" brings back the full ones.
- Right-click W, H, X or Y in Properties to choose the unit of that field, until the ruler unit next changes.
- The Move tool copies layers, selected pixels or a lone Background to another document: release over its image, or
  go through its tab. Shift places them at the same position or in the center, Escape cancels. Their colors are
  converted to the destination document.
- Move tool: while you drag the box that selects layers, hold **Space** to move it. The Info panel shows its size.
- Show Transform Controls: on a blank video layer, the box is the canvas and the pixels follow the handles.

## Masks, blending and layer styles

- Layer masks: reveal or hide all or the selection, from transparency, apply, delete, enable, link; paint them
  with the brush, eraser, fill, paint bucket and gradient
- Unlink a mask, click its thumbnail and press Ctrl+T. The preview shows what the mask reveals as you
  move it. The layer, shape path or group contents stay in place. Make a selection before pressing Ctrl+T
  to move just part of the mask. To move the image under a fixed mask, click the layer thumbnail first.
- In the Layers panel, click the mask thumbnail, then click the trash button or press Delete with the list
  focused and no pixels selected. Only the mask is removed. The layer or group keeps its contents.
  Drag the mask thumbnail to the trash to choose Delete or Apply. Apply is available for pixel layers only.
  Hold Alt while dropping to delete the mask directly without changing pixels.
  Drag a layer mask or vector mask thumbnail onto another layer to move it there, or hold Alt to copy it.
  If that layer already has a mask, Imagine asks whether to replace it. Clicking the trash button
  with the layer itself targeted asks for confirmation.
- Compound masks: a layer, a group or an adjustment, filter or fill layer can have up to 64 layer masks. Layer › Layer Mask › Add
  Another Mask starts from the selection when there is one. Each mask is added to the previous ones, subtracted from them, intersected
  or excluded; it can be enabled, inverted without changing its pixels, linked, renamed and reordered, and has its own density and
  feather. The Layers panel gives it a row under the layer, the Properties panel lists it, and the Channels panel has a row for each one;
  tools paint the chosen mask. `imagine-cli info` describes them. The
  `.imagine` file keeps them (and then needs a version of Imagine that knows them); a PSD receives a single mask with the same result,
  with a warning.
- Dynamic masks: a layer mask computed from the image, which follows it when it changes. Layer › Layer Mask › Dynamic Mask offers
  luminosity (with a curve), a hue range (hue, width, softness, minimum saturation) and a frequency band (fine radius, coarse radius,
  strength). The curve shows the histogram of the image being read. Pick Hue, then a click in the image, centers the range on the
  clicked color; a dull color also lowers the minimum saturation so that it is included. It reads the layer or group, or the layers below; an adjustment, filter or fill layer always reads what is below. It
  combines with the other masks and is tuned live in the Properties panel. It follows the edit during the gesture, in steps on a large document, and takes its exact values on release. It cannot be
  painted: Convert to Painted Mask freezes its values. A grayscale image has no hue range. The `.imagine` file keeps its settings (and
  then needs a version of Imagine that knows them); a PSD or TIFF receives its values, with a warning. Its settings,
  like a mask's order, operation and name, are recorded in Imagine actions. So is dragging a mask to another layer.
- Layer mask display: Alt + click its thumbnail shows it alone, `\` shows it as a red overlay; Mask Options… sets
  the overlay colour and opacity
- Vector masks, on layers and groups: Layer › Vector Mask (Reveal All, Hide All, Current Path, Delete, Enable, Link) and Layer › Rasterize › Shape, Fill Content and Vector Mask; in the Layers panel, Ctrl-click its thumbnail to load it as a selection, Shift-click to disable it, click the link to unlink it; a fill layer created with an active path is masked by it
  In 8-bit RGB documents, a 17 × 15 grid of samples per pixel smooths vector mask edges and strokes
  on shape layers and frames. Mask density and feathering are applied after smoothing.
  In 16-bit and 32-bit documents, masks retain intermediate shades.
- `Ctrl`-click a vector mask without a path to select the whole canvas.
- Clipping masks (Ctrl+Alt+G, Alt+click on the line between two layers, "Use Previous Layer to Create Clipping Mask"; adjustment layers can be a base); fill opacity
- Advanced blending: channels, knockout (none, shallow, deep), Blend If with split sliders, and the five group options (blend interior effects, blend clipped layers, transparency shapes, layer and vector masks hide effects)
- Blend curves: Layer Style › Blending Options sets how much of a layer shows according to its own image values, or to what lies below,
  with one curve for the composite and one per channel. They add to Blend If and also work in CMYK and Lab. PSD has no
  such curves: Imagine saves them as sliders or as a mask, and warns you.
- In Blend If, the black slider can move past the white slider. Hold Alt to split a slider, then drag
  without Alt to keep the gap between its halves. This works on every channel for This Layer and
  Underlying Layer. Confirming unchanged settings leaves history intact.
- In the eight blend modes where Fill changes the color calculation, it keeps that effect when you clip
  the layer or add a layer style. At 0% Fill, a shape’s vector stroke remains visible.
- Gradient strokes support Dither and the Perceptual, Linear, Classic and Smooth methods, including
  Shape Burst. Imagine and PSD files preserve these settings. With **Align with Layer** enabled, the gradient
  spans the document canvas for a plain group and the stroke itself for a pixel layer, an artboard or a
  group inside an artboard. Turn alignment off to use the layer bounds.
- When all strokes are outside, Stroke Emboss starts at the shape’s edge and fades outward. The relief
  remains visible even at 0% stroke opacity.
- Precise inner and outer glows round the width of the solid area to the nearest pixel. Outer Glow noise
  stays within the selected amount and tapers off at the edge.
- Choose **Grid View** in the Styles panel menu to browse thumbnails. Show all styles or filter
  by group. Hover over a style to see its group and name. **List View** keeps the current selection.
  Imagine remembers your view the next time it starts.
- In the Styles panel, select one of your styles or groups and press F2, or right-click it and
  choose **Rename…**. Imagine adds a number if the name is already in use.
- In Layer Style, **Name** renames the layer; **Make Default** saves the settings for the current effect across restarts.
  **Reset to Default** restores the saved settings for that effect alone.
- Layer styles: drop shadow, inner shadow, outer and inner glow, bevel and emboss, satin, color, gradient and pattern overlays, stroke; Layer Style dialog with live preview, global light, copy/paste/clear style, scale effects, hide all effects, rasterize style, create layers from the effects; `fx` and the effects list in the Layers panel; Styles panel (presets, New Style, new group, load and save .asl style libraries)
  On hard edges in 8-bit images, each stroke from 1 to 250 px retains its own edge coverage,
  even when several strokes overlap. A centered stroke with an odd width extends equally
  on either side of the edge.
- To frame the image, apply an **Inside Stroke** to a group containing a fill layer that covers
  the canvas. Where other pixels in the group extend past the canvas after cropping, the stroke
  follows the edge of those pixels.
- File › Scripts › Flatten All Layer Effects
- Click the name of a masked artboard to target its mask. The mask task bar also works for groups.

## Filter layers

- Choose one of 39 filters under **Layer › New Filter Layer**. The filter works on the visible layers below
  it in the document or in its group. The source pixels stay intact.
- A selection becomes the filter mask. Paint on the mask to limit the effect or change the layer’s opacity,
  blend mode and blending options. A filter layer in a Pass Through group isolates that group.
- The 28 adjustable filters have live previews. Double-click the thumbnail or choose
  **Layer › Layer Content Options** to change the settings. The other 11 apply immediately.
- Crystallize, Mezzotint, Diffuse, Wind and Add Noise keep the same random pattern, even after the file is reopened.
- Filter layers work at 8, 16 and 32 bits per channel. Save in `.imagine` to keep them editable.
  Only files that contain filter layers require a version of Imagine that supports them.
  PSD, PSB, OpenRaster and Copy SVG report omitted layers. OpenRaster’s merged image retains the effect,
  as does the merged image of PSD and PSB files saved with Maximize Compatibility.
- **Distort › Displace Layer…** moves the pixels below according to their own colors, or to a layer or group chosen
  under Map Source. The effect follows that layer during the gesture, even while it is hidden; on a large
  document it updates less often.
- Smart Blur, Custom, Color Halftone, Pointillize, Reduce Noise, Oil Paint and Lens Blur keep all their settings. Pointillize takes the
  background color when you create the layer; change it later in its dialog.
  Lens Blur takes its depth from the transparency of the layers below, from an alpha channel or from a layer mask, and follows it when it
  changes. If the source is deleted, the last map stays.

## Adjustment and fill layers

- All 18 adjustment layers (Layer › New Adjustment Layer and the Layers panel button), with mask,
  opacity and blend mode; edited live in the Properties panel (clip to layer, hold for previous state, reset, visibility,
  delete); saved in `.imagine`
- **Clarity and Dehaze** has two sliders from −100 to +100. Dehaze removes or adds haze against the brightest color of
  the image; Clarity strengthens or softens local contrast. It works in RGB, Grayscale, CMYK and Lab, at 8, 16 and
  32 bits. **Grain** controls amount, size and
  roughness. The pattern stays in place when zooming or reopening a document. Paint either effect
  on its mask with the Adjustment Brush. Imagine can also reopen these settings and **Light** in PSD
  and PSB files using its own extension. Include the composite image for other readers.
- Levels, Curves and Channel Mixer adjustment layers can target each of the four CMYK inks, including
  black, or the individual Lab components.
- Image › Adjustments does the same. In Lab, Levels and Curves work on L, a and b. In CMYK and Lab, Auto in Levels
  adjusts the displayed channel and Options is not offered. The Levels eyedroppers read the inks or the Lab values there
  (no gray point in Lab); the Curves eyedroppers are dimmed. Channels and Blend If are saved in CMYK and Lab but do not change the image.
- Adjustments panel: one click adds an adjustment layer
- The Properties panel shows the active layer’s name and type. Collapse individual sections to keep the controls
  you use in view.
  - **Type** — Character includes font, style, size, leading, kerning, tracking, scaling, color and OpenType controls.
    Paragraph groups alignment, justification, indents and spacing. Type Options sets anti-aliasing and orientation.
    The fields follow the selected characters or type layers.
  - **Document** — Set the canvas size and orientation, link width and height, choose ruler units and show grids
    or guides.
  - **Layers and paths** — Transform shows the position and size of the selected layers as a group. With the
    Path Selection tool, the fields affect only the selected components. You can also align and distribute layers,
    combine shapes and run the available Quick Actions.
  - **Shapes, frames and masks** — Edit fills and strokes, rectangle corner radii, line arrowheads, frame strokes
    and the density and feathering of a layer or vector mask.
- Adjustment Brush (`B`): paint an adjustment (Levels, Curves, Exposure…) where you want it; the stroke makes the
  adjustment layer and paints its mask (Add, Subtract), "Choose an object" highlights the object under the pointer and applies the adjustment on click,
  Overlay shows the painted areas. The contextual task bar has the adjustment, "Choose an object", the size and Properties;
  on a masked adjustment layer it also has Add, Subtract, Overlay and "Add new adjustment".
  **Clarity and Dehaze** starts at 50 and 50, **Grain** at 50, in RGB at 8 and 16 bits.
  **Light** starts at +1 EV. Adjust exposure, contrast, highlights, shadows, whites and blacks in Properties.
  Save as `.imagine` to keep Light editable. **Color and vibrance** also offers temperature and tint for white balance.
  The list greys the adjustments the image mode or bit depth does not accept.
- With the Adjustment Brush, Alt+click picks a color.
- Fill layers: Solid Color, Gradient (five styles, angle, scale, align with layer) and Pattern (angle, scale, link
  with layer, snap to origin; drag on the image to move a linked pattern while its dialog is open); Layer › Rasterize
- Gradient tool: in Gradient mode (the default) a drag lays a Gradient fill layer (an empty selected pixel layer becomes
  it) and a drag elsewhere redraws it; its start and end, color stops and midpoints are edited on the image (add, move,
  tear off, Alt to sample, arrow keys to turn it), the options bar and the Properties panel edit it live; Classic
  Gradient paints pixels; on a layer mask each method stores Photoshop's gray levels (working gray conversion)
- In **Gradient Fill**, drag on the image to move the gradient. **Reset Alignment** centers it
  within the mask bounds when **Align with Layer** is on, or within the whole image when it is off.
  Confirm all your moves as a single history step or click **Cancel** to restore the starting position.
- On a Gradient fill layer, use the Contextual Task Bar to choose or save a preset, change the style or reverse
  the gradient. Click **Edit Opacity Stops**, then select a stop on the line. Click the circle in the bar to
  open the opacity slider. The canvas and Properties panel share the selected stop. One **Undo** restores the
  value from before the drag.
- With the Gradient tool, press **Enter** to open the preset picker at the pointer. Press **Enter** again
  to close it without choosing a preset. Text fields, a drag in progress and visible gradient handles take
  precedence over this shortcut.
- In Properties, turn the **Angle** dial to rotate the gradient. Hold **Shift** to snap to 45° increments.
  **Esc** cancels the drag. The arrow keys and mouse wheel adjust the angle by 1°, by 10° with **Shift**
  or by 0.1° with **Alt**.
- For **Radial** and **Diamond** gradients, drag the handle perpendicular to the line toward the center
  to flatten the gradient. The center and the long radius stay in place. The ratio of the radii ranges
  from 1 to 20. Imagine, PSD and PSB files preserve this setting.
- In 32-bit RGB and Grayscale documents, Classic Gradient paints opaque black and white gradients in
  linear light. Swapping the two colors gives the same result as selecting Reverse. The Stripes method
  holds the first color until the second stop.

## Smart Objects and Smart Filters

- Smart Objects, embedded or linked: Layer › Smart Objects (convert, New Smart Object via Copy, Edit Contents in its
  own tab, Replace and Export Contents, Relink, Update Modified Content, Embed (every layer linked to the same file), Convert to Linked (this layer only), Convert to Layers,
  Reset Transform, Stack Mode), File › Open as Smart Object, Place Embedded and Place Linked; transforms are lossless
  (always resampled from the contents). Copies share their contents.
  Convert to Layers also accepts a warped object: a single-layer content can keep its warp, several layers return without it. The Layers panel shows a badge and
  lets you filter by link status. Statistics, Load Files into Stack, frames and Package use Smart Objects.
- Imagine checks linked files in the active document every two seconds and when you return to the document
  or the application. When a file changes, all its copies update together. Undo reverts that file's update
  until you update it manually or the file changes again.
- If a linked file changed while the document was closed, Imagine keeps the saved image and marks the link
  as modified. Choose Layer › Smart Objects › Update Modified Content to load the new version. Missing
  or unreadable files also leave the last image intact.
- Drop images onto a canvas to embed them in that document in the order received. Dropping onto
  a frame replaces its contents even if the frame is not selected. Outside the canvas, files open
  in separate tabs in natural filename order.
- In a document with artboards, a dropped image goes to the center of the active artboard, wherever the pointer is. To use another
  artboard, click one of its layers first.
- A pasted or placed image, or a new shape, centered outside the artboard of the active layer goes above that artboard, or onto the
  artboard it covers, so it is not clipped.
- A shape that extends past the canvas stays whole after **Convert to Smart Object**. A gradient or pattern laid out from the canvas keeps
  its place.
- Drop a multipage PDF onto the canvas to place each page on its own layer. Imagine follows the
  range in Preferences › File Handling, up to 16 pages. Press Esc to skip the current page. Dropping
  onto a frame or using Place Embedded keeps the pages side by side in one image.
- In File › Place Embedded, select several files to place each image on its own layer. Confirm the
  transform to move on to the next image or press Esc to skip the current one. Undo removes one
  confirmed placement at a time. If you switch documents, placement resumes when you return.
  Placing several files leaves the contents of a selected frame intact.
- Under Preferences › General, turn off Resize Image During Place to let oversized images extend
  beyond the canvas. Turn off Always Create Smart Objects when Placing to embed images as pixel
  layers. Select Skip Transform when Placing to accept the placement immediately.
- Linked files and frame contents remain Smart Objects. A frame centers a smaller embedded image
  at 100% if it fits on both axes. Larger or linked images fill the frame by default. You can undo
  a replacement in one step.
- Outside a frame, a higher-resolution image keeps its physical size before fitting to the canvas.
  A lower-resolution image keeps its pixel dimensions. Smart Objects preserve positive half-pixel
  offsets in the transform. The initial display snaps to the pixel grid to keep details sharp.
- When zoom crops both axes of an unrotated view, Place Embedded and Place Linked center the image
  on the visible part of the canvas. Otherwise they use the canvas center. For Place Embedded, a
  hard-edged rectangular selection takes priority. Placing the image clears the selection and Undo
  restores it.
- Contents saved at a different size fill the same frame in the document.
- A PSD or PSB keeps smart objects nested up to 8 deep. Deeper, Save asks for another file and proposes .imagine.
- In Properties › Smart Object, choose Nearest Neighbor, Bilinear or Bicubic under Interpolation.
  Each change renders the placement from the original contents and can be undone in one step.
  A method picked during Free Transform becomes the object’s.
- Smart Filters: a Filter menu command or an Image › Adjustments command (all but HDR Toning and Match Color) applied
  to a Smart Object becomes a smart filter, redone at each render;
  Layers panel rows (filter mask, each filter with its eye, double-click to edit it or its Blending Options),
  Layer › Smart Filter (disable, filter mask, Blending Options, clear), Filter › Last Filter; saved with their
  settings
- Liquify, Adaptive Wide Angle, Flame and Picture Frame also become smart filters; Tree is greyed out on a smart object, but those of an existing document stay editable. Double-click their row to get the mesh, constraints or settings back. They follow the object when you move it. A PSD does not keep them: Imagine warns you.
- Puppet Warp, Perspective Warp and plug-ins become smart filters too. A PSD keeps Perspective Warp; for the others, Imagine warns you. If a plug-in is missing when you open a file, the saved image stays and a message names it.
- Double-click a Camera Raw Smart Filter in a PSD or PSB to edit light, color, curves, detail and effects.
  Imagine recognizes process versions 5 and 6. If a filter includes an unknown setting, Imagine keeps the
  original filter intact and disables editing.
- Clouds, Difference Clouds and Fibers follow the bounds of the Smart Object’s content.
  Moving the object moves the pattern with it. In Fibers and Wave, Randomize generates a new pattern.
  The Imagine file and Filter › Last Filter keep the pattern you accept.
- A layer's Smart Filter list can be collapsed in the Layers panel
- Convert to Mockup (right-click on selected rows of the Layers panel): artwork placed over a photograph (fabric,
  paper…) takes its folds, light and weave; select the base image, an optional hidden depth map and the artwork. The
  artwork becomes a Smart Object with a "Mockup Settings" smart filter (depth, environment lighting, fine texture,
  accented highlights and shadows, surface normals, color segmentation and masking). Folds and shading stay anchored
  to the base image as you drag the artwork. They also update as you move or edit the base image. The mockup stays
  editable in the `.imagine` format. When saving a PSD or PSB, Imagine writes a copy and warns you that
  the artwork becomes a pixel layer. The folds and shading stay visible and the base image stays separate.
- A warp made on a rotated smart object reopens with its grid, even after saving to PSD.
- Painting on a text layer or smart object offers **Learn More**, which opens the documentation.

## Artboards, frames and slices

- The **Drop Shadow** border follows each artboard as you rotate the view.
- Artboard tool (`V`): draw artboards (or place them with a click, in preset sizes) that clip their layers and paint
  their background; the canvas grows to hold them; dragging its name moves an artboard with its contents; Layer › New ›
  Artboard…, Artboard from Group and Artboard from Layers…
- Frame tool (`K`): draw a frame (rectangle, ellipse, triangle, polygon, custom shape, with a stroke); drawn over a
  layer, it takes that layer as its image, clipped to the shape; dragging inside a frame moves its image; Layer ›
  New › Frame from Layers… and Convert to Frame (a text layer gives a frame shaped like its letters)
- Slices (`C`): Slice and Slice Select tools (draw, select, move, resize, stacking order, promote, divide, align and distribute, Slice Options), layer-based slices, View › Lock Slices and Clear Slices; slices are saved in `.imagine` files
- Double-clicking an auto slice opens its options. It becomes a user slice if you change one.
- **Smooth Star Indents** curves the inner points of a star-shaped frame.
- With the Frame tool, drag the border to move the frame or one of its eight handles to resize it.
  Hold **Shift** on a corner to keep the aspect ratio or **Alt** to keep the center fixed. The image stays in place.
- Drag inside the frame to move its image. Double-click to switch between **Image** and **Both**.
  Image handles work even outside the frame. Release to apply a change or press **Esc** to cancel.
- In Layers, click the first thumbnail to select the frame shape, the second to select the image,
  or the name to select both. A layer mask has its own separate thumbnail.
- In Properties, choose **Frame**, **Image** or **Both** to set what the arrow keys move (one pixel,
  ten with **Shift**). You can also fill the frame, fit it to the image or center the image.
- With the Artboard tool, click a **+** to add an empty artboard on that side with the same size and
  background. **Alt-click** to copy its layers as well. **Insert** adds an artboard on the right.
- Drag a handle to resize the artboard without moving its contents. **Shift** on a corner keeps the aspect
  ratio and **Alt** keeps the center fixed. Arrow keys move the artboard, **Alt + arrow** resizes it and
  **Shift** increases the step to ten pixels. **Esc** cancels a drag.
- Drag the artboard name or its contents to move the artboard with its layers. Click an empty part to
  switch to the Move tool.
- In the Artboard tool options, choose a white, black, transparent or custom background. The setting applies to
  the next artboard and to all selected artboards, including those selected through their layers. One undo
  restores all previous backgrounds.
- Select the artboard itself in Layers to edit its preset, dimensions, position and background in
  **Properties**. Changing X or Y moves its layers with it. When several artboards are selected,
  this panel edits only the active one.
- In **Pass Through** mode, adjustment layers affect the artboard background and visible layers below it,
  within the artboard boundaries. Choose **Normal** to isolate the artboard’s layers.
- The space between artboards uses the pasteboard color set in Preferences. Layers outside artboards
  remain visible. The pasteboard color is excluded from exported images.
- In the gear menu, uncheck **Auto-nest Layers** to move a layer with the arrow keys while keeping it in
  its current artboard.
- Pasted layers, or type you place with a click, outside the active artboard go to the artboard above it that covers them, or
  to the top level.
- When you drag a layer over an artboard, it joins that artboard automatically. In the Layers panel, enable
  **Prevent auto-nesting into and out of artboards** to keep the layer in its current group or artboard.
  On an artboard, this lock also keeps it from picking up layers as you move it over them. You can still
  move pixels and rearrange layers manually in the panel.
- **Layer › Lock Layers** shows the locks of the topmost selected layer and applies them to the whole
  selection.
- **Lock All** prevents adding or changing the layer's effects. You can still copy, paste, clear or hide its style.
- Layer › New Layer Based Slice creates one slice for each selected layer.
- The Elliptical Marquee, Ellipse and Line tools also snap to slices.

## Selections

- **Lock All** also protects the layer's mask: it cannot be painted, pasted into or deleted. Adding a layer mask gives one
  to every selected layer without a mask; if one of them has Lock All, none gets a mask.
- Selections: rectangle, ellipse, single row, single column, lasso, polygonal lasso, magic wand; add, subtract,
  intersect; feather; select all, deselect, reselect, inverse; Select › Modify (border, smooth, expand,
  contract, feather), grow, similar; the brush and the eraser respect the selection
- Select › Modify › Contract keeps the slope of a feathered edge. An `.atn` action keeps its "Apply effect at canvas bounds" choice.
- Polygonal Lasso: a click within 3 px of the first point closes the outline. Ctrl + click closes the outline with the clicked point. With a single vertex, it cancels and deselects.
- A lasso that loops over itself in the same direction leaves no hole.
- Lasso and Polygonal Lasso: hold Alt to switch between freehand and straight segments. Space moves the outline while
  drawing; right-click or Backspace removes the last point.
- Selection tools: drag inside the selection or use the arrow keys to move its outline; Space while drawing moves the shape; Alt when releasing the Lasso switches to straight segments
- Select › Transform Selection. The animated outline follows the handles, including during perspective changes and warps. The image stays visible without a color overlay. To hide the outline, turn off View › Show › Selection Edges.
- The Magnetic Lasso (`L`) follows image edges. Increase Frequency to place more fastening points, or click
  to add one. Hold Alt and drag to draw freehand. Alt-click to add a straight segment. Enable tablet pressure
  in the options bar to narrow the edge search as you press harder.
- The Magnetic Lasso also follows faint edges; raise **Contrast** if it catches noise.
- With Quick Selection (`W`), brush over an area to extend the selection to nearby edges. Enable Enhance Edge to
  fit the boundary to image details and soften it slightly on the inside. In New Selection mode, click inside the
  selection to deselect or drag within it to move the outline. A + or − in the brush ring shows whether the stroke will
  add or subtract. Clicking the pasteboard also deselects unless
  you are subtracting.
- With Object Selection (`W`), hover over an object to highlight it, then click to select it. You can also draw a
  rectangle or lasso around it. Hold `N` to preview all detected objects or turn on Show All Objects. Use the gear
  menu to choose automatic or manual refresh and set the overlay color, outline, opacity and visibility. In manual
  mode, click Refresh after editing the image.
- Select › Subject and the Select Subject buttons find the most salient object using PhotoCraft's GrabCut and saliency
  method. Both Subject and Object Selection refine the edges at full image resolution. Layer › Mask All Objects turns
  the detected objects into a layer mask.
- Remove Background (Contextual Task Bar and Properties) finds the subject of the layer and hides the rest with a layer
  mask. It runs on your computer, without an external model.
- The Selection Brush (`L`) shows the selection as you paint. Choose one of 13 overlay colors from the gear
  menu. In Add mode, draw a loop and release to select its interior. Alt switches between adding and subtracting
  for one stroke. Shift-click draws a straight line from the end of the last stroke.
- Paint a selection in Quick Mask mode (`Q`). Double-click its toolbar button to enter the mode and choose the overlay colour, opacity and whether to highlight masked or selected areas. These settings last for the session. Double-clicking the Quick Mask row in Channels opens the same options.
  To recover the selection, press `Q` or drag the Quick Mask row to the Channels panel trash. A warning
  appears if you erased the entire original selection. Drag the row to Create New Channel to keep a copy
  of the mask as an alpha channel.
- In Quick Mask mode, selecting an alpha channel shows it alone. The mask comes back when you select another channel.
- **Select › Grow** with a group active selects the whole canvas.
- Select › Color Range (sampled colors in Lab, hue families, tones, skin tones; localized color clusters)
  Sampled colours are compared in Lab using the document profile, or the working space for an untagged
  document. Sampling and selection keep the precision of 16-bit and 32-bit images.
  Click the image or the thumbnail to sample a colour. Shift adds a sample and Alt subtracts one.
  The counter tracks additions and subtractions. Changing Fuzziness recalculates the result in click
  order. Clear Samples returns to the foreground colour. Hold Ctrl to swap the thumbnail between
  Image and Selection without changing the radio button.
  Save writes the settings, Lab colours and sampling order to an Imagine JSON file. Load scales
  localised sample positions to the current image dimensions and recalculates the mask on that
  image. Photoshop settings files are unsupported.
  Preview the result on the canvas in Grayscale, Black Matte, White Matte or Quick Mask mode.
  The eyedropper reads the original image in every mode. An existing selection limits the result.
  Only OK records a history step.
  Set the lower limit for Highlights, the upper limit for Shadows or both limits for Midtones.
  The levels run from 0 to 255 and share a separate Fuzziness setting of 0 to 100%.
  Out of Gamut selects colours the current proof profile cannot reproduce, even with Gamut Warning off.
- Select › Sky: blue, overcast or sunset sky, also seen through branches (PhotoCraft's method)
- Delete and Fill Selection, in the right-click menu of the selection tools: replaces the selection from its surroundings, keeps their opacity and deselects
- Edit › Content-Aware Fill…: Photoshop's workspace on the active layer's selection, with the Sampling Brush (add or subtract), the fill-area Lasso (new, add, subtract, intersect, Expand and Contract), Hand and Zoom; Auto, Rectangular or Custom sampling area, tinted in the chosen colour and opacity, Sample All Layers; Color and Rotation Adaptation, Scale, Mirror; a Preview panel computed in the background; output to the current layer, a new layer or a duplicate layer; Apply, OK and its own undo (PhotoCraft's algorithms)
- In this workspace, each Lasso stroke keeps its own Anti-alias and Feather settings. Edge pixels receive a
  fraction of the fill and stay out of the sampling area.
  The Preview panel shows progress as Imagine looks for matching textures. Changing a setting during
  the search cancels the current preview and restarts it with the latest settings.
- Select › Select and Mask… (`Ctrl+Alt+R`): Photoshop's workspace on the selection or the layer mask, with Quick Selection, Refine Edge Brush, Brush, Object Selection, Lasso and Polygonal Lasso, Select Subject; seven views (Onion Skin, Marching Ants, Overlay, On Black, On White, Black & White, On Layers), Show Edge and Show Original; Radius, Smart Radius, Smooth, Feather, Contrast, Shift Edge, Decontaminate Colors; output to the selection, the layer mask, a new layer or a new document, with or without a mask; its own undo and Remember Settings (PhotoCraft's algorithms)
  The preview updates in the background while you refine the edge. Turn on **High Quality Preview** to see
  it at full resolution. Edits and final output always use the full resolution.
- Select › Focus Area… detects sharp areas in the merged image. The two Auto options estimate noise
  in areas with little texture and set the in-focus range after accounting for that noise.
  Uncheck either option to fine-tune its suggested value. Set In-Focus Range to zero to select
  the entire image. Increase it to keep only the sharpest areas.
  Choose Onion Skin (V), Marching Ants (M), Overlay (O), On Black (A), On White (T), Black & White (K)
  or On Layers (Y). With Preview enabled, use + or − to paint directly on the mask. Alt reverses
  the brush and Ctrl+Z undoes the last stroke. Changing In-Focus Range or Image Noise Level keeps
  your strokes. Soften Edge applies after those edits. Choose one of the six outputs or continue
  in Select and Mask.
- Select › Convert to Shape: the selection outline becomes a shape layer filled with the foreground colour (PhotoCraft's rule)
- In the task bar of a selection, the bucket opens a menu of fills.

## Channels and calculations

- Spot channels (New Spot Channel, Merge Spot Channel), Split Channels and Merge Channels
- Merge Channels takes flattened grayscale documents of the same size and bit depth.
- On a spot channel or a single Multichannel ink, black lays down full ink: Brush, Paint Bucket, Fill, Stroke and the shape tools
  in pixels
- When painting on selected colour channels with the composite visible, the live stroke preview preserves
  the other channels and transparency, just like the finished stroke.
- **Select › Load Selection…** can use the composite image’s brightness or an individual colour channel
  even with no layer selected. On a lone Background layer, save a channel or enter Quick Mask first.
  If you choose **Subtract** or **Intersect** with no existing selection, the entire channel becomes the selection.
- **Ctrl-click** an adjustment or fill layer thumbnail to select the entire image. Ctrl-click its mask thumbnail
  to load just the mask. On a shape layer, the same gesture selects the pixels of the shape and its stroke.
- **Esc** during a stroke drops it, with no history step. The Brush and Eraser without build-up and the Pencil, with the mouse,
  and the Art History Brush keep theirs.
- A tool preset set with a tool unknown to Imagine loads without that tool, and a message names it.
- **Mixer Brush**: a soft-edged selection weighs the whole stroke, and a low flow stays accurate in 8 bits.
- **Mixer Brush**: its load runs out along the path you walk, even when you go back and forth in place.
- In a Lab or CMYK document, **Fill** writes the exact Lab or CMYK values picked for the foreground or background color. These values come back in the next session.
- In a layer's name, Tab moves to the next layer and Shift+Tab to the previous one.
- Use the **Properties** panel menu to restore the initial settings of a **Photo Filter** layer or the
  default **Posterize** levels. Both adjustments share the **Auto-Select Parameter** setting.
- Channels panel: the channels of the color mode and alpha channels (`Ctrl+2` to `Ctrl+9`), one channel shown alone or as a colored overlay, painting into a channel, Save Selection and Load Selection, Channel Options, New Channel… (Alt-click « Create new channel »), drag an alpha channel to reorder it or onto a footer button
- A new alpha channel takes the number after the highest one.
- Bring to Front and Send to Back move the layer out of its group, one level at a time.
- Alpha channels, spot channels and Quick Mask follow every change to the whole image: image and canvas size, crop, straighten,
  perspective crop, rotation and flip. A crop keeps the part that falls outside, so **Image › Reveal All** brings it back
- Channels panel › **Duplicate Channel…**: the name, the destination document (this one, an open document of the same size, or a
  new grayscale one) and Invert. It also works on a color channel, the gray channel and the quick mask, and every copy is recorded
  in actions.
- Press Ctrl+Alt+2 to load the image’s luminosity as a selection or Ctrl+\ to target the active
  layer’s mask. You can assign keys to individual channel loads in **Edit › Keyboard Shortcuts**.
  If no pixel is more than 50% selected, Imagine warns you that the selection edges will be invisible.
- Select **Use Legacy Channel Shortcuts** and click **OK** to change the channel keys immediately.
  The Channels panel shows the new numbers. Hold Alt as well to load the corresponding selection.
  Custom shortcuts take priority. See [channel shortcuts](shortcuts.md#channels).
- **Image › Apply Image** blends a source with the active layer, its layer mask or the targeted
  alpha channel. In **Image › Calculations**, choose two channels and a blending mode. Send the
  result to a new channel, a new Multichannel document or a selection. The channel and document
  keep the active image’s bit depth. Selections use 8 bits.
- **Calculations** previews the resulting channel in grayscale across the entire canvas. Press
  **Alt+P** to compare it with the original. Click **OK** to remember the settings for this open
  document. The blending mode carries over to other documents. Each time you open the dialog,
  **Preview** starts on and **Mask…** starts off.
- In either dialog, check **Mask…** to control the effect with a channel or selection from an open
  document with the same pixel dimensions and bit depth. White applies the full effect, and black
  preserves the target or Source 2. Check **Invert** to reverse the effect of the mask.
- **Apply Image** remembers each source document’s layer and channel separately for the image
  and the mask. If a source has closed, the image defaults to the active document and the mask to
  the first compatible document. **Cancel** keeps the settings from the last **OK**. When
  **Preserve Transparency** is unavailable, Imagine saves your choice for the next eligible layer.
- A document has at most 56 channels, including Quick Mask.
- Pasting into a targeted mask, alpha channel, spot channel or Quick Mask places the pixels' luminosity there and
  keeps them selected. On an adjustment or fill layer, pasting makes a new layer, unless the mask is shown alone or chosen in
  the Channels panel.
- With one color channel targeted (Red, Green, Blue, Cyan…), **Copy** takes that channel alone, in grayscale, and
  **Paste** places the pixels' luminosity in that channel of the active layer, without a new layer. **Cut** and
  **Clear** fill it with the background color. The other channels and the transparency do not change. With several
  channels targeted, each keeps its own values; paste into as many channels as you copied.
- **Calculations** also offers layers without pixels, through their mask or transparency.

## Painting

- Brush picker: the last seven brushes used come first, with their size and tool. The gear menu hides this row or the search field.
- The Paint Bucket fills on release; press Escape before releasing to cancel.
- Eyedropper: right-click the image to set the sample size or copy the color (HTML, hex), also while the color picker is open.
- In 8- or 16-bit Lab documents, the color picker keeps picked Lab values as they are.
- Options bar: the arrow in a percentage field opens a slider; Escape restores the previous value.
- Pen tablets: pen pressure, tilt, rotation and wheel drive the brush. The eraser end selects the Eraser, and the tip
  returns to your previous tool. In **Preferences › Tools**, turn pressure off or adjust its curve (Linear, Soft, Hard,
  or your own points).
- A saved path selected in the Paths panel stays selected when a shape layer becomes active. **Merge Shape Components**
  needs closed paths: close or delete open subpaths first.
- A gradient preset does not change a Gradient Fill layer whose pixels are locked: a message says so.
- In a curve, `Ctrl+Tab` and `Ctrl+Shift+Tab` step through the points while one is selected.
- Right-click a shape layer in the Layers panel to **Copy Shape Attributes** (fill and stroke), then **Paste Shape
  Attributes** onto one or several shape layers.
- **Paste** also takes files copied in your file manager: the first one Imagine can read becomes a layer.
- Brush and eraser (size, hardness, opacity, flow), pen pressure for size and opacity, eyedropper, hand, zoom
- Hard-edged Pencil with Auto Erase. Pressure for Opacity temporarily enables Transfer and its Opacity Jitter.
  With the Brush and the Pencil, the pressure buttons tick Shape Dynamics and Transfer in Brush Settings and lock their Control.
  The Eraser offers Brush, Pencil and Block modes. On measured round tips in RGB, the Pencil and the Eraser
  in Pencil mode share the same pixel outline. In 8-bit RGB, hardness also affects a few edge pixels.
- Airbrush build-up
- Paint symmetry (vertical, horizontal, dual axis, diagonal, wavy, circle, spiral, parallel lines, radial, mandala), or across any path (Make Symmetry Path from the Paths panel or the Pen's context menu: strokes mirror across the nearest stretch of the path, curves included, and follow its edits), a shape layer or a vector mask. The butterfly menu also offers Last Used Symmetry and Selected Path.
  Choosing a type there creates its path in the Paths panel and opens the transform box; Transform Symmetry reopens it.
  Symmetry follows the history and is saved in Imagine and PSD files, except when taken from a layer.
  Hide Symmetry hides the axis; strokes are still mirrored
  Each copy follows the mirrored points of the stroke.
- Stroke smoothing (Smoothing % with Pulled String Mode, Stroke Catch-Up, Catch-Up on Stroke End, Adjust for Zoom): the brush
  trails slightly behind the pointer; set it to 0% for an immediate stroke. Preferences › Cursors can show the leash between them
- The brush outline is the pointer itself, so it follows the mouse without delay; very small tips get four arms around them
- Preferences › Cursors: choose the painting cursor (Standard, Precise, Normal Brush Tip, Full Size Brush Tip), the
  outline weight, the crosshair in the brush tip and what stays visible during a stroke. Set the cursor of other tools
  and the brush preview color separately. **Caps Lock** swaps the precise cursor and the brush tip.
  Other tools show their own pointer, or an open crosshair when set to Precise.
- Brush preview: the result of the next click shows under the tip before you click (Brush, Pencil, Eraser, stamps,
  healing brushes, Mixer Brush, Background Eraser, Adjustment Brush, Dodge, Blur, Sharpen, history brushes…), on a layer, a
  mask, a filter mask or an alpha channel. With Shift, the whole line shows. The Remove tool has no preview. A large tip waits for the
  pointer to pause. Preferences › Cursors turns it off.
- The brush size slider uses half its travel for sizes up to 100 px and reaches 5,000 px.
  The Healing Brush defaults to pen pressure for size and accepts roundness from 0 to 100%.
- Open the brush picker from the options bar or right-click the image. Search for a brush or folder.
  Click to try a brush, double-click or press Enter to keep it, or press Escape to restore the previous brush and settings.
  Invalid input keeps the last valid value. Out-of-range numbers are set to the nearest limit.
  Drag an edge or the corner of the picker to enlarge it; its size is remembered.
- In this picker, the disc sets the angle (drag the arrow) and the roundness (drag either dot). Keyboard: arrows 1°, Shift 15°,
  Alt for roundness. A sampled tip offers **Restore to original size**. Right-clicking outside the picker closes it.
- With painting tools, including the Pencil, Mixer Brush and Pattern Stamp, right-click outside the image
  to change the pasteboard colour.
- The brush outline switches between white and black according to the tones under the pointer, even
  when viewing a single channel. It keeps the same color throughout the stroke.
- **Edit › Define Brush Preset** turns the selection into a sampled tip. The pointer traces the tip at
  50% coverage, including holes, and follows its angle, roundness and flips. If there is no usable
  outline, the usual ring appears.
- In the **Brushes** panel, double-click the name of a brush, group or subfolder to rename it.
  Press Enter to confirm or Esc to cancel. Tools using a renamed brush keep it under its new name.
- **Create New Brush** saves the active tool, with or without its size, settings and color. The suggested name uses the
  tip’s name and size. Select brushes, then use
  **Create New Group** to file them together. Deleting cannot be undone; deleting a group asks for confirmation.
- Use the Brushes panel or the options bar picker to import Photoshop brushes (`.abr`, versions 1, 2 and 6 through 10)
  or export the selection (version 6.2). The Load button in Preset Manager accepts the same files. Folders, tips and
  supported brush dynamics are available after restarting. Texture, Dual Brush and Brush Pose are imported and exported.
  Tips keep their 16 bits and are limited to 2,500 pixels per side. A warning reports a pattern or tip missing from the file.
  Response curves are not kept in this format.
- The Brushes panel also offers the Dry Media Brushes, Wet Media Brushes and Special Effects Brushes groups.
- In the Brushes panel, **Search Brushes** filters the list; right-click a row to rename or delete it. Deleting several brushes
  asks for confirmation.
- Edit › Presets › Preset Manager renames and deletes brushes, custom shapes and patterns; Migrate Presets adds the gradient, style and shape groups and the tool presets of another Imagine settings file
- Brush Settings panel (F5): tip angle, roundness and flips, Shape Dynamics, Scattering, Texture, Dual Brush, Color Dynamics, Transfer and Brush Pose, with a stroke preview.
  A section's lock keeps its settings when you switch brushes. Protect Texture keeps the same pattern across brushes.
  The curve button beside **Control** shapes the response to pressure, tilt or fade.
  A button updates the chosen brush; its arrow can include the tool options (mode, opacity, flow and pressure)
- Painting modes as in Photoshop: every blend mode for the brush, paint bucket, gradient and Fill, plus Behind
  and Clear
- With the **Paint Bucket**, turn on **Contiguous Pixels** to fill the area connected to the point you click.
  Turn it off to find similar colors throughout the image. **All Layers** samples the composite.
  A selection limits where the paint goes. Imagine reads tiles without keeping a full copy of the
  image in memory.
- With the Exact palette and transparency, the Index layer cannot be hidden, renamed or moved. It becomes a normal layer again
  outside Indexed Color.
- In Indexed Color and Bitmap, committed horizontal point type is painted into the image with hard edges, and its letters stay selected.
  An existing selection limits painting to pixels with at least 50% coverage. If there are multiple pixel layers or the only
  pixel layer is hidden or locked, the status bar reports that the letters were only selected.
  Actions retain the text and its formatting. Playing the action on an RGB image creates an editable type layer.
- In Indexed Color, the Paint Bucket offers **Threshold** and **Dissolve**. In Threshold mode,
  foreground color fills the region at 50% opacity and above. Below 50%, the click creates a history
  step without changing the pixels. Convert the image to RGB before clearing pixels.
- Outline Fill (`G`, grouped with Gradient and Paint Bucket). Draw freehand, hold `Alt` and click for
  straight segments, or drag a rectangle or ellipse. Release `Alt` or press `Enter` to close the outline.
  Press `Escape` to cancel. Fill the shape, stroke it, or do both with a background-colored stroke.
  Average samples the active layer or all visible layers. Your selection limits the paint and stays in place.
  A single undo reverses the operation, including the optional new layer.
- The Mixer Brush follows the tips, Shape Dynamics, Scattering, Texture Each Tip, Transfer and Brush Pose of Brush Settings.
  Transfer adds wetness and mix jitter.
  With smoothing, the end of the stroke shows during the gesture.
  Above 1024 px, the stroke appears when you release the button.
- With **Brush Projection**, a round tip gets longer in the direction the pen leans, and so does the pointer ring.
- The Mixer Brush (`B`) picks up and blends colors from the layer. `Alt` + click to sample the image under the
  brush tip (up to 1,024 px). The swatch shows the load for the next stroke. In its menu, enable Load Solid Colors Only to sample
  just the color under the pointer. The same menu lets you clean the brush or load it with the foreground color.
  If symmetry is on, a warning appears as soon as the first stroke starts. Finish the stroke, which
  paints without symmetry, then check **Don't Show Again** to hide the warning in future sessions.
- The Art History Brush (`Y`) paints the source history state in strokes that follow its contours, in ten styles. Area
  sets how many strokes a press scatters around the pointer; pen pressure, when it controls size, also sets their length.
  The two long curl styles space the dabs farther apart. **Darken** and **Lighten** compare
  the source and layer channel by channel in 8-bit RGB, grayscale and CMYK.
  In 8-bit RGB, pen pressure can control size and, at 100% hardness, opacity.
  In 8-bit Lab and CMYK, select multiple color channels to use Hue, Saturation, Color or Luminosity.
  Switching to a single channel temporarily uses Normal mode. Selecting multiple color channels again
  restores your previous mode.
  In 16-bit documents the stroke is refused without changing the image. Check the target layer and
  history source, then use an 8-bit copy to paint.
- **Magic Wand**: on a layer, it takes every visible pixel of the color, even semi-transparent ones.
- **Magic Wand**, 8-bit Lab or CMYK layer: **Tolerance** is measured in the document's own channels; 0 and 1 take only the same
  color. In RGB, it leaves out colors of another hue.
- **Esc** during a mouse stroke of the Brush or Pencil stops it there and keeps it.
- After **Undo**, Shift + click with the Pencil, Eraser or Clone Stamp paints a single dab.
- Art History Brush: the digit keys set the opacity.
- **Bevel** › Contour: Range sets how much of the bevel the curve covers.
- Long Image commands run in the background with a progress box. Cancel or Esc leaves the document untouched.
- A Lens Blur layer follows its depth map while you paint it.
- The Layers, Channels and Paths column narrows to 208 pixels. Its header wraps onto more lines when space runs out.
- `Alt`-dragging with the Move tool also copies linked layers; the copies are linked only with each other.
- In the options bar, the wheel changes a number only after a click in its field.
- While a crop is pending, a click in the Layers panel commits it first.
- `Delete` or `Backspace` with a selection on the Background opens Fill on **Content-Aware**; Edit › Clear fills at once.
- Edit › Fill › Pattern › Script arranges the pattern with a script, with its settings and a preview.
- Preferences › History Log writes one line per state to a text file, to the document metadata, or to both.
- A pattern defined from the image is limited to 8,000 pixels per side.
- Patterns: Patterns panel, Edit › Define Pattern, Fill and Paint Bucket with a pattern, Pattern Stamp tool
  (`S`), pattern source of the Healing Brush, Pattern fill layer.
  If the options bar runs out of space, use the arrows to see the remaining settings for the Pattern Stamp,
  brushes and retouching tools.
- Choose File › Open or drop a Photoshop library into Imagine to see its brushes (`.abr`),
  gradients (`.grd`), styles (`.asl`), patterns (`.pat`) or swatches (`.acb`, `.aco`, `.act`, `.ase`) in the corresponding
  panel. Imagine selects the first imported brush and adds swatches to your existing collection.
  Adobe color books (`.acb`) keep their RGB, CMYK or Lab values. Export as `.ase` to retain spot colors.
- If a brush or gradient group already exists, choose **Import as New Group** to keep both versions.
  The new group gets a number, such as “Inks 2” for brushes or “Inks (2)” for gradients. **Replace** removes the old entries after
  the file loads successfully. This cannot be undone. Built-in brushes are preserved.
- The Patterns and Gradients panels open in grid view. Use the buttons at the bottom to switch between the
  grid and a list with names. The slider changes the thumbnail size from 20 to 96 pixels. Switching views
  keeps your selection and open folders.
- The Patterns panel imports `.pat` files and exports the selected patterns. You can also open a file, drop it
  into Imagine or load it from Preset Manager. Press F2 in the panel to rename a pattern or Delete to remove
  selected patterns after confirmation. The library is saved between sessions.
- A right-click below the patterns opens no menu.
- In the Gradients panel, double-click a name or press F2 to rename a gradient, group or subgroup. Delete asks
  for confirmation. Use the panel menu to import `.grd` files or export a gradient or an entire group with its folders.
- Drag a gradient onto the image to apply it to the layer under the pointer. Imagine adds a clipped Gradient
  fill layer above pixels, replaces the fill on a shape or gradient fill layer, and adds a Gradient Overlay to type.
  On a pixel layer in **Normal** mode with **Fill** set to 0%, drop the gradient on a visible effect to
  target that layer. Dropping it in a transparent area targets the visible layer underneath.
  A pattern from the Patterns panel drops the same way: a clipped Pattern Fill layer, a shape fill or a Pattern Overlay.
  In the Gradient Editor, New adds the edited gradient to the library.
- Photoshop's Color Picker (field and slider for H, S, B, L, a, b, R, G, B; HSB, Lab, RGB, CMYK and hex fields; Only Web Colors; warnings for colors that cannot be printed or are not web colors)
  In a 32-bit document, the R, G and B fields take floating-point values, including negative values and values
  beyond white.
- In the Color Picker, open **Color Libraries** to find the closest match to the current color.
  Choose a Swatches group under **Book** or keep **All Swatches** selected. Type part of a name or
  ink number to filter the list. A lower ΔE76 means a closer match. Click **OK** to bring the
  selected color back to the picker.
- Alt + right-drag sets the brush size and hardness; Shift + Alt + right-click opens a colour picker on the image; holding
  Shift shows the straight line the click will draw
- Each tool remembers its brush preset; `,` and `.` go to the previous or next one, ← and → rotate the tip
- Mixer Brush: ready-made combinations (Dry, Moist, Wet…). In Keyboard Shortcuts › Tools, assign keys to load or clean the
  brush and toggle its options

- In **Preferences › General**, turn on **Create a layer when brushing on text or a Smart Object**
  to paint with the Brush on a pixel layer directly above it. The original remains editable.
  Undoing the first stroke also removes the new layer. This option is off by default.
- In Brush Settings, sections that do not affect the active tool are greyed.

## Retouching

- Select a single layer to use **Dodge**, **Burn** or the **History Brush**. With **Midtones** and
  **Protect Tones** selected, Dodge and Burn follow the exposure setting on individual RGB channels,
  alpha channels and Quick Masks at 8 bits, and on 16-bit grayscale images.
  In 32-bit RGB, **Dodge** follows the range and exposure; **Protect Tones** makes no difference there.
- With **Burn**, turn on Airbrush and hold the pointer still to darken an area gradually,
  up to the effect of one pass at 100% exposure.

- Retouching tools (rules from PhotoCraft, measured on Photoshop): Blur, Sharpen (Protect Detail), Smudge
  (finger painting), Dodge and Burn (range, exposure, Protect Tones), Sponge (desaturate or saturate,
  Vibrance), Color Replacement and Background Eraser (sampling, limits, tolerance); Alt swaps Dodge and Burn, Blur and Sharpen
- Blur, Sharpen and Smudge share **Strength** (1–100%). Each tool keeps its own brush.
  Retouching strokes follow **Shape Dynamics** and **Scattering**. With **Protect Detail** on, stamps
  at the same center only sharpen the extra area or coverage they add. Outside 8-bit RGB, Sharpen and
  Smudge use Normal mode and keep your chosen mode in the options bar.
- With the Blur tool, type a digit to set **Strength** (3: 30%, 45: 45%, 0: 100%). `Shift` + `+` or `−` steps to the next or
  previous mode; `Shift` + `Alt` + a letter picks one (N Normal, K Darken, G Lighten, U Hue, T Saturation, C Color,
  Y Luminosity). The letter of another mode, such as M for Multiply, sets the active layer's.
- `Shift` + `+` or `−` and `Shift` + `Alt` + a letter set the tool's mode: Brush, Pencil, History Brush, Stamps, Healing Brush,
  Paint Bucket and Gradient. Q picks Behind and R picks Clear. With a tool that has no mode, such as Move, these keys set the
  mode of the selected layers.
- With the Remove tool, paint over an object or around it to replace it with its surroundings.
  Type a size from 1 to 5,000 px or click the arrow to open the slider.
  The pen pressure toggle controls size independently of other tools.
- With the Remove tool and "Create new layer", each following stroke fills from the visible picture.
- While Remove strokes are waiting, menus and tool letters are held: Enter applies, Escape cancels, `Ctrl+Z` takes back the last
  stroke.
- Dodge and Burn build up with each pass of a stroke, up to the effect of one pass at 100%. With Burn, the digit keys set the
  exposure.
- A 1 px round tip paints whole pixels. Escape keeps a mouse stroke of the Clone Stamp or Blur.
- Spot Healing Brush: the stroke is filled from around it (Content-Aware, Create Texture or Proximity Match)
  and blended in. In Content-Aware mode, a single click on an opaque texture continues its pattern
  when it repeats exactly around the repair.
- **Healing Brush**. Alt+click sets the source shared with the Clone Stamp. As you paint,
  the copied texture takes on the surrounding colour and lighting. On release, Imagine blends
  the entire stroke at full resolution. **Replace** keeps the original source colours.
  The tool also offers **Aligned** and **Sample** options.
- Patch: lasso a selection, then drag it to repair it from elsewhere (Source) or to copy it there
  (Destination), blended in. In Normal mode, the preview keeps full-resolution texture as you drag.
  For large selections, it estimates the lighting adjustment first and runs the full calculation on release.
- Red Eye: click on a red pupil or drag a rectangle around the eye (Pupil Size, Darken Amount)
- Clone Stamp (Alt-click sets the source; Aligned; sample current layer, current and below, or all layers) and the
  Clone Source panel: five sources, even in another document, offset, scale, angle, flips and the source overlay.
  Clear **Auto Hide** to see the overlay update as you paint. The Clone Stamp continues
  sampling the original pixels until you release the brush.
- History Brush, Art History Brush and the eraser's Erase to History, from the source set in the History panel's left
  column (a state or a snapshot; by default the document as it was opened); Edit › Fill › History (Ctrl+Alt+Backspace)
  fills from the same source
- The History Brush also restores layer masks, alpha channels and Quick Mask. For an alpha channel, it reads
  the channel at the same position in the source state, even after a rename. Quick Mask has its own source.
- An action step that fills in Behind or Clear mode is refused when the layer locks its transparency or the step preserves it.
- In Edit › Fill, click the image to sample the foreground colour. The Info panel shows a reminder.
  Lock Transparent Pixels forces Preserve Transparency on. Behind and Clear disable the checkbox
  without losing the choice made in Normal mode.
  The command is dimmed when several layers are selected, except on a mask or a channel.
- Magic Eraser lets you set tolerance and opacity, limit the area to contiguous pixels and sample all layers.
  The Background becomes Layer 0.
- With Patch and Content-Aware Move, Shift keeps the drag on one axis; the arrow keys nudge the Content-Aware Move selection.
- On a text layer or a smart object, Patch and Content-Aware Move first ask to rasterize the layer.
- On a text, shape, fill or smart object layer, the painting tools, Paint Bucket, Magic Eraser and Red Eye also ask to rasterize.
  The press that opens the question paints nothing; the next one starts the stroke.
- Escape ends a Color Replacement stroke and keeps it.
- Magic Eraser, Background Eraser and Color Replacement leave masks and alpha channels intact.
  In 8-bit RGB, the cursor shows when these targets are unavailable on pixel, adjustment and fill layers.
  Select all color channels to use Color Replacement.
- Content-Aware fill (multi-scale PatchMatch, after PhotoCraft): Edit › Fill › Content-Aware, Spot Healing Brush
  (its default type) and the Patch tool
- Content-Aware Move. The selected pixels follow the pointer. Esc cancels the drag in both Content-Aware Move
  and Patch. On drop, Move fills the original area from its surroundings. Extend keeps the original in place.
  With Transform On Drop, use the box to resize or rotate the content. Adjusting the box cancels the previous
  preview calculation. Undo and Redo step through the changes of the box. Enter or ✓ applies the move, Esc cancels it. In narrow windows, use the arrows to scroll.
  Cancel and Commit stay visible on the right.
  For large selections, a softer preview appears first while Imagine computes the full-resolution result.
- Remove: pending strokes, add and subtract, adjustable overlay, result on a new layer

## Editing, cropping and transforming

- While transforming, **Undo** and **Redo** step through the box; **Esc** cancels it. A click on the pasteboard or on another layer's
  pixels applies the transform.
- Cut, copy, paste (system clipboard), paste in place, paste into and outside a selection, clear; fill, paint bucket, gradient
- In the source document, **Paste** centers the painted pixels on the active selection, even if the
  copied rectangle has transparent margins. Without a selection, the copy goes to the middle of the canvas
  if the whole canvas is in view; otherwise it keeps its position if it is still in view and fits on the
  canvas. Use **Paste in Place** to restore its original position
  even after scrolling away.
  Between differently sized documents at the same resolution, **Paste in Place** keeps the copied
  pixels at their original size and their center at the same relative position in the image.
- Without a selection, **Copy** takes the selected layers whole: **Paste** recreates them with their name, opacity, mode, mask
  and styles, and type stays editable. The Background becomes an ordinary layer. **Paste Into** and **Paste Outside** need
  pixels, so copy with a selection for those. **Cut** still requires a selection.
- In another document, Imagine keeps the transparent margins on each axis where they fit. If the
  painted pixels themselves exceed the available width or height, the paste aligns with the left
  or top edge.
- Edit › Stroke (inside, center or outside, mode and opacity)
- Edit › Fade changes the opacity and blend mode of the last filter, adjustment, fill or stroke.
  It also works on layer masks, alpha channels and in Quick Mask mode at 8, 16 and 32 bits.
  Repeating Fade replaces the previous Fade step in History.
  After changing opacity, Alt-click Cancel to restore the values the dialog opened with.
  If only the mode changed, this restores Normal at 100%.
- With **Crop** (`C`), draw a box, then drag inside to move the photo or outside to rotate it. The box stays
  upright. Arrow keys move the photo by one pixel, or ten with Shift. Open the gear menu to turn off
  **Auto Center Preview**. To move and rotate the box over a stationary photo, select **Use Classic Mode**
  or press `P` while a crop is in progress.
- The default preview shows pixels retained outside the canvas. A single artboard covering the whole canvas
  resizes to the box when you apply the crop. Before applying, use Undo to step back through individual adjustments.
- With a selection active and the aspect ratio unconstrained, **Selection** appears first in the preset list
  on both the options bar and the Contextual Task Bar. Choose it to fit the crop box to the selection bounds.
  You can adjust the box or undo this step before pressing Enter to apply the crop.
- Choose a ratio or size preset, save your own, or enter W x H x Resolution. You can also draw a line to straighten
  the photo, adjust the shield, fill edges with Content-Aware Fill and choose an overlay from thirds, grid,
  diagonals, triangle, golden ratio and golden spiral.
- If you enter a number outside a field’s range, Imagine warns you and uses the nearest allowed value.
  After conversion, the output can be up to 300,000 pixels per side. If you specify a resolution, it must be
  between 1 and 10,000 pixels per inch. The crop box stays editable if the result falls outside these limits.
- Image size, canvas size, trim, reveal all, rotation and flip of the image or of a layer
- Perspective Crop (`C`). Drag a box or click four corners. Side handles follow the perspective lines and snap to
  the document edges within eight screen pixels. Hold Shift to maintain proportions, Alt to also move the opposite
  edge or Ctrl to reverse snapping. Drag outside the box to rotate it. Press Enter or double-click inside to apply.
- In **Image Size**, use the wheel to zoom from 100% to 800% and drag to pan. The preview resamples
  layers and masks in the background at the document’s bit depth, even for large reductions. It can
  simplify effects that require a large full-frame render and sharpening when scaling up by more than
  64 times. Confirming applies the full calculation. Clear **Resample** to change resolution or print
  size while keeping the pixel count.
  The gear menu has **Scale Styles**, on by default, to resize layer effects with the image.
- **Image Size** and **Canvas Size** support columns. Set the width and the gutter, each in its own unit, under
  **Preferences › Units & Rulers**. By default, two 180-point columns and one 12-point gutter span
  372 pixels at 72 ppi. The estimated size of the flattened image accounts for color mode and bit depth.
- Free transform (scale, rotate, skew, move) of a layer or of the selection, with repeat and arbitrary image rotation.
  Show the reference point from the options bar, then drag it or pick a spot on the grid; `Alt`-drag moves it even
  when hidden. X and Y can be relative to that point.
  Pick Nearest Neighbor, Bilinear, Bicubic, Bicubic Smoother, Bicubic Sharper or Bicubic Automatic (the default) on the
  options bar. 32-bit RGB documents dim the three fixed bicubics.
  Imagine asks before a distortion turns a live shape into a regular path.
  Axis-aligned 8-bit reductions preserve edge opacity. Smooth rotations, skews, distortions and perspective
  transforms keep the image within the bounds of its transformed corners. The preview keeps unlinked layer and
  group masks in place as pixels move underneath, including layer effects, adjustments and clipping masks.
- While you transform a pixel layer or a smart object, W, H, X and Y in the Properties panel follow the box.
  For several layers or a group, they give the bounds of their layers as the box places them.
- With a selection, several chosen layers transform only their selected part; groups, type, shapes and smart objects move
  whole. If the layer mask is targeted, the selection limits the transform to that mask.
- Layers linked to the chosen layers transform with them.
- For selected pixels of a single layer, the transform box is the selection itself. With several or linked layers, it
  surrounds the whole layers, but only the selected pixels move.
- While you transform, smart objects are shown without their filters, which are applied again when you commit.
- In Distort or Perspective, the options bar shows the size and angle of the box, and you can type them.
- In Free Transform and Warp, use the arrows on the options bar to reach settings that don't fit in a narrow window.
- Transform a group to move its layers and linked masks together, including masks on nested groups.
  Move just a child layer to keep its parent’s mask in place. Transforming a group or a shape leaves
  the pixel selection in place. Its outline stays visible throughout Free Transform and Warp.
  When you transform selected pixels, the outline follows them.
- Edit › Transform › Distort and Perspective (Ctrl-drag a corner for free corners)
- In a gradient's task bar, the create button asks for a name before adding the gradient to the presets.
- Edit › Transform › Warp: Bézier grid with splits, 3 × 3 to 5 × 5 grids or a custom one (Custom Grid Size), several
  anchors chosen with Shift-click or a Shift-drag rectangle and moved together, the fifteen warp styles and Cylinder
  (five handles: corners, bend, bottom, wrap), kept as a cylinder in PSD and PSB files. Seven cylinder parameters
  define its shape. Moving a handle or the whole cylinder preserves the file’s orientation and both generic
  distortion settings. Switch from the grid to Scale,
  Rotate, Skew, Distort or Perspective to move the warp with the box. Switching back to Warp, Undo and Redo
  preserve the control points. Enter applies both changes in one step and Escape discards them together.
- If you moved points of a warp, choosing another grid size asks first, then starts from a flat grid.
- In Warp, the arrow keys move the whole grid by one pixel, or ten with Shift, and keep its style.
- Edit › Transform › **Toggle Guides** shows or hides the guide lines of the warp grid. The Settings button on the options bar
  sets their color, opacity, density and visibility.
- A hidden pixel layer or smart object can't be transformed. Show it first.
- On a smart object that is already warped, **Warp** reopens its grid or style instead of adding another one.
  **Reset warp**, in the options bar, flattens the grid; commit to remove the warp.
- While you move, transform, crop, or draw a selection or a shape, a bubble beside the pointer shows the distance, the size
  or the angle. **Preferences › Tools › Show Transformation Values** picks its corner or hides it.
- Transforming a selected part of the Background keeps it the Background: the gap takes the background colour.
- In Edit › Puppet Warp, place pins on the mesh covering the layer’s opaque pixels. Choose Rigid, Normal or
  Distort and adjust Density, Expansion and Pin Depth. Shift-click to select several pins and drag them together.
  The options bar shows the local rotation of an Auto pin. Alt-drag near it to set a fixed angle starting from
  that rotation. Alt-click a pin to remove it. H hides or shows the pins while View › Show › Mesh controls the
  mesh separately. Ctrl+Z undoes a pin edit. Enter applies the whole warp in one step.
  Right-click the mesh to add a pin. Right-click a pin to adjust its depth, restore automatic rotation or
  delete the selected pins. Both menus can select or remove all pins and toggle the mesh.
  Without a selection, linked layer and vector masks follow the layer.
- On the Background, Puppet Warp needs a selection; the Background then becomes a regular layer.
- Puppet Warp's Mode, Density and Expansion go back to their defaults for each warp.
- In Edit › Perspective Warp, draw planes in Layout mode. Drag a square handle to move a corner or a round
  handle to move an edge. Corners snap together and shared edges move with both planes. In Warp mode, drag a
  corner to reshape the image, Shift-click an edge to straighten it or straighten near-vertical and
  near-horizontal edges automatically. Page Up and Page Down cycle through corners. Use the arrow keys to
  move the selected handle by one pixel, or ten with Shift.
  Without a selection, linked layer and vector masks follow the layer.
- Edit › Content-Aware Scale (seam carving, with Amount, an alpha channel or skin tones to protect)
- Edit › Transform › Convert Warp Anchor Point turns a grid point into a corner or a smooth point.
- Warp corner points stay in the Imagine file; a PSD makes them smooth.
- Edit › Toggle Last State switches between two states. It is unavailable after Undo or Redo until the next change.

## Adjustments

- In the fifteen dialogs that have an adjustment layer equivalent, hold **Alt** to turn **Cancel** into
  **Reset**. The dialog stays open. Color Balance clears all three tone ranges and selects Midtones,
  keeping your Preserve Luminosity setting. Gradient Map restores the foreground and background colors,
  the Classic method and 100% smoothness.
- In **Image › Adjustments › Replace Color**, click the image or thumbnail
  to sample a color. **Shift-click** adds a sample and **Alt-click** removes
  one. The cursor shows the active mode. Hold **Ctrl** to switch the thumbnail
  between the image and the mask. Release the key to restore the previous view.
- The Replace Color thumbnail shows the whole document and follows the selection.
- In **Image › Adjustments › HDR Toning**, use the menu next to **Preset**
  to load or save a Photoshop `.hdt` file. Removing a preset from the list
  leaves the file on disk. **Local Adaptation** and **Exposure and Gamma**
  keep separate exposure and gamma values. In Local Adaptation, enable
  **Smoother Edges** to reduce halos. Select a curve point and tick **Corner**
  to create an angle. Results may differ from Photoshop.
- HDR Toning displays the radius in whole pixels and strength to two decimal places. It keeps the full values
  for rendering. In Properties, Vibrance and Saturation show a plus sign for positive values. Hover over either
  field or slider to see its range from −100 to +100.
- In **Color Lookup**, choose **Abstract** or **Device Link** to load an ICC
  or ICM profile. Abstract profiles work in Lab or XYZ using the document’s
  RGB profile, with sRGB as the fallback. Device links must map RGB to RGB.
  You can reuse the ICC file from **File › Export › Color Lookup Tables**.
  The adjustment layer embeds the original profile.
- In **Color Lookup**, choose a 3D `.cube` file. **Data Order** sets how to
  read the three values on each line (RGB by default). **Table Order** sets
  which channel changes fastest (red in BGR, blue in RGB). The default is BGR.
  Adjustment layers keep the original file and both settings.
- In **Match Color**, choose a source, its layer or the merged image, and
  optionally its selection. **Save Statistics…** writes Lab means and standard
  deviations to an Imagine JSON file. With **None** selected, it measures the
  target before the preview. Use **Load Statistics…** to reuse the measurements
  after closing the source. The file contains no image or file path.
- In Shadows/Highlights, use **Save…** and **Load…** to exchange all ten settings as
  a Photoshop `.shh` file, or as JSON with PhotoCraft’s `image.adjustments.shadowsHighlights` command. Select
  **Show More Options**, then **Save as Defaults** to reuse the current settings
  next time, even if you cancel the image adjustment. Hold **Alt** and click
  **Reset** to restore the original values.
- In **Levels**, choose from eight presets to darken, lighten or increase contrast.
  Use the gear menu to load and save Photoshop Levels files (`.alv`). On a single
  channel, Imagine uses the file’s composite settings. Your presets are available
  the next time you open Levels. Removing a preset from the list keeps its file.
- **Channel Mixer** offers six black and white presets for RGB photos. Use the gear
  menu to load and save Photoshop mixes (`.cha`). The file keeps the coefficients
  and constant of each output channel, even in Monochrome mode. Each color mode has
  its own preset list. A mix that uses black ink requires a CMYK document.
- In **Exposure**, use the gear menu to load and save Photoshop presets (`.eap`).
  Imagine keeps the full precision of each value until you edit that field.
  Removing a preset from the list leaves its file on disk.
- In **Selective Color**, use the gear menu to load and save Photoshop presets
  (`.asv`). Each preset keeps the relative or absolute method and the four ink
  values for each of the nine color ranges.
- In **Hue/Saturation**, use the gear menu to load and save Photoshop presets
  (`.ahu`). Each of the six hue ranges keeps its limits and adjustments. Toggle
  **Colorize** to recall the values for either mode. Imagine writes the 100-byte
  version of the format.
- **Black & White** offers twelve presets, including Infrared, Neutral Density
  and the high contrast filters. Use the gear menu to load and save Photoshop
  files (`.blw`). Each preset keeps the six coefficients and the RGB tint color,
  even when **Tint** is off.
- In **Curves**, use the gear menu to load and save PhotoCraft presets (`.pcrv`)
  or Photoshop point curves (`.acv`). ACV files use 2 to 19 points per channel
  with integer coordinates from 0 to 255. Choose PhotoCraft or **Photoshop Pencil Curves**
  (`.amp`) to keep all 256 values of a pencil curve. Opening an AMP file switches to pencil
  mode. Saving point curves as AMP samples each curve at 256 levels.
  Imagine warns when a point curve changes an unavailable channel.
  The preset list keeps the curves you save and load. Deleting a preset from the list leaves
  the file on disk.
- In Curves, select **Show Clipping** and drag the black or white point. You can also hold Alt
  while dragging either point or the black or white input slider in Levels. Clipped shadows appear
  black on white, clipped highlights white on black, and colors indicate clipping in some channels.
  Release the pointer to return to the normal preview.
- Image › Adjustments with live preview: Brightness/Contrast, Levels, Curves, Exposure, Vibrance, Hue/Saturation, Color Balance,
  Black & White, Photo Filter, Channel Mixer, Gradient Map, Selective Color, Shadows/Highlights,
  Color Lookup (.cube, .3dl, .look, built-in looks, LUT folder in Preferences › File Handling), HDR Toning, Match Color, Replace Color, Invert, Posterize, Threshold,
  Desaturate, Equalize (formulas measured on Photoshop, from PhotoCraft); Levels and Curves black, gray and white point
  eyedroppers that sample the image, from the dialog as from the Properties panel; Auto and Auto Color Correction
  Options (algorithm, including Find Dark & Light Colors and Enhance Brightness and Contrast; snap neutral midtones, target colors and clipping); Black & White Auto; Replace Color with
  Add/Subtract from Sample and Localized Color Clusters; Curves pencil mode (draw, Shift for straight segments,
  Smooth, back to points); Tab / Shift+Tab hide the panels; shape layer strokes (color, width, solid/dashed/dotted, inside/center/outside, caps
  and corners); Gradient Editor (presets, smoothness, color and opacity
  stops, midpoints) and the Perceptual, Linear, Classic and Smooth interpolation methods, for the Gradient tool,
  Gradient Map, gradient fill layers and Gradient Overlay
- In Hue/Saturation, select a colour family or sample a colour on the image with the eyedropper.
  Shift expands the range and Alt narrows it. The inner handles delimit the full effect and the outer
  ones adjust its falloff. Drag the middle to move the entire range. Left and Right move it by 1°
  or 10° with Shift. Double-click to restore the family's default bounds. The same controls are
  available in Properties. Imagine presets increase or reduce saturation or apply sepia or cyanotype toning.
- In **Levels** and **Curves**, click **Options…** or **Alt-click Auto** to set
  the target colors and clipping percentages for shadows and highlights.
  Select **Save as Defaults** to reuse them in the **Image** menu.
  **Auto Tone** stretches each channel separately. **Auto Contrast** uses the
  same black and white points for every channel. Only **Auto Color** also
  uses the saved **Snap Neutral Midtones** setting.
- Auto Tone, Auto Contrast and Auto Color; Merge Visible; Select › All Layers, Deselect Layers (also by clicking the empty
  space of the Layers panel or the pasteboard with the Move tool: no layer is active, new layers go to the top)

## Filters and plug-ins

- **Filter › Noise › Reduce Noise** shows the preview to the left of the settings. Drag it to inspect another area.
  Uncheck Preview to compare with the original. Advanced mode lets you set Strength and Preserve
  Details separately for red, green and blue before the global settings are applied. Load and
  Save a Copy use JSON presets.

- Filter menu with live preview (rules from PhotoCraft): Average, Blur, Blur More, Box, Gaussian, Motion,
  Radial, Surface, Smart, Shape and Lens Blur; Blur Gallery (Field, Iris, Tilt-Shift, Path, Spin); Add Noise, Despeckle, Dust & Scratches, Median, Reduce Noise; Sharpen, Sharpen More,
  Sharpen Edges, Unsharp Mask, Smart Sharpen; Twirl, Pinch, Spherize, Ripple, Wave, Polar Coordinates, Displace, Shear,
  ZigZag; Facet, Fragment, Mosaic, Color Halftone, Crystallize, Mezzotint, Pointillize; Clouds, Difference
  Clouds, Fibers, Lens Flare, Lighting Effects; Diffuse, Emboss, Find Edges, Solarize, Tiles, Trace Contour, Wind, Oil Paint, Extrude; High Pass, Minimum, Maximum,
  Offset, Custom, HSB/HSL, Color to Alpha (removes a color and leaves transparency), Relight; De-Interlace, NTSC Colors; Last Filter (Ctrl+Alt+F)
- Filter dialogs also show the result in a preview pane. Drag to pan, click to center, or double-click to see
  the whole image. In most filters, clicking the image centers the pane there. Hold down the Preview checkbox
  to see the image without the filter.
- On large images the preview keeps up with the slider: the visible part is computed first, at the displayed
  resolution, then the whole image once you stop.
- The same goes for Displace, filter layers, smart filters and the Filter Gallery. During the drag the image may be an
  approximation at the displayed resolution; at rest it is the one OK gives.
- A filter layer below other layers or inside a group, and a smart filter followed by others, are also shown during the
  drag. OK waits until the full image is ready, then keeps it as is.
- On a large document, a smart filter applied without a dialog, its eye and its opacity are computed without blocking the
  interface. The previous image stays on screen until the result is ready; a click or a key waits for it.
- Painting on the filter mask does not run the filters again: the image follows the stroke, with every painting and retouching tool. With a very large brush, it is
  updated when you release the button.
- **Filter › Other › Frequency Separation** splits the active layer into two layers grouped above it: **Low Frequency**
  (tone and color) and **High Frequency** (texture and detail, in Linear Light). Together they give the image back; the
  original stays untouched below. The preview shows both side by side: drag on the image to set the radius, or with the
  middle button to pan. The Median and Bilateral methods keep edges sharp. Even out skin tone on the low layer and heal
  blemishes on the high one, with the Healing Brush or Clone Stamp set to Current Layer. Ctrl+Alt+H switches between the
  two layers. RGB and Grayscale documents, in 8, 16 or 32 bits.
- In **Filter › Other › Custom**, load or save a 5 × 5 grid of weights, its scale and offset as a
  Photoshop `.acf` file. Load updates the preview. Save writes the file without applying the filter.
  Cancel restores the original image.
- In Wind, **Stagger** shifts parts of rows. With a selection, pixels stay within its bounds.
- In CMYK, **Clouds** blends the inks of the foreground and background colors directly.
- In Lens Flare, click the thumbnail to position the flare. On a Smart Object, the center follows the
  bounds of the content when you move or resize it.
  In PSD and PSB files, the center, brightness and lens type remain editable.
- Shape Blur offers Circle, Ring, Square, Diamond, Triangle, Hexagon, Star, Heart and Cross.
  Choose Custom Shape to browse the library. The blur preserves the drawing’s orientation, holes
  and antialiased edges. Smart Filters and recorded actions keep a copy of the selected path.
  Renaming or deleting the shape in the library leaves the result intact.
- In Filter › Render › Lighting Effects, combine up to 16 lights. Click a numbered source to set
  its color and intensity. Drag a spotlight or its target, or place them exactly with the X and Y fields, then drag the squares to adjust the cone.
  Drag the circle around a point light to set its radius. To aim an infinite light, drag it around
  the center. Move it toward the center to raise it. Surface and texture settings apply to all lights.
  Clear White Is High to invert the texture relief. On a Smart Object, double-click the filter to edit
  the lights again. Save your settings as a preset and choose the color of the ambient light.
- The first item in the **Filter** menu shows the name of the last filter you applied.
  Click it or press **Ctrl + Alt + F** to repeat the effect. A type layer is then rasterized
  in the same history step. To edit its settings,
  open the menu and hold **Alt**. If an ellipsis appears after the name, click
  to reopen the filter with its last confirmed settings. On a Smart Object, clicking
  OK adds a filter. Cancel leaves the previous filter and its settings intact.
- In Fibers, Alt + Reset returns to the opening values and pattern. Color Halftone angles run from −360 to 360 degrees.
- In Gaussian Blur, Median, High Pass, Minimum, Maximum, Offset, Reduce Noise, Twirl, Spherize, Ripple, Shear, Polar Coordinates,
  Trace Contour, Mezzotint and HSB/HSL, Alt + **Reset** returns to the opening values.
- In **Filter › Pixelate › Color Halftone**, choose a maximum radius of 4 to 127 pixels
  and set the screen angle for each channel. In CMYK, the fourth angle affects only
  the black plate. On a mask or a grayscale image, only the first angle is active.
  The filter preserves transparency.
- In **Filter › Distort › Wave**, adjust the horizontal and vertical scales from 1 to 100%.
  At 50%, the pixels move half as far along that axis. The wavelength stays the same.
  Choose **Randomize** to generate another pattern.
- In **Filter › Sharpen › Smart Sharpen**, open **Remove**. Choose **Gaussian Blur**
  for general sharpening, **Lens Blur** for narrower halos, or **Motion Blur** to
  correct blur along a direction. For Motion Blur, enter an angle or drag the dial.
  Arrow keys move the dial one degree at a time. Page Up and Page Down use 45° steps.
  Expand **Shadows/Highlights** to adjust the effect by brightness.
  Increase **Fade Amount** to reduce sharpening in shadows or highlights. Increase
  **Tonal Width** to include more midtones. **Radius** controls the area used to estimate
  local brightness. Leave both fade amounts at zero to sharpen all tones equally.
  Actions, filter layers and Smart Filters retain all six settings.
- In **Filter › Blur › Radial Blur**, the **Blur Center** box shows the paths for Spin or Zoom.
  Change Amount to adjust their length. Click or drag inside the box to place the center.
  Use the arrow keys to fine-tune its position and **Home** to recenter it.
  Actions and Smart Filters remember the center. It moves with the Smart Object and remains
  editable when you reopen a PSD or PSB file.
- In Path Blur, drag on the image to add a path. Drag its line to move it; Shift-click adds a point.
  Each path has its own speed and taper.
  Clear **Centered Blur** to leave the trail on one side. Select **Edit Blur Shapes** to set the speed and direction at each end with the red arrows. The point in the middle of an arrow bends it.
- In Blur Gallery, check the effects to combine and select one to edit it directly on the image.
  Arrow keys move the pin by 1 pixel (10 with Shift). You can still zoom and pan the view. Click
  to add up to 64 pins each for Field, Iris and Spin Blur. Drag a pin to move it or turn its ring to
  change its blur. On an iris, drag the inner dots to adjust feathering and the square to adjust roundness.
  In Tilt-Shift, drag the solid lines to change the focus area, the dashed lines to adjust the transition
  and the dots to rotate the band. With an active selection, the controls are relative to its bounds.
  View › Show › Edit Pins hides or shows the controls on the image. Recorded actions and Last Filter
  retain the full set of pins. Each new Field, Iris, Tilt-Shift or Spin Blur starts with the shape and
  strength of its last selected pin. On a Smart Object, the pins follow the bounds of the unfiltered content.
  Double-click the Smart Filter in Layers to edit them again, even after reopening an Imagine file.
  The Effects tab brightens and colors the lights in blurred areas (Light Bokeh, Bokeh Color, Light Range). The Noise tab gives grain back to what the blur smoothed.
  In Spin Blur, Alt + drag the center to place the rotation point. The Motion Effects tab splits path and spin blurs into flash exposures. Noise can be grain, Gaussian or uniform.
- In Lens Blur, choose Transparency, Layer Mask or an alpha channel as the depth map. Click the canvas
  to set Blur Focal Distance from that source. Invert also affects the sampled distance. Faster can
  reduce the preview of images above five megapixels when zoomed out. More Accurate and OK always
  use full resolution.
- In Displace, set the horizontal and vertical scales, map fit and edge handling first. Click OK to
  choose a displacement map file, including PSD and PSB files up to 512 MB. Alternatively, select
  an open document as the map to preview changes on the canvas. Last Filter keeps a copy of the map.
  Hold **Alt** and click **Displace…** at the top of the Filter menu to edit the settings
  using **Previous Map**, even after closing the source. You can also choose another map.
  Canceling keeps the last map you applied.
- The Displace map can also come from the document: a layer, a group or Everything Below the Layer, at the end of the Map
  Source list. It covers the canvas at the document’s bit depth: red shifts horizontally, green vertically, and
  transparent areas shift nothing. The chosen layer can stay hidden. A Smart Object keeps the link: the
  effect follows that layer while you move, paint or transform it, and takes its exact value on release. If the layer is deleted, the last map stays. A choice that would make the object depend on
  itself is disabled. Only the `.imagine` format keeps the link: a PSD gets the frozen map, with a warning. On the
  command line, use `mapLayer` (ID or name) or `mapBelow`.
  On a Smart Object, the Imagine file includes the map. Double-click Displace and keep Embedded Map
  selected to adjust the effect, or choose another map. Embedding uses two 8-bit channels and accepts
  up to 16,777,216 pixels.
  Imagine can also read, edit and save maps embedded in PSD and PSB files.
  For a missing or external map, double-click Displace and select a replacement. Imagine keeps the
  original reference until you confirm the replacement.
- The Filter Gallery covers the Imagine window. `Ctrl+Z` and `Ctrl+Shift+Z` act on its stack, Move Up and Move Down reorder
  the effects.
- Filter Gallery: the 47 filters of Photoshop's gallery (Artistic, Brush Strokes, Distort, Sketch, Stylize,
  Texture) stacked as effect layers (eye, new, delete, drag to reorder), with thumbnails and a zoomable preview;
  also as a smart filter.
  To access individual effects from the **Filter** menu, open **Preferences › Plugins** and
  enable **Show all Filter Gallery groups and names**. Each entry opens one effect with its
  last settings. The **Filter Gallery…** command remembers its own stack separately.
  Imagine reads and writes all 47 effects in PSD and PSB files, including settings, shared colors,
  order and visibility. Effects remain editable with Photoshop’s short codes and long names,
  including all four directions in Graphic Pen and Sprayed Strokes. If a setting is unknown
  or appears twice, Imagine keeps the entire stack intact and read-only.
  In Texturizer, Underpainting, Rough Pastels, Conté Crayon and Glass, **Load Texture…** uses
  an image, including a PSD or PSB, as a height map. Imagine embeds a grayscale copy in each
  effect layer and treats transparency as middle gray. Images over 512 px on the longest side
  are scaled down proportionally. You can move the original file after loading it.
  Scaling up preserves the gray values at the ends of each row and column. Scaling down
  averages the gray values according to the area they cover.
  In Glass, lighter grays in the texture produce thicker glass. Invert swaps
  peaks and valleys. Smoothness softens both the surface and the resulting shifts.
  Even at zero Distortion, a steep slope can shift the image by one or two pixels.
  Hide the effect to see the original.
  If a PSD or PSB from Photoshop for Windows references an external texture, Imagine keeps
  the link and preview without opening the file. Double-click the Smart Filter in the Layers
  panel and select a copy of each requested texture. Confirm the gallery to replace the links
  with embedded copies. Cancel to keep the links.
  In PSD and PSB files, Imagine stores the copy in an extension. If Photoshop recalculates
  the Smart Filter, it uses the last built-in texture you selected. Its name appears below
  the load button. To preserve the exact appearance in Photoshop, apply the filter to a pixel layer.
  In Chrome, Detail controls the sharpness of the reflected surface. Smoothness softens changes
  in reflection direction, including at the edges of the document. Halftone Pattern aligns dots
  and lines to the document and places concentric circles at its center. Contrast uses the
  histogram of the entire pattern after smoothing. At 50, a pattern with multiple tones uses
  only the foreground and background colors.
  Charcoal and Colored Pencil apply pigment along diagonals and leave the paper visible in flat areas.
  In Charcoal, Light/Dark Balance shifts the black point and Detail sets the range of grays between
  the two colors. In Colored Pencil, Paper Brightness ranges from black to white. At zero pressure,
  only the paper remains visible. In 16-bit and 32-bit documents, both filters preserve shades
  between 8-bit values when blending and sharpening the strokes.
  Stamp reinforces the shadow side of edges and removes
  isolated dots. Smoothing rounds the marks before applying the foreground and background colors.
  In Note Paper, Image Balance divides the image between the foreground and background hues.
  Relief emphasizes changes in the height of the paper and its grain. With Graininess at zero,
  it brings out horizontal edges. Grain stays in place between preview and final rendering,
  but its position may differ from Photoshop.
  Reticulation uses Foreground Level and Background Level to set shadow and highlight cutoffs.
  At zero density, it removes isolated specks before measuring the cutoffs across the image,
  then sharpens the edges. Higher density changes ink coverage and grain contrast.
  Grains stay in place between preview and final rendering. Their positions can differ from Photoshop’s.
  Photocopy fills flat areas with the background color and draws edges in the foreground color.
  In Poster Edges, posterization adjusts the number of tones while preserving hue.
  Edge intensity controls the proportion of edges that turn black.
  Accented Edges darkens edges below 25 and lightens them above 25. At 25, median smoothing
  still applies. Crosshatch builds up to three passes of diagonal strokes. Palette Knife uses
  the most frequent local brightness value. Stroke size also controls the area used to blend colors.
  Cutout traces each tonal threshold to form areas of flat color. Intersections of fine
  lines and some textures can still differ from Photoshop.
  In Dry Brush, Brush Size sets the area used to decide whether a stroke is light or dark.
  Increasing Brush Detail preserves smaller features. Higher Texture settings increase stroke
  contrast by drawing on the lightest and darkest colors nearby.
  In Paint Daubs, Brush Size controls how far light tones spread. Sharpness strengthens their
  edges before the brush applies its finishing stroke. Sparkle narrows these light areas before
  emphasizing highlights. Paint Daubs brush size and both Reticulation levels remain editable
  in Photoshop after PSD or PSB export. Imagine also reads these settings from its older files.
  Glass moves whole pixels. Invert can change both the direction and the distance
  of the shift, especially in Blocks. Sampling beyond the right or bottom edge reflects
  back into the image. Imagine generates all four surfaces, so individual grains can
  fall in different places than in Photoshop.
  Stained Glass uses the foreground color for the leading between panes and around the frame.
  Light Intensity brightens the center of the document, including black areas. Each pane samples
  one point in the image. Above size 40, the document area determines the number of panes.
  Large panes can differ considerably in color from Photoshop because
  the sampling points fall in different places.
  In Diffuse Glow, bright tones spread the background color into nearby areas. Increase
  Clear Amount to restrict the glow to brighter highlights. Graininess adds noise to the
  mask after the light has spread. Colors hidden in transparent pixels do not glow into their neighbors.
  In Film Grain, Highlight Area selects which tones to brighten based on the image.
  Intensity controls the amount of brightening. Grain changes brightness without moving
  the thresholds. Set Grain to zero to keep just the highlight adjustment.
  Chalk & Charcoal sets both ranges from the distribution of tones in the document. Chalk
  and charcoal strokes follow opposite diagonals. Charcoal covers the chalk where the ranges
  overlap. The paper between the strokes stays gray even when you draw in color.
  Mosaic Tiles keeps the hue of the image in the grout. Lighten Grout has the strongest
  effect on light tones. The relief also brings out details inside each tile. Grout lines
  can fall in different places than in Photoshop.
  Patchwork fills each square with the average color of the area it covers. Square Size sets
  the side length from 5 to 15 pixels. Relief increases the contrast between the two sides
  of each seam. The grid stays in place as you pan the preview.
  In Angled Strokes, Direction Balance assigns rising and falling strokes according to image
  tones. Sharpness then accentuates the result. Glowing Edges applies a median filter to each
  channel and highlights local differences using the selected edge width and brightness.
  Watercolor starts with Dry Brush colors. Brush Detail and Texture control how much color
  the brush deposits. Each step of Shadow Intensity raises the black point by eight percentiles.
  Fresco emphasizes edges while retaining the original hue and saturation at each pixel.
  Both filters set contrast across the entire image, even without pure black or white.
  Texturizer, Conté Crayon, Underpainting and Rough Pastels share four textures. Lighting
  brings out the threads in canvas and burlap, the mortar between bricks or the grain of
  sandstone. The last ten Relief settings deepen shadows and brighten highlights in increasingly
  large steps. Imagine generates its own patterns, so the threads and grain can appear in
  different positions than in Photoshop.
  Rough Pastels lays diagonal strokes on one side of the surface relief. Stroke Length
  controls how far the pigment spreads. Stroke Detail increases the contrast between
  the two sides of each stroke. Zero relief leaves the image unchanged. In 16-bit and
  32-bit images, the strokes retain intermediate shades.
  In 8-bit RGB, Underpainting picks the most frequent tone under the brush.
  Texture Coverage controls the area used to compare that tone with its surroundings.
  The farther it falls from the local average, the more paper shows through. Solid colors
  stay flat.
  Plastic Wrap centers the reflection on the document and bends it as tones change.
  Smoothness softens the reflection before Highlight Strength sets its opacity.
  In Neon Glow, a negative size inverts the tones. The glow spreads between the foreground and
  background colors. PSD and PSB files retain a separate glow color for each effect in the stack.
  Ink Outlines, Dark Strokes and Sumi-e calculate contrast across the entire image.
  In Ink Outlines, strokes switch diagonals as the contrast between nearby pixels changes.
  The dark and light intensity settings apply after edge sharpening.
  In Sumi-e, pressure darkens the shadow side of edges before the brush returns along the
  opposite diagonal. Stroke width controls the spread of the ink. At zero pressure, changing
  the width has no effect. Conté Crayon lays down two colors on gray paper. The foreground
  and background levels each respond to the relief of the paper. The foreground pigment
  covers some of the background color. At zero relief, the paper texture has no effect.
  All eight light directions in Plaster and Bas Relief account for position within the document.
  In Plaster, smoothing changes the silhouette and light follows its beveled edge.
  In Bas Relief, Detail controls how finely the surface follows changes in tone and
  Smoothness softens the lighting.
  On small images, the lighting spans at least 256 pixels along each axis.
  Imagine also reads the Bas Relief light direction in older PSD and PSB files created with Imagine.
  After you edit a smart filter, the result may differ from Photoshop, especially in fine textures
  and along high-contrast edges.
  Cutout traces outlines at each tonal threshold, then fills each shape with its average
  color. Higher Edge Simplicity spaces vertices farther apart and removes small outlines.
  Higher Edge Fidelity retains more corners.
- The Filter Gallery opens in 8-bit RGB and Grayscale, or on a mask. Elsewhere, turn on the gallery groups in
  Preferences to open a single effect from the Filter menu. A recorded action also plays a single effect in these modes.
- In PSD and PSB files, Invert, Levels, Curves and Hue/Saturation stay editable and are recalculated
  when the object's contents change. Shadows/Highlights also retains custom settings, including
  radii, color correction and clipping.
- If Imagine cannot interpret a PSD Smart Filter, the Imagine file keeps its data for the next PSD
  export. The effect itself remains read-only.
- Filter › Liquify (`Ctrl+Shift+X`), in a workspace covering the window: Forward Warp, Reconstruct, Smooth, Twirl Clockwise and Counterclockwise, Pucker, Bloat, Push Left, Freeze Mask (brush or lasso, `L`) and Thaw Mask, mask options, mesh display, save and load, backdrop (PhotoCraft's algorithms).
  `P` toggles the preview, `[` and `]` change the size, Esc during a stroke only cancels that stroke
- Filter › Adaptive Wide Angle (`Alt+Shift+Ctrl+A`): drag constraints on the image (Shift for horizontal or vertical) and
  the lines a fisheye, wide-angle or spherical lens bends come out straight; focal length from the file's EXIF, scale,
  constraint list, undo inside the workspace
- Filter › RAW Develop Filter (`Ctrl+Shift+A`): PhotoCraft's Camera Raw develop on the layer — Light (Auto), Color,
  Effects (texture, clarity, dehaze, vignette, grain), Curve, Color Mixer, Color Grading, Detail (sharpening, noise
  reduction) and Calibration, with a live preview and histogram, Before, undo, and Camera Raw `.xmp` settings files.
  Zoom and pan stay in place when comparing Before and After. At 100%, detail renders in the background up to
  64 megapixels. Drag the five histogram zones to change light settings. The triangles show clipped shadows in
  blue and highlights in red. Right-click for RGB or Lab readouts, the vectorscope and a floating histogram.
- Filter › Vanishing Point (`Ctrl+Alt+V`): draw perspective planes (blue, yellow or red grid), tear perpendicular
  planes off their edges, paste the clipboard image onto a plane in its true proportions, clone in perspective with the
  Stamp tool, result on the layer or on a new layer
- Vanishing Point: with a selection, only its pixels change, in the preview too.
- **Lens Correction** is unavailable in 32-bit RGB, CMYK, Lab and Multichannel documents.
  Existing Lens Correction Smart Filters still render. Batch processing skips incompatible files
  and lists them in its report.
- Filter › Lens Correction (`Ctrl+Shift+R`): Remove Distortion, Straighten, Move Grid tools; distortion, chromatic aberration, vignette, perspective, angle, scale, auto scale, edge modes, generic lens profiles (PhotoCraft's model).
  EXIF metadata supplies the camera and lens names. Imagine selects a generic profile by 35 mm equivalent
  focal length, falling back to the actual focal length. Choose Lens Profile loads rectilinear or fisheye
  `.lcp` profiles. Select multiple files to compare them. Filter your 16 most recent local profiles by
  camera make, model and lens. Imagine uses focal length, aperture and subject distance when the profile
  and EXIF metadata provide them. **Search Online** downloads the [Lensfun](https://lensfun.github.io/)
  catalog from GitHub. Search by manufacturer, lens, or mount on your computer. Photos and EXIF data
  stay local. The catalog of rectilinear profiles works offline after the first download.
  Use **Refresh Catalog** to check for updates. Under Custom, use the dial or keyboard to adjust the angle.
  The Settings menu saves and loads JSON presets with LCP or Lensfun data, recalculated for each photo.
  On a Smart Object, double-click the filter to edit it. Actions and Imagine files keep a copy
  of the profile so you can still use it after moving the LCP file.
- Filter › Render › Flame, Picture Frame and Tree (PhotoCraft's renderers), with the same zoomable preview as other filters
- A plug-in folder or profile on a dead network share no longer blocks the window; it loads as soon as it answers.
- WebAssembly filter plug-ins, with PhotoCraft's interface (ABI v1: the same `.wasm` works in both), run in a
  sandbox (WAMR interpreter: no imports, instruction, memory and time budgets): Filter › Plug-ins, Plugins ›
  Manage Plugins… (install, enable, uninstall), dialog generated from the manifest with a zoomable before/after preview, Edit › Preferences ›
  Plug-ins › Additional Plug-ins Folder. See [docs/plugins.md](plugins.md)
- Filter Factory filters: the formulas of `.8bf` filters made by Adobe's Filter Factory (never their code) and of
  `.afs` settings files, interpreted as in Filter Factory 3.0.4; one Filter submenu per category, as in Photoshop.
  See [docs/plugins.md](plugins.md#filter-factory-filters)
- The [beauty retouch plug-in](../examples/plugins/beauty-retouch-c) evens out skin tone, local redness and shine on a separate layer: fine, medium and large smoothing, adjustable skin mask that can be displayed.
  The **Lissage** (smoothing), **Teint** (skin tone) and **Masque** (mask) tabs share the **Affichage** (view) setting. Choose between four presets, **Naturel**, **Gros plan**, **Rougeurs** and **Brillances**.

## Type

- In the Layers panel, drag an effect, or the fx icon for all effects, to another layer. Alt copies them.
- Drag a Smart Filter to change its order, or drop it on another Smart Object.
- Ctrl-click New Layer to create the layer below the active one. Ctrl+Alt+Shift+N creates it without a dialog.
- Click a layer's lock icon to remove its locks.
- In Properties, a layer's width, height and position accept a percentage.
- Shift + right-click the image with a painting tool to list its blend modes or tonal range, and Edit Brush. With the Eraser in Block mode, a right-click lists its three modes.
- Alt + right-drag: Preferences › Tools sets whether vertical movement changes the hardness, the opacity or nothing.
- Toolbar: each slot keeps its last tool between sessions; Alt-click takes the next one. The "…" button selects the last extra tool; right-click it for the list.
- View › Show: items the document does not contain are greyed.
- Save a Copy lists only the file types that take the document's mode and depth.
- Exports start in the folder of the last successful one; each document remembers its save folder during the session.
- Export As: ten sizes at most, remembered; several sizes never replace a file in the folder.
- Fit Image: 0 leaves a side free.
- Lens Correction batch: an 8-bit grayscale image is written as RGB.
- Save As, Save a Copy and image assets keep the extension as typed ("Foo.PNG").
- Opening a file that is already open shows its tab. File › Open As opens a second copy.
- Text: two clicks select the word, three the line, four the paragraph, five all the text.
- Double-clicking a text with another tool opens it for editing; the previous tool comes back when the edit is committed or cancelled.
- The transform fields X, Y, W and H and the guide dialogs accept a unit ("2 cm", "1 in", "300 px"); the guide dialogs also accept a percentage of the image.
- Ctrl moves a guide with the tools that Ctrl turns into the Move tool, not with the pen, shape, crop or slice tools.
- Hiding extras also hides the Move tool's transform controls.
- The crop frame snaps by its edges and centre; a distorted corner snaps to guides.
- Shift keeps an anchor point on 45°.
- The ruler follows the image when you rotate, flip or crop it, or change the canvas size. **Image Size** and **Straighten** clear it; Undo brings it back.
- Move tool: an arrow key moves the layer by one screen pixel, which is 2 image pixels at 50%. Shift + arrow always moves it by 10 pixels.
- Ctrl + right-click on the image lists the layers under the pointer, with every tool.
- In an adjustment or filter dialog, the zoom, **Proof Colors** and **Gamut Warning** shortcuts act on the image.
- Lens Correction batches: a 16-bit RGB or grayscale image stays in 16 bits (except as JPEG).
- Keyboard Shortcuts: a key already in use waits to be accepted, and the dialog names the command that will lose it.
- Summarize lists modifiers as Alt, Shift, Ctrl.
- Batch: with Override Action "Open" Commands, only an Open step of the action opens the files; changing Source resets its options.
- Create Droplet no longer offers the previous file; its error log cannot replace it.
- File Info is titled with the document name, without its extension.
- Workspace preferences have tooltips.
- A justified line can tighten to the minimum spacing of the **Justification** dialog to fit one more word, and stretch up to the maximum word spacing, then letter spacing.
- Options bar: in a field, Enter commits and Escape puts back the previous value; both return to the canvas. With the Brush, Enter on the canvas goes to the Opacity field.
- Mixer Brush: airbrush, tip angle and pressure for size in the options bar.
- Rotate View: a dial sets the angle with the mouse.
- With the Color Picker open, click or drag on the image or beside it to sample a color.
- Paint Bucket: Shift-click beside the image to give the pasteboard the foreground color.
- New Tool Preset with the Brush first offers a brush preset.
- **Select and Mask** starts from the selection when there is one, even if a layer mask is targeted.
- **Merge Visible**, without a background, keeps the name and place of the active layer.
- **Grayscale** uses the dither option of **Color Settings** for the tones an 8-bit RGB document loses.
- While text is being typed, the **Image** menu only keeps **Canvas Size**.
- The frame commands of **video layers** are greyed while they have nothing to do.
- **Free Transform**: the moved box and its scale handles snap to guides, the grid, layers and the document edges; hold Ctrl to prevent it. Right-click W or H to choose their unit; X and Y follow the ruler unit.
- **Skew**: a corner slides along a single edge; with Alt, the opposite corner moves the other way.
- **Guides**: the dialogs use the ruler unit. New Guide Layout can apply to the selected artboards.
- **Fixed Size marquees**: type a length with its unit, such as "2 cm".
- **Space while drawing**: moves the whole box, which snaps by its edges and centre.
- **Navigation**: Page Up and Page Down scroll by one screen (Ctrl: sideways; Shift: 10 points); Home and End go to the corners of the image. Shift with the wheel, when it zooms, goes to the next zoom stop; Ctrl+Shift with the wheel scrolls one page sideways.
- **Paths**: drag a row onto a button at the bottom of the panel to load the path as a selection, copy it or delete it.
- **Type**: clicking a row in the Layers panel commits the text being typed.
- **Saving**: changing only the selection no longer marks the document as modified.
- Without a selection, Edit › Fill also covers the layer's pixels outside the canvas. On an artboard, the fill stops at its edge, scripted patterns included.
- Filling with History also restores the transparency of the source: where it was empty, the layer is erased.
- While the Fill dialog is open, the Eyedropper is shown and a click in the image picks the color; the chosen tool returns when the dialog closes.
- Layers panel: with Ctrl held, the pointer becomes a hand over a thumbnail that loads as a selection, with +, − or × depending on Shift and Alt.
- A new fill layer opens the Properties panel.
- Layer Comps panel: double-clicking the name renames it in place; double-clicking beside it opens the options.
- Patch tool: right-click inside the selection to repair it with the pattern, or to use it as source or destination.
- Magic Wand: right-click for the sample sizes, the selection modes, **Grow** and **Similar**.
- **View > New Guide** takes arithmetic, for example `100% / 3`, `100% - 50px` or `1in + 2`. A number without a unit that is added or subtracted takes the unit of the first one.
- Brush and Pencil: hold the key to the left of 1 to erase with the tool's own tip.
- Brushes panel: drag brushes and folders to arrange them; several selected brushes move together.
- Toolbar: double-click a slot to open its list of tools.
- Tool preset picker: a click applies a preset and keeps the picker open, a double-click closes it; the arrow keys step through the presets and a right-click opens the row's menu.
- Options bar: drag the angle sign to turn the brush tip.
- Color Picker: Only Web Colors is remembered, and the field shows only those colors.
- Define Brush Preset follows the document's RGB profile.
- Actions: Open is recorded with its file and is read from and written to .atn; Last Filter is recorded as the filter it repeats; renaming an action updates the actions that call it.
- Batch: with Override Action "Open" Commands, the file opens at the Open step; with Override Action "Save As" Commands, the picture written is the one at the save step, and nothing is written without that step. A droplet carries the actions it calls.
- Resolution is read from JPEG, PNG and WebP metadata, and kept in WebP and CMYK JPEG files.
- A grayscale WebP keeps its tones; DPX and Cineon warn when bits are lost.
- Color Settings and Proof Setup can load an ICC profile.
- An extension added to a file name no longer replaces a file without asking.
- A submenu with no available command is dimmed.
- In Multichannel, eleven more filters run on every ink, as do Auto Tone and Auto Contrast.
- **Emboss** takes an angle from −360 to 360. **Average** averages the inks in CMYK and the channels in Lab.
- **Lens Correction** processes the whole pixel layer, even with a selection.
- **Styles**: a style without effects shows a white swatch crossed in red; the default style puts the blending back to normal.
- An **SVG** sized in inches, centimetres, millimetres, points or picas opens at that size, at 72 pixels per inch.
- **Save Selection** lists the existing channels, then New. **Load Selection** opens on the Quick Mask while it is on.
- **Ruler zero point**: drag the corner of the rulers. Rulers, grid and the Info panel count from it. Shift snaps it to the ticks, Ctrl
  suspends snapping, and a double-click on the corner puts it back at the top left. The document keeps it.
- **Pixel grid**: Preferences › Tools › "Snap Vector Tools and Transforms to Pixel Grid" (on by default) puts Pen and Line points, drawn
  shapes and the transform of a shape or path on whole pixels.
- **Recent fonts**: the fonts chosen last come at the top of the font menu. Preferences › Type sets how many (10 by default).
- **Font search**: type a few letters of the family and the style (`bold deja`), in any order.
  The list shows every style found; **Enter** takes the first one.
- **Free Transform**: smart guides show what the box or the handle snaps to.
- **Guide layout**: a value in % is taken from each chosen artboard.
- **Perspective Crop**: while drawing the frame, Shift makes a square and Alt draws from the centre.
- **History**: drag a state or a snapshot onto the trash to delete it.
- **Zoom**: with the wheel or a pinch outside the image, the image stays in view.
- **Color Picker**: opened from a dialog, it shows the color being tried there; Cancel brings the former one back. A hex code can be pasted
  with or without #.
- **Import Brushes** also takes an image: its dark parts become a tip named after the file.
- **Keyboard Shortcuts**, Tools: the brush size, hardness and preset keys can be changed.
- **Tool Presets** panel: columns when it is wide; Text Only, Small List or Large List.
- **Convert to Profile** asks whether to rasterize smart objects when one is visible at the top level and Flatten Image is off. A
  replayed action never asks.
- **Hide Altered Video** empties a video layer without footage; its paint returns when shown again.
- Deleting a layer comp asks for confirmation; **Don't show again** skips the question next time.
- An unreadable actions or presets file is never overwritten: the original is kept in the `Unreadable` folder of Imagine's data, and
  a message says so.
- A photo's EXIF and GPS data stays in the JPEG, PNG, WebP, TIFF, JPEG XL, JPEG 2000, AVIF, PSD and `.imagine` files you save.
  **Save for Web** writes it only with All metadata.
- **Preferences › File Handling** sets a lower- or upper-case file extension.
- **Image Size**: with resampling on, changing the resolution keeps the print size when the unit is physical.
- A batch that writes its files skips Export As steps.
- Layer Style: on the Drop Shadow, Inner Shadow, Satin and Gradient Overlay pages, dragging on the image moves the effect. Reset
  Alignment puts the gradient back in place.
- Layers panel: a hidden layer shows an empty box instead of the eye; the padlock is filled when everything is locked and outlined
  otherwise; a shape layer has a badge on its thumbnail.
- A layer dragged from one artboard to another in the panel keeps its position relative to the artboard.
- Duplicating several layers puts each copy above its original, even in different groups.
- The Move tool takes the mask's density and feather into account when picking a layer on the image.
- Curves: Ctrl+click on the image adds a point to the curve at the clicked value.
- An adjustment chosen with Alt opens with the values of its last OK, until Imagine is closed.
- Polygonal Lasso: an outline that leaves the image keeps its outside part. It shows again when you move the selection.
- Perspective Crop: from the second clicked corner, the frame follows the pointer with its grid.
- Pen: **Undo** after the end of a path gives it back to the Pen, which carries it on. Further undos take its points one by one.
- Shape tools in **Path** mode: **Make: Selection…**, **Mask** or **Shape** from the path.
- A guide keeps the color set in the preferences when it was created.
- A click with a Type Mask tool on a type layer edits that text. With Shift, it starts a mask.
- **Content-Aware Scale** opens with its last settings, until Imagine is closed.
- **Lens Flare**, **Fibers** and **Shear** reopen with the center, pattern and curve of the last run.
- **Flame** steps in `.atn` files are read and can be played.
- **Vibrance**: Reset first returns to the settings you started from, then to the defaults.
- A new spot channel goes before the alpha channels and becomes the active channel.
- **Search**, with an empty field, lists the last eight commands used.
- **File Info** has editable Audio and Video pages. A wrong value blocks OK.
- **Image › Duplicate**: Duplicate Merged Layers Only keeps transparency. With Alt, the copy is made without the dialog.
- **Dust & Scratches** keeps transparency, and transparent pixels do not count as neighbors.
- **Match Color**: Luminance changed alone keeps the hue of colors, in 8-bit RGB.
- **Oil Paint**: Scale only changes the size of the relief.
- Dust & Scratches, Median, Diffuse Glow, Oil Paint, NTSC Colors, HSB/HSL and Extrude are dimmed in the modes and depths that
  Photoshop refuses. A mask or an alpha channel still takes them.
- A **PFM** file holds linear light. It has no transparency: a color image is placed on white.
- **Delete Workspace** also lists the built-in workspaces; **Preferences** restores them.
- Layer Comps: applying a comp that records visibility hides the layers added since it was captured. Updating the comp adds them
  to it.
- Layer Style: the Background takes no style. Convert it to a layer first.
- Gradient Overlay: the gradient keeps its midpoints and transparency; "Gray, White" comes first in the list.
- Pattern Overlay: the menu next to the pattern creates, renames, deletes, imports and exports patterns, restores the default ones
  and changes the list view.
- Exporting a layer of a clipping mask exports the base and every clipped layer.
- In Quick Mask mode, the active layer's row takes the mask color in the Layers panel.
- Shadows/Highlights, Replace Color, Match Color and HDR Toning also open with their last settings with Alt.
- A document's **File Info** (XMP) also stays in JPEG XL, JPEG 2000 and AVIF files.
- **Default RAW Settings**: any installed profile can be the output, even CMYK, with a rendering intent. The serial number of a DNG
  is recognized.
- **Tool Presets**: the panel menu lists the sets found in their folder. A preset that comes with Imagine first resets the tool.
- The printed label is the tab title. **Open As** names the format it refuses.
- `.atn` files: De-Interlace and HSB/HSL steps are read and written.
- **Create Droplet** on Linux: the launcher also works when Imagine is an AppImage or a Flatpak.
- **Generate › Image Assets** writes at most 4,096 files at once.
- Polygonal Lasso: the part outside the image also counts when you add to, subtract from or intersect a selection.
- Convert Point: drag a segment to move it. Alt-click selects its subpath, Alt-drag copies it.
- Perspective Crop: **W** and **H** take a unit, and **Resolution** sets that of the result.
- A ratio picked while the frame comes from a selection gives the largest frame centered in the image.
- **Hyphenation…** (Paragraph panel menu) turns hyphenation on and shows its settings live while you type.
- Type › Warp Text applies to every selected type layer. A layer with a locked position prevents it.
- Glyphs panel: the font you pick goes to the type layer or to the Type tool.
- Character styles: **Rename Style** (panel menu) changes the name in the list.
- In Multichannel mode, type prints into the targeted inks and becomes the selection.
- A video file opened as a layer starts at the playhead. Before that point the layer is empty and cannot be painted.
- Align To (the Move tool's gear menu, or Properties) aligns layers to each other or to the canvas. Actions and `.atn` files keep
  the choice.
- Compare with Original: the contextual task bar offers the views and Done. After a mode or bit depth change, only the original is
  shown.
- The Measurement Log shows one column per chosen data point.
- Layer styles: Edit Contour… opens the contour editor, which loads and saves `.shc` files.
- The Move tool's distribute buttons are recorded in actions.
- Compare with Original blends transparent pixels with the checkerboard as the canvas does; the Properties panel waits, and a
  press in the Layers panel ends the comparison.
- Revert follows a copy saved over the document's own file.
- The document tab no longer names the proof during a crop.
- A **smart object** whose contents use another profile is converted to the document profile.
- Several **raw photos** opened together share one Camera Raw window, with a filmstrip. An edit applies to every selected photo.
  Settings can be synchronized, copied and pasted; photos can be rated, labeled, sorted and filtered; and the series can be saved
  to a folder without ever replacing a file. **Done** keeps the settings in `.xmp` files, except those of a DNG.
- `.atn` actions play **Batch** and **Perspective Crop** steps. With its dialog turned on, the crop waits for Enter; Esc stops the
  action.
- A **File Info** change is a history step. Compressed metadata in a JPEG XL file is read.
- In **Preferences**, an out-of-range value is replaced by the closest one, with an alert. **Convert to Frame** accepts a
  percentage of the layer size.
- **Vector mask**: the Apply Vector Mask command merges it into the layer's pixels, density and feather included. Assign it a
  shortcut to use it.
- **Patterns panel**: "New Pattern…" makes a pattern from the image and places it after the selected one. Double-click a pattern
  to rename it.
- **Move**: if a selected layer, a linked layer or a layer of the group has its position locked, nothing moves and a message says
  so.
- **Adjustment layers**: those the color mode doesn't allow are greyed, including Hue/Saturation in grayscale.
- **Brushes panel**: a grid view shows the tips as thumbnails of adjustable size; the chosen view is remembered.
- **Vibrance**: the Properties menu offers Auto-Select Parameter and Reset Vibrance.
- **Smudge**: below 100% Strength, overlapping dabs no longer drag the color too far.
- **Filters**: eight more filters, including Motion Blur, Twirl and Lens Flare, replace an out-of-range value with the closest one
  and say so. A Displace map must be 8 bits per channel.
- **TIFF files**: the document's measurement scale is kept.
- **Conditional Mode Change** reopens with the last settings used.
- **Median** takes the median of a square, corners included, like Dust & Scratches.
- **Data sets**: the table sorts by name, value or layer, and shortens texts and paths.
- **Perspective Crop**: if the frame is not a rectangle, shapes, fills and text become pixels. Otherwise they stay editable.
- Text enlarged with Free Transform is redrawn sharp, in the preview and once applied. If its font is missing, its pixels are
  transformed until **Type › Update All Type Layers**.
- **Tabs** in text stop every half inch. Older files keep their spacing.
- **Hyphenation** dialog: a limit that differs between paragraphs stays blank, and only the ones you change are written.
- Options bar: right-click the stroke width, the corner radius or the fixed Crop size to choose a unit. The length does not
  change. The radius goes up to 150,000 px.
- **Compare with Original**: once the line is clicked, the arrow keys move it by 1%, Shift + arrow or the Page keys by 10%, Home
  and End to the edges. The original follows the proof, the 32-bit exposure and the channels shown; its styles and text are
  redrawn at the new size. Editing panels wait until the comparison ends.
- **Snap** and its targets belong to each document. Extras, Pixel Grid, Count, Notes and Snap stay off at the next launch if they
  were off.
- **Window › Arrange** keeps the zoom and center of each view. **Scroll All Windows** moves the views shown by the same number of
  image pixels.
- With several **Count** groups, the options bar shows the visible markers, then those of the active group in parentheses.
- **View › Pattern Preview** belongs to each document; a new document takes the setting of the current one.
- **Color Decontaminate** needs an enabled layer mask. **Warp** is unavailable for a layer linked to the Background.
- **Gradients** panel: the **Legacy Gradients** command adds the older gradients in eleven subgroups. The pickers of the Gradient
  tool, the gradient fill layer and Gradient Overlay have a gear menu, a **New** button and five views.
- **Hue/Saturation**: seven swatches choose the color range.
- **Magic Eraser** on an 8-bit Lab or CMYK layer: **Tolerance** compares the document channels.
- **Pencil** in 32-bit: the tip is slightly smaller; at sizes 2 and 4 it paints nothing.
- After you change tools, Shift-click starts a new stroke instead of joining the last one.
- **Shift + Enter** in text: this line break is kept in PSD files.
- Several RAW photos: **G** switches to the grid. Sort and filter by rating, label, date, type, camera or lens. **Save Images**
  keeps presets and lets you choose the JPEG metadata, with or without the location.
- **RAW Defaults**: **Camera Rendering** approximates the colors and tones of the JPEG the camera stored in the RAW file.
- **Detailed** history log: each line also gives the settings of the dialog.
- Shape with **None** as its fill: color, gradient or pattern overlays cover its stroke.
- Layers panel: Enter commits **Opacity** or **Fill** and gives the keyboard back to the image; Escape restores the previous
  value. A name that is too long is shortened in the middle.
- With the **Move** tool, clicking an artboard's row switches to the Artboard tool.
- Deleting a layer from a menu asks for confirmation. **Don't show again** turns it off; **Preferences › General** brings it back.
- **Layer Style**: a new satin starts at 90°, 50 px distance and 80 px size; glows start white.
- A document with video layers no longer overwrites its PSD, PSB or TIFF: **Save** offers the Imagine format, which keeps every
  frame.
- A RAW file whose sensor data cannot be read opens with the preview stored by the camera.
- Action options say when the function key is already taken.
- An image keeps its center when the window, a panel or the arrangement changes the size of its view. Clicking in another document
  moves no image.
- **Slice** tool: the pointer becomes a crosshair when the active layer or its group has **Lock All**.
- **Warp**, custom grid: 1 to 50 rows and columns. Any other value takes the closest one, with an alert.
- After **Remove Background**, the contextual task bar fills the background with a color, touches up the mask with a brush and
  sets how it is shown. Its menu inverts, resets, loads as a selection or disables it.
- File › **Open As** reads the Photoshop Raw format, after asking for the size, channels and depth.
- **Print** offers photo, postcard and JIS papers, and a Custom size.
- Preferences › Workspace › **Enable Narrow Options Bar** shows icons in place of long labels.
- In **Image Size**, Alt+1 to Alt+8 pick the resampling method (except Alt+3), and the resolution goes up to 30,000 ppi.
- Saving over a file keeps its tags and extended access rights, on Linux and macOS.
- Changing the **Canvas Size** drops the selection; Undo brings it back.
- **Layers to Files** refuses a document with only a background, and a file name longer than 255 bytes.
- YCbCr TIFF files without JPEG compression and single-channel OpenEXR files open as RGB.
- The rulers border the image: the centre of the view and the zoom count only the area they leave.
- A pinned contextual task bar comes back to its place at the next launch.
- The status bar zoom takes a percentage or a ratio, such as 1/3 or 3:2. Out of range, the closest value is used and an alert says
  so.
- **Straighten Layer** is unavailable for the Background, a group, several layers or a layer whose position is locked.
- Preferences › Tools › **Overscroll**: an image smaller than the view can also be moved.
- Right-click the tab of a floating window to open the tab menu; **Consolidate All** brings every document into that window.
- Edit › Transform › **Warp** works on a type layer: pick a style and its bend in the options bar. The text stays editable.
- **W** and **H** of the Crop tool also take columns ("2 col"). The column size comes from the preferences.
- A PSD keeps the settings of the basic paragraph style.
- Spaces at the end of point type no longer shift its alignment. Centered or right-aligned text that ends with a space therefore
  moves slightly when it is redrawn.
- `Ctrl+Alt+T` opens Free Transform on a copy of the layer or of the selected pixels; Esc removes the copy. `Ctrl+Alt+Shift+T`
  repeats the last transform on a new copy.
- With several layers selected, **Create Clipping Mask** clips them to the lowest one.
- Dragging a locked layer shows its guides without moving it; a message explains why when you release.
- Applying a disabled mask still cuts the layer.
- A grip at the start of the **options bar** detaches it so you can place it anywhere in the window; dropped under the menu bar,
  it docks again. Each workspace keeps its own place.
- **Fill** in Indexed Color stays inside the color table: each pixel is filled or left alone. The dialog grays out what Indexed
  Color and Bitmap refuse.
- On a spot channel or a Multichannel ink, the color painted or filled follows the gray working space of the Color Settings.
- The **Pencil** in Multiply mode, in 8- and 16-bit CMYK and Lab, multiplies the channel values themselves.
- The **Magic Eraser** in 32-bit tells values above white apart.
- The **Adjustment Brush** refuses to paint the mask of a hidden adjustment layer.
- The **Candle** flame of the Flame filter draws one tapering flame per path.
- **Color Settings** can desaturate the display by a chosen percentage; the image is not changed.
- **New Guide Layout** has a Color list; the chosen color becomes that of later guides.
- **Apply Image** and **Calculations** list the open documents of the same size and depth, in the order they were opened.
- **Save for Web** reports an oversized slice before writing the first file.
- A file whose name is not valid Unicode is refused with a message, both when opening and saving.
- The **Glyphs** panel menu sorts the grid by glyph ID (GID/CID) or by Unicode, and clears the recent glyphs.
- An emptied text gets its content back with Escape or a click elsewhere. Ctrl + Enter keeps the empty layer, named “Layer N”.
- **Word spacing** applies to every space, even several in a row.
- Clicking inside the active shape with the **Rectangle** or **Ellipse** tool does not open the size dialog.
- A **Bitmap** image is cropped upright: Straighten and Image Rotation › Arbitrary are grayed out.
- The **Magnetic Lasso** follows the merged image when the active layer has no pixels of its own.
- **Flame**: multiple flames along a path follow its bends.
- **Compare with Original** also works on the states of a saved history, from this version on.
- The title of a copyrighted document starts with ©.
- **Export As** keeps named presets that you can save, rename and delete.
- **Preferences** can open OpenEXR files as ACEScg instead of linear sRGB.
- When opening a file, Imagine reports an animation whose first frame alone is imported, and a truncated JPEG.
- In the **Actions** panel, drag a row to move, duplicate or delete it. Applying a layer comp is recorded in actions.
- In **New Document**, the chosen orientation also turns the built-in presets.
- **Artboards to Files** embeds the working space's profile when the document has none.
- While you pick a color, the type, shape or gradient stop shows it at once. Cancel restores the image, OK makes a single step.
- The **Color Picker** keeps the hue of a black or gray picked in HSB.
- **Wave** has a slider for the generators, each wavelength and each amplitude.
- In filter dialogs, **Alt** + Reset restores the factory values, and an out-of-range number is set to the closest allowed value,
  with an alert.
- **Posterize**, **Threshold** and the Use Legacy option of **Brightness/Contrast** always open at their starting values.
- An **OpenEXR** file that declares its primaries (Rec. 2020, Display P3, ACES2065-1, ACEScg…) opens with the matching linear
  profile; its pixels are unchanged.
- **Merge to HDR Pro** opens its list again when the chosen images differ in size.
- A click inside the selection with a selection tool, in New Selection mode, removes it, except with the Magnetic Lasso.
- An empty frame snaps by its edges. Paths to Illustrator lists saved paths before the work path.
- Type > **Orientation** acts on every selected type layer.
- The **Paragraph Styles** panel asks before it deletes a style.
- Drag along the eyes in the **Layers** panel to show or hide several rows at once: each takes the state of the first one, in a
  single history step.
- Esc during that drag gives each row back its previous state and leaves nothing in the history. The same goes for the
  **Channels** panel.
- Opacity and Fill: a typed value applies with Enter or Tab. Tab moves from one field to the other.
- Locking a layer's pixels replaces its transparency lock.
- During a crop, a click on a row of the **Layers** panel commits the frame and acts on the layer in that place.
- The name of the active layer's artboard is bold.
- Drag smart filters onto a pixel, type, shape or fill layer: it becomes a smart object and takes them, in a single
  step. With Alt, they are copied.
- **Layer Comps** panel: three marks at the right of each row show whether it applies visibility, position and
  appearance. A click changes one, a drag changes it on several rows.
- A frame made from an empty layer keeps editable contents, to paint later.
- With **Alt** held over the line between two layers, the pointer shows whether a click will clip the layer or release it.
- A collapsed artboard takes new adjustment layers, fill layers and groups when it is active.
- **Navigator**: the wheel over the preview zooms about the center of the view. Drag the frame to move the view, or click
  elsewhere to center it there; Escape cancels the move. With the keyboard (Tab to the preview), the arrows move the view by a
  tenth, or by half with Shift; Home centers the document, + and - change the zoom.
- **History**: each state shows an icon for its kind of step. **Histogram**: Compact View keeps the chosen source.
- **Channels**: Load Channel as Selection also works on the composite and the color channels; drag over the eyes to show or hide
  several channels.
- The **Info** panel shows the line of the gradient being dragged. With Shift, its end follows the pointer along the nearest 45°
  angle.
- **Paint Bucket**: a right click on the image opens its modes.
- The foreground and background color pickers open where the last of the two was closed.
- **Brush Settings** warns when the size follows pen pressure and no pen has been used.
- **Erase to History** is grayed when the history source has another canvas size.
- **History**: with the pointer over the list, Delete removes the selected row. Right-click a snapshot to rename it.
  Clicking another state keeps
  the targeted channel and the open eyes.
- **Tabs**: a middle click closes the document.
- **Options bar**: in a clicked field, the wheel with Shift moves ten steps.
- **Navigator**: the preview updates when a stroke ends. **Histogram**: an uncached count stays when you select another
  layer.
- **Save for Web** reopens on the last tab used. **Object Selection**: if the active layer is empty under the click, the
  status bar says so.
- **Crop and Straighten Photos** keeps the whole photo and leaves the lid shadow out. The **Camera Raw** preview appears
  at screen size first, then at full size.
- **Sharpen**, **Sharpen More** and **Sharpen Edges** stop on an empty layer with a message. The **scale marker** offers
  three fonts and fixed sizes.
- **Photoshop actions** also play Shadows/Highlights, Oil Paint, Match Color without a source, Trap, Focus Area, Select
  Sky and Remove Background.
- In a **CMYK** document, a color picked by its inks is painted with those inks. **Fill Path** also keeps the exact CMYK
  or Lab values.
- In **Pattern Preview**, the Clone Stamp and the Healing Brush carry a stroke across the edges of the image.
- Right-click a panel tab to close it, close its group or collapse its column to icons. Right-click the icon of a
  collapsed panel to close it or expand the column.
- The arrows on handles follow a rotated or flipped view.
- A **Crop** tool preset gives its ratio to the frame on screen. In full screen, Esc returns to standard mode if no crop
  is pending.
- **Add New Artboard** ends when you change tools.
- With the **Move** tool, the layer picked on the canvas is shown in the Layers panel. Alt + right-click opens its group
  only if “Expand Layer Group on Click” is on.
- A document opens at the zoom stop that shows all of it. **Fit on Screen** then fills the view exactly.
- In Fixed Size, type a value with its unit (`5 cm`) and the field switches to that unit.
- The panels button in the **Type** options bar shows or hides the Character panel.
- **Export As** ICO takes images of 256 × 256 pixels at most.
- A WebP file is saved the way it came: lossless, or at its estimated quality. Any other document is saved as lossless
  WebP.
- Double-click an action's name to edit it in place. Enter or Tab keeps it, Esc drops it.
- In **Camera Raw**, the temperature, tint and Color Mixer sliders show their colours. A spike in the histogram no
  longer flattens the rest.
- **Pattern fill layer**: if the active layer is an empty pixel layer, it becomes the pattern and keeps its name, mode
  and opacity, except for what you change in the dialog.
- **Stamp Visible**: the image goes into the active layer if it is empty, visible, unlocked, unmasked and not clipped;
  otherwise into a new layer.
- **Stamp Visible** (Ctrl+Alt+Shift+E) merges a copy of all visible layers. **Ctrl+Alt+E** merges a copy of the active
  layer into the pixel layer below or, with several layers selected, into a new layer. The original layers do not
  change. Alt with a Merge command in the Layer menu does the same.
- A panel icon you close stays closed at the next launch and in the saved workspace.
- Changing tools during a drag drops that drag. A crop already pending goes back to its frame from before it.
- **Pixel Aspect Ratio Correction**: the stretch is only a preview. A note says so when you turn the correction back on.
- **Move** tool with Auto-Select: a click between two artboards deselects the layers.
- In the history, “Nudge” is a layer moved with the arrow keys, “Duplicate” a copy of pixels made with Alt + drag.
- **Object Selection** without Sample All Layers: a click on a group or on a layer of a single colour selects the whole
  document. A click beside the only object of a layer selects everything except that object.
- **Quick Selection** on a group, without Sample All Layers: it selects only the brush disc.
- In Multichannel, undoing the entry into Quick Mask targets the previous ink again. Ctrl+2 keeps the mask as the target
  there.
- A PSD smart filter that Imagine cannot render keeps its effect. While it is visible, other changes to the stack are
  refused; delete it first.
- The **Free Transform** preview uses the layer's blend mode.
- In the **Layers** panel, a frame's cell shows its place in white once it has content. The content's cell shows whether
  it is a smart object, a shape or a video.
- **Crop**: Cancel and Commit appear in the options bar when a crop is pending, or when committing would delete pixels
  outside the image. Reset is greyed until there is something to undo.
- **Crop**: a click in the Layers panel commits the pending crop, then acts on the layer you clicked.
- **Measurement Log**: the width you give a column stays until you close the panel.
- Dragging a field's label with Alt moves the value ten times slower.
- **Object Selection**: if the area you draw holds no object, an alert says so; tick “Don't show again” to turn it off.
- **Eyedropper**: keep dragging past the edge of the image, scroll bars included, to scroll the view.
- **Create Shape**: a size out of range is set to the closest value, and an alert gives the allowed range.
- **Locked transparent pixels**: a half-transparent pixel takes the full color and keeps its transparency.
- **Pencil**: in an 8- or 16-bit Lab document, a color picked in Lab is painted with its own values, even outside sRGB.
- **Remove** tool: Ctrl+Alt+drag subtracts from the painted area.
- To remove a gradient stop, drag it off the bar, up or down.
- **Smart Filters**: while a filter that Imagine cannot render is visible, its filter mask cannot be changed and the
  object's transform cannot be reset. Transforming or warping the object keeps the effect. Once hidden, the filter
  cannot be turned back on.
- **Auto-Blend Layers**: if the transparent areas cannot be filled, nothing changes and a message says why.
- **Color Picker**: on the image, the eyedropper follows the Eyedropper tool's Sample Size and Sample options.
- **Layer filter**: Effect lists only layers whose effect is turned on; Overlay covers color, gradient and pattern. A
  solid color with a vector mask counts as a shape.
- The **Bulleted list** and **Numbered list** buttons in the Paragraph panel apply to the selected paragraphs. Click
  again to remove the list.
- **Warp**: to remove a split, first select a point where two lines cross, away from the edge.
- With several layers, paragraph type counts by its text box in the transform frame.
- **Layer › Arrange**: commands that would do nothing are greyed, such as Bring Forward when the top layer is selected,
  or all of them when the Background is.
- **Layers panel**: Ctrl + click an artboard's icon to add it to the selected layers or remove it. On a group's folder
  icon, that click does nothing.
- **View › Rotate View Left** and **Rotate View Right** turn the view by 15°; **Reset View** straightens it. The image
  is not changed.
- The Crop fields and the type size read both a dot and a comma as the decimal mark.
- **Copying a subpath**: with the Add or Delete Anchor Point tool, hold Alt and drag an anchor point.
- **Artboards to Files**: with overlapping areas included, layers outside the artboards that show above an artboard are
  in its file.
- **Indexed Color**: when you change the table and its transparent entry, the pixels it was hiding come back.
- `.atn` actions: Trim, Defringe, Scale Effects, layer locks and links, layer comps, stack modes, video layers from a
  file, Split Channels and Merge Spot Channel are read, played and written.
- **Smart Filters**: changing or removing an object's warp also keeps the effect of a filter that Imagine cannot render.
  While hidden, that filter can be copied or moved to another layer.
- **Free Transform**: in a clipping group, the preview takes blend modes and adjustment layers into account.
- **Channels**: undoing a channel's deletion or move also brings back the targeted channel and the visible channels.
- **Layer Style**: a number out of range takes the closest allowed value, and an alert says so. An emptied Opacity keeps
  its value. Fill Opacity is limited without an alert.
- Gradient Editor, **Noise** type: roughness, color model, a range for each component, restricted colors, transparency
  and Randomize. `.grd` files keep these settings. The colors differ from Photoshop's for the same settings.
- In **Pattern Preview**, a Healing Brush stroke that crosses an edge blends without a seam, even while you paint.
- In CMYK, a **Classic** gradient keeps the inks picked in the Color Picker, even when dithered, with several colors or
  in a blend mode other than Normal.
- At the end of the **options bar**, a magnifier opens the search and a second button lists the workspaces. Both hide
  when the tool needs the room.
- **Blur Gallery**: Grain, Gaussian and Uniform each keep their settings while the dialog is open.
- During **Free Transform**, you can still set the blend mode, opacity and fill in the Layers panel, except on a live
  shape. These settings stay if you cancel the transform. Layers and History wait until you commit or cancel it.
- **View › Show › Layer Edges** outlines every selected layer. A group gets one outline around its visible contents.
- **Shape dimensions**: after an unreadable entry, an alert says so and the field keeps the number it starts with, or
  the previous value.
- **New Guides From Shape** is also in the Path Selection tool's context menu. It needs an active shape layer.
- **Frame tool**: the frame takes the topmost image or smart object under it, even if it is not active. If there is
  none, it takes the active type, shape or fill layer.
- **Pen tools in Shape mode**: W and H show the size of the shape as you draw it.
- **Move** tool with Auto-Select: Shift + click adds a layer to the selected layers or removes it.
- A bulleted or numbered list set on type layers is recorded in an action. When the action plays, the list goes to the
  selected type layers.
- With the **Horizontal Type** tool, a dotted box around the cursor means a click starts new text. Without the box, the
  click edits the text under the pointer.
- **Direct Selection** tool: hold Alt and drag a segment to move a copy of the subpath. Alt on an anchor point, or
  Alt+Shift on a segment, moves the subpath itself.
- During **Puppet Warp** or **Perspective Warp**, you can still set the blend mode, opacity, fill and locks in the
  Layers panel. These settings stay if you cancel the warp.
- **Content-Aware Move**: until you commit the transform box, any action in Layers, History, Channels or Paths drops the
  move.
- The **W** and **H** fields of a shape accept two decimals and a unit, for example "2 cm".
- **Free Transform**: with Shift, rotation moves in 15° steps from the layer's current angle.
- **Color samplers** stay on their pixel when a new artboard enlarges the canvas.
- **Custom Shape** tool: the new layer is named after the shape, followed by a number.
- **Reset Character** does not change the language of the text.
- Drag a **vector mask** thumbnail to the trash in the Layers panel to delete it. With Alt, it is deleted without
  confirmation.
- In **Pattern Preview**, a selection moved off the image comes back on the opposite side.
- In Edit › Fill › Content-Aware, **Rotation Adaptation**, **Scale** and **Mirror** let the copied parts turn, change
  size or flip.
- **Minimize**, in a panel tab's menu, keeps only the tabs of the group. Click a tab to open it again.
- A panel closed in its floating window reopens at the same place from the **Window** menu, even after restarting
  Imagine. Resetting the workspace puts it back in its icon column.
- Alt-click **Filter › Last Filter** to reopen a plug-in's dialog too, with its last settings.
- Photoshop actions play the steps that place, replace, relink or export a local file.
- An action never replaces a RAW photo or the file of an open document with smart object contents.
- **Free Transform**: a side handle keeps the proportions. Hold Shift to stretch one axis only.
- **Distort and Perspective**: a corner stops before the image folds over itself.
- **Mouse wheel**: each notch changes the zoom by 10%. With Shift, the wheel scrolls by one page.
- **Rectangular and Elliptical Marquee**: with Shift, the square's side is the shorter side of the drag. With Fixed
  Ratio, the box fits inside the drag.
- **Crop**: Undo and Redo step through the crop frame without touching the document.
- **Rulers**: they stay accurate when the view is rotated or flipped.
- **Pixel grid**: the line adapts to the brightness of each pixel and is not drawn on transparent pixels.
- **Type**: while you type, Cut, Copy and Select All from the menu act on the characters. Text composed with an input
  method appears underlined in the image.
- **Convert to Shape**: choose the path tolerance, in pixels.
- **Paths panel**: Ctrl-click a thumbnail to load it as a selection. Add Shift to add, Alt to subtract, both to
  intersect.
- **Data sets**: replaced text takes the settings of the first paragraph.
- An export to a folder does not replace the file of another open document. Close it or choose another folder.
- A message tells you when a saved file does not keep the original XMP metadata.
- In the **Layers** panel, Delete or Backspace deletes the chosen layer. When a smart filter row is chosen, only that
  filter is deleted; on **Smart Filters**, all of them are.
- An action records text settings changed outside of typing (font, size, colour, alignment, indents, list…) and applies
  them to the type layers selected when it plays.
- **Show Similar Fonts**, under the font list, shows only the installed fonts closest to the one you last pointed at, or
  to the font of the text.
- In the **Justification** box, the minimum and maximum glyph width are also used to fill lines.
- **Duplicate Layer** to a new document brings only the text styles in use.
- **Convert to Shape**: the chosen tolerance is recorded in the action. On the command line: `tolerance`, from 0.5 to 10
  pixels.
- **Tabs**: drop files on the tab bar to open them at that position.
- **High-density displays**: the image stays sharp when the display is scaled to 125% or 200%.
- **Masks**: on a layer that already has a mask, the "Add vector mask" button in the Layers panel uses the selected
  path. With Alt, it hides the inside. The Paths panel has the same button.
- **Layer Style**: opening it from the Layers panel applies the transform in progress.
- **Mouse wheel**: scrolling a panel no longer changes the settings that pass under the pointer.
- **Auto-Align Layers**: an alert tells you when no layers match.
- **Ruler**: hold Alt over an end point to open the protractor; the pointer shows an angle.
- **Custom shape**: the name dialog shows the shape.
- **Delete and Backspace** remove the chosen row in Channels, Paths, Styles, Actions and the text styles, as they
  already do in Swatches, Gradients, Patterns and Shapes. The layer is left alone.
- **Metadata**: a message warns when malformed XMP metadata is not kept in a TIFF or PSD file.
- **Hue/Saturation**: drag a falloff to move that side of the range.
- **Curves**: enlarge the dialog to enlarge the graph.
- **Color Balance**: double-click a slider to reset it; the wheel adjusts it, by 10 with Shift.
- **Properties**: two buttons distribute the spacing of the selected layers.
- **Preferences › Interface**: "Show Bounding Box When Dragging a Layer" shows only the outline until you let go.
- **Delete and Fill Selection** also works on an empty layer, from the visible image.
- While typing paragraph text, drag the eight handles of its frame: the lines reflow and the letters keep their size. A
  plus sign in the bottom right corner shows that the text does not fit.
- An action stores the chosen state of an OpenType feature: playing it never flips it.
- The Red Eye tool needs a color image, other than CMYK and Indexed Color.
- A PSD that uses an installed variable font opens with it, without a missing font warning.
- **Zoom**: at 100%, one image pixel takes one screen pixel, whatever the desktop display scale. Zoom steps are
  animated; turn off "Animated Zoom" in the preferences to make them instant.
- **Warp**: on a large layer, a dialog shows the progress. Cancel or Esc returns to the grid.
- **Rasterize**: the commands act on every selected layer.
- **Select and Mask**: the marching ants are animated.
- **Content-Aware Move**: a message tells you when the selected area is empty.
- **Shortcuts**: if the command is greyed out, the status bar says why.
- **Type › Language Options**: Arabic, Hindi or Farsi digits, and standard vertical Roman alignment.
- **Perspective Crop**: the stroke of shapes follows the scaling.
- Collapse as many panel columns as you like: each one keeps its own icon column.
- **Auto Tone**, **Auto Contrast** and **Auto Color** work on smart objects, as an editable smart filter. They are
  grayed out if the object already has other smart filters.
- **Preferences › Interface › Show Channels in Color**: a channel shown alone takes its color instead of gray, on the
  image and in the Channels panel.
- **Actions**: a conditional step imported from Photoshop plays one action or another depending on the document (If,
  Then, Else); `imagine-cli` offers it as `actions.conditional`. **Save for Web** is recorded and played back in an
  action; when the suggested name is kept, only the folder is stored and each document uses its own name. The step never
  replaces the document's own file. Check Spelling and Record Measurements play too.
- **Preferences › Interface**: Dynamic Color Sliders (Color panel), Use System Title Bar (from the next launch) and Show
  File Name in Title Bar.
- **Save for Web** starts in the folder of the last successful export, otherwise next to the document. A **TIFF** with
  more than 53 extra channels says how many were not imported. **Search** lists first the command whose name is exactly
  what was typed.
- Esc while dragging with the Move tool puts the layer back; while drawing a rectangular or elliptical marquee, it drops
  it.
- Holding a tool group button, then leaving it, opens its list.
- Gradients, Patterns and Shapes have create and delete buttons under their list.
- A displayed mask shows its feather and density.
- Magic Wand: when a mask or channel is displayed instead of the image, it selects from that.
- The filter mask follows Image Size, image rotation and Perspective Crop.
- Lens Correction, Adaptive Wide Angle and Vanishing Point are unavailable while a mask or channel is targeted.
- **Line**: drag a side handle to change the weight and the arrowhead width; Alt keeps the axis in place. A linked mask
  follows the shape.
- **Slice**: a drawn slice snaps to the edges of the others. A click selects the slice under the pointer, a double-click
  opens its options.
- **Crop**: the ratio fields accept a number followed by a unit, such as "400 px".
- **Transform**: on a large layer, a dialog shows the progress. Cancel or Esc returns to the transform box.
- **Font list**: rows are only a little higher than the sample, so the list shows more fonts at the large sizes.
- **Custom Shape**: the shapes you create appear at the end of the options bar picker.
- Type size, leading, baseline shift, indents and paragraph spaces are in points at the document's resolution: 24 pt is
  100 px at 300 ppi. Existing text keeps its look; a Type tool preset saved earlier keeps its number of points.
  `imagine-cli info` gives these lengths in points too.
- The **Justification** box previews while you edit text; the desired value follows a minimum or maximum that passes it.
- A refused value in the **Paragraph** panel is reported.
- Type › Font Preview Size › **None** removes the sample from the font list.
- Indexed Color: the transparent entry holds the matte colour, white without a matte, and no opaque pixel takes it.
- Saving a PSD keeps its merged image choice; Save As, a copy and a PSB follow the preference.
- Close All and Close Others offer Apply to All on every question, the last one included.
- Data Sets: the chosen row stays after a rename or a removal.
- Delete Workspace: Alt+E and Alt+S in French, Alt+W and Alt+D in English.
- Layer › New Adjustment Layer: an access key on each row.
- Number fields accept calculations: 1920/2, 30+15, (2+3)*4.
- Double-clicking an adjustment, filter or mask slider restores its default value.
- Liquify: Undo and Redo also work from a number field.
- Flatten Image works on a single ordinary layer.
- Menus from the keyboard: Alt and a letter, F10, then a row's letter; the letters are underlined.
- Right-click the title bar of a floating document window for Duplicate, Image Size, Canvas Size, File Info and Print,
  applied to that document.
- The menu of a panel group also opens with a right-click on the empty part of its tab row, or on the grip of an icon
  group.
- Drag the edge between the documents and the bottom panels: every row changes height.
- **Edit › Fill** opens on **Content-Aware** when there is a selection. Alt + Cancel brings back the original settings.
- **Hue/Saturation**: the track of each slider shows the colors it gives.
- Gradients and Patterns panels: drag a folder to move it.
- The brush button in the options bar shows the current tip.
- Free Transform: large transforms of several layers, type or smart objects, Puppet Warp and Perspective Warp no longer
  freeze the window. A progress box appears; Cancel or Esc reopens the box as it was. On a smart object, Puppet Warp and
  Perspective Warp finish in the background, without a progress box.
- Notes: when the panel is collapsed to an icon, the options bar button shows whether its flyout is open.
- OpenEXR: deep images open, with their samples merged by depth. If the file also holds a flat image, that one opens
  instead.
- Linux: on X11, the window is grouped with its launcher icon.
- Type Mask: letters outside the image stay in the selection and come back when it is moved.
- Character Style Options: the OpenType page sets ten features.
- Type: while editing, Ctrl shows the frame's rotation center, which can be dragged.
- Small Caps: the font's own small capitals when it has them.
- Glyphs panel: recent glyphs keep their size.
- PSD: names of fonts such as Arial Rounded MT Bold are read correctly.
- Number fields in dialogs and panels: Shift + arrow moves by ten steps, Ctrl + arrow by a tenth of a step.
- Keyboard Shortcuts › Taskspaces: the keys of Select and Mask and Content-Aware Fill can be changed. Apply to All
  Commands gives a tool's key to the same tool in these taskspaces.
- Brush Settings: double-clicking a slider restores the value of a new brush.
- A layer at 0% Fill in a special mode (Color Burn, Difference…) leaves the colors underneath untouched.
- Smart objects are transformed with Bicubic Smoother, Sharper and Automatic; their masks follow, and the method is kept
  in PSD files.
- Layered TIFF files are written with the block Photoshop needs to read their layers.
- Locking the pixels of a smart object prevents adding filters or adjustments; existing ones can still be edited.
- An unsupported PSD adjustment shows a warning triangle. A PSD type layer without pixels is drawn when the file opens.
- In Bitmap mode the Eraser has a hard edge and works from 50% opacity.
- Save: large documents are saved without freezing the window. The tab and the status bar show it, and you can keep
  working. Changes you make meanwhile are not in the file: the document stays marked as modified. Cancel, in the status
  bar, keeps the previous file (Imagine, PSD, PSB, TIFF, PNG, WebP, PDF and OpenRaster formats). Closing or quitting waits until the file is
  saved.
- Preferences › File Handling › **Save in Background**: keep working while a large document is saved. When off, the
  window waits until the file is written.
- During **Save All**, Cancel finishes the current document and leaves the others. During an action or a batch, it keeps
  the old file and stops everything.
- `imagine-cli` does not replace a file another application changed since it was read.
- Check Spelling opens the type layer and selects the word in it.
- Open: the type list offers each format separately. XPM2 images open.
- Save As: ICO, up to 256 × 256 pixels. Choosing another type changes the suggested extension.
- Preferences: interface scale from 75 to 300% and low-latency drawing, at the next launch.
- Color Settings, Auto monitor profile: under X11, the display follows the ICC profile the desktop gives to the screen
  through colord. Files do not change.
- Stamp Visible lands above the active open group; pasted content, type and shapes land above an open group that has its
  own lock.
- **Red Eye**: an alert says why the tool cannot work on a mask, an adjustment layer or several layers.
- Motion Blur, Emboss, Oil Paint and Relight: a dial sets the angle. The arrow keys turn it by one degree, by ten with
  Shift.
- In a filter or simple adjustment dialog, Ctrl+Z undoes the last setting and Shift+Ctrl+Z redoes it.
- A photo without a profile whose EXIF data says sRGB opens in sRGB, unless **Preferences > Ignore EXIF Profile Tag** is
  on.
- **Other Cursors: Precise** and Caps Lock also apply to the eyedroppers of the dialogs.
- **Auto-Align Layers**: when nothing is found, the alert says that images should overlap by about 40%.
- In Bitmap mode, **Invert** is the only filter or adjustment available. The Eraser leaves black or white, with no
  grays.
- Several values typed in a row in **Opacity** or **Fill** make one history state.
- **Eyedropper**: at 100% and below, an average covers an area of the screen, so more image pixels as the view zooms
  out.
- The text entries of a PNG (software, comment, generator settings…) stay in the saved file. **File > File Info**
  replaces the title, author, description and copyright.
- **Placing** a large file no longer freezes the window: after half a second, a box lets you cancel.
- **Find and Replace** opens the type layer and selects the word found in it, with the Type tool.
- The embedded profile question can remember the answer for future images. **Edit > Color Settings** brings the question
  back.
- **Preferences > Export Clipboard**: when off, copied pixels can be pasted in Imagine, but not in other apps.
- **Create Rectangle** and similar dialogs: width and height each have their own unit, back to pixels each time.
- **Zoom Resizes Windows** also applies to 100%, 200%, Actual Size and Print Size.
- In adjustment dialogs, including Curves, Levels and Hue/Saturation, Ctrl+Z undoes the last change and Shift+Ctrl+Z
  redoes it, even for a channel, range or tone no longer shown.
- An adjustment dialog you moved reopens in the same place.
- Any open Color Picker samples a color with a click on the image, wherever it was opened from.
- Black & White Tint and the Save for Web matte follow the color live while you choose it; Cancel restores the previous
  one.
- **Layers** panel: the fx button opens Blending Options and the list of effects. Right-clicking also opens its menu,
  and the New Adjustment Layer menu.
- **History Brush** in Dissolve mode with locked transparency: each pixel it touches takes the full color of the source.
- **Patterns** panel: create, rename and delete groups; an empty group stays. With a group of your own or an empty one,
  an earlier version can no longer read the pattern library.
- **Styles** panel: drag folders to reorder them.
- A floating panel window collapses to icons, from its tab menu.
- **Apply Image** accepts a layer whose pixels are locked and keeps its transparency.
- Preferences > Tools: a tooltip explains every setting.
- **Replace Contents**, **Relink to File** and **Update Modified Content** no longer freeze the window and can be
  canceled.
- Ctrl+Insert copies and Shift+Insert pastes.
- On Windows a droplet starts from a shortcut: save your old droplets again.
- Two Imagine windows each keep their own settings.
- Transforming a mask, a selection, a copy or a placed file, and **Content-Aware Scale**, no longer freeze the window on
  a large document; canceling the calculation reopens the box.
- **Warp** on a smart object carries its filter mask along.
- Group effects follow the effects of their layers.
- Type layers saved to PSD use the real name of their font.
- An SVG with a missing image no longer replaces the contents of a smart object.
- An `.imagine` document that keeps its history is now also saved without freezing the window, with the history as it
  was when you chose Save.
- Ctrl+Z and Shift+Ctrl+Z also work in **Color Lookup**. In Filter Gallery, Camera Raw, Vanishing Point, Adaptive Wide
  Angle, Select and Mask, Content-Aware Fill and Focus Area, they work even when a numeric field is active; typing in
  progress is undone first.
- An adjustment dialog taller than the screen scrolls its settings; OK and Cancel stay visible.
- **Content-Aware Fill**: the preview shows the exact pixels of the result, whatever the size of the area.
- RAW: the shading and distortion corrections written in a DNG file are applied when it opens.
- Eyedropper: with Shift, a crosshair shows that a click places a sampler; with Shift+Alt over a sampler, scissors show
  that a click removes it. With the Color Sampler tool, Alt is enough.
- Eraser: when only some color channels are targeted, it paints the background color in them and keeps the transparency.
- New Layer, "Fill with neutral color": in 8-bit CMYK, the image no longer changes.
- Export: a notice tells you when the folder could not be flushed to disk.
- Linked smart objects update without freezing the window, and can be canceled.
- **Portable mode**: create an empty `portable.txt` beside the program; settings and data go to `ImagineData`, in the
  same place.
- Import Photoshop custom shapes (`.csh`). An earlier version of Imagine cannot read the shapes added this way.
- Actions that blur with one of these shapes, or apply a color lookup profile, now play.
- The PSD and PSB compatibility question has a "Don't show again" box.
- **Wind** runs on every ink of a Multichannel document as one step, and **De-Interlace** warns on an empty layer.
- Changing a smart filter recomputes only that filter and the ones after it.
- During a transform the **Layers** panel stays usable: a click on another layer or on a bottom button applies the
  transform first, and the eye of the other layers works under the box.
- An action that transforms a large document no longer freezes the window; Cancel stops the action.
- If another app changes the file while it is being saved, Imagine asks before replacing it. **Cancel** keeps the other
  app's version.
- When you choose **Save** while closing a document, a box shows the progress; **Cancel** keeps the document open and
  the previous file. The status bar shows the percentage saved.
- A file opened from the desktop goes to the Imagine window that is already open. `--new-instance` opens another window.
- **Render Video** also writes an animated GIF or WebP, an alpha channel for a PNG sequence, and only part of the
  frames.
- **Batch** follows the **Color Settings** policies when it opens files, and asks their questions unless **Suppress
  Color Profile Warnings** is checked.
- Clipped highlights in a raw photo are rebuilt from the neighbouring colors (Bayer sensors, AHD and Bilinear methods). A fully blown area becomes neutral white.
- Paint symmetry from a curved path or a layer is kept in the `.imagine` file.
- **Camera Raw** and **Vanishing Point** open at the size and place where you left them.
- Select › Modify › Border: around a single rectangle, up to 20 px, the outer corners are cut at 45°.
- Brush: with **Wet Edges**, the darker rim stays crisp at lower flow, opacity or roundness.
- Dragging all the filters of a smart object onto another one also brings their mask, if the other only has an untouched
  white mask.
- **Batch** on RAW photos: the first one asks for its settings and the next ones reuse them, unless file open options
  dialogs are suppressed.
- The **Image Processor** reads and writes Photoshop's XML settings files.
- Opening and saving a large **WebP**, **JPEG XL** or **HEIC** file takes less memory.
- **Path Selection** moves the path of a type layer, and its text with it.
- After a crash, a recovery copy older than the file always asks before replacing it.
- In **Brush Settings**, turn off **Spacing**: dabs spread out with the speed of the stroke.
- A transform or panorama too large for the computer's memory is refused with its size, and nothing changes.
- With no selection, **Fill** also covers the layer's pixels outside the canvas. If they reach too far for the free
  memory, only the canvas is filled and the status bar says so.
- A high-resolution mouse wheel changes options bar fields one full notch at a time.
- A long **Remove Tool** or **Content-Aware Fill** calculation no longer freezes the window and can be cancelled.
- **RW2**, **ORF**, **RAF** and **CR3** raw photos keep their shooting data.
- Lossy **JPEG XL**: much smaller files and far less memory. Large **JPEG 2000** and **PNG** files: less memory when
  opening.
- **Color Picker**: a short code is completed, and an out-of-range number takes the nearest value with an alert.
- The **Ellipse** tool's gear menu offers Circle, Fixed Size, Proportional and From Center, separate from the
  Rectangle's.
- With **Convert Point**, the **Space bar** moves the anchor while you pull its handles.
- **Make Path** replaces the selection with the path, in a single history step.
- The **Properties** panel menu of a **Levels** layer saves and loads its presets, opens the auto options and shows
  clipping.
- **Glyphs** panel: two buttons scale the glyphs without changing the cells, and a recent glyph keeps its font.
- **Radial Blur › Zoom** spreads each point both toward and away from the center, like Photoshop.
- A **CMYK** document proofed in its own profile no longer shows **out-of-gamut** colors.
- A **spot channel** created from a selection takes its place. **Ctrl + click** on Create New Channel opens its dialog.
- A shape dragged from the **Shapes** panel and dropped outside the document becomes the Custom Shape tool's shape.
- **Pattern Preview** warns that pixel layers transform poorly there; “Don't show again” turns the note off.
- **RAW** photos: the tone sliders work on scene light, before the camera's curve. A photo you already adjusted may look
  different if you develop it again.
- **Pasting a vector drawing** copied from another application: Imagine asks whether it should become a smart object,
  pixels, a path or a shape layer. The smart object holds the pixels of the drawing at its own size. A shape layer takes
  a single shape.
- **Curves**, **Hue/Saturation** and **Black & White**: a button lets you click in the image and drag to adjust the tone
  or colour under the pointer. In Hue/Saturation, Ctrl adjusts the hue.
- The **chiselled bevel** keeps its facets clean along oblique edges.
- **Wind**, Blast method: streaks are solid and 10 to 50 pixels long, with gaps between them.
- **New Guides From Shape** takes every selected shape, or the shapes of a group.
- The **Timeline** panel has a button to return to the first frame. Each document keeps its own item in the **status
  bar**; a new document takes the one picked last.
- **RAW Develop** adjustment layer (Layer › New Adjustment Layer): the settings of the RAW develop filter, editable at
  any time, with a mask and opacity. In RGB and grayscale. An `.imagine` file that contains one does not open in 0.48.0
  or earlier.
- On a large image, a long filter or adjustment no longer freezes the window; a progress box lets you cancel it. The
  **Gradient** follows the pointer.
- **XMP** information in RW2, ORF, RAF and CR3 files is read on opening.
- Typing in a long, large text is about ten times faster, and transforms are applied or undone faster on a large
  document.
- The **Content-Aware Scale** preview is refined as soon as the box stops moving.
- The **language** in the Character panel also selects letter shapes, when the font has them.
- The wheel changes type size and leading from the written value, even above 100 pt.
- Large **PSD**, **PSB** and **OpenRaster** files are saved about twice as fast, and large **JPEG 2000** files open
  faster.
- Lossy **JPEG XL** is closer to the image.
- **Reduce Noise** steps in Photoshop actions are read and written.
- The **effects** of a filled shape layer follow its path: a stroke goes all the way round, even where a gradient fades
  out, and no longer runs along the edge of the document. Such layers may look different.
- **Open as Smart Object** accepts several files.
- An **SVG** built to freeze the computer is refused, with a message.
- **OpenRaster**: a moved layer no longer loses pixels when saving. An `.ora` file written by 0.47.0 or 0.48.0 may be
  incomplete: save it again from the original.
- **Moving a layer** in a large document follows the pointer much better.
- The **language** in the Character panel also applies to vertical text, separates “fi” in Turkish and tightens “l·l” in
  Catalan. The width of such text may change when it is edited.
- **Importing data sets** no longer creates two sets with the same name, and a pattern's tooltip always gives its mode.
- **Opening** a file and **Revert** no longer freeze the window and can be canceled.
- Large **OpenRaster** files reopen. Imagine refuses to write a file it could not read back, and the old one stays.
- Layered TIFF, PNG and PSD files save faster.
- **Floating document windows** are real windows: they leave the main window, even for another screen. On Wayland, they
  stay in the document area.
- An **SVG** that takes too long to draw no longer freezes the window and can be canceled.
- A layer with blending curves draws faster when it is small.
- The first setting of a dialog can always be **undone**, even when it is made as the dialog opens.
- A **long filter** writes its result to the layer, mask or channel it was started on.
- **Smudge**, **Sharpen**, **Magic Eraser**, **gradients** and **patterns** are much faster on large images.
- **Krita**: large documents open as free memory allows.
- **RAW photos** open without freezing the window, and Cancel stops the reading.
- **JPEG 2000** and **separate-channel TIFF** files are written with less memory when it runs short.
- A floating document **returned to the tab bar** is shown at once.
- **Lens Blur**: noise has its full strength in 8-bit RGB.
- **Shift+click** with the Brush continues the line after Layer from Background.
- The **brush tip grid** shows the chosen preset, then keeps a scroll made by hand.
- An **Adjustment Brush** tool preset keeps Add or Subtract, or its color if it has one.
- **Merge Spot Channel** asks before it flattens the layers.
- The **Slice** tool's arrow keys follow the screen in a rotated or flipped view.
- Painting or moving a layer under a **RAW Develop** or **Light** adjustment no longer freezes the window: a draft
  follows the gesture, then the exact picture replaces it.
- **PSD**: warps of more than 16 patches a side are read back.
- Type can be bent around a **cylinder** and stay editable (Edit › Transform › Warp).
- **Tsume** tightens characters: in the Character panel, with Type › Language Options › East Asian Features on.
- **PSD**: Tsume and cylinder warps on type are kept when opening and saving.
- **Make Selection** (Paths panel) keeps its feather and anti-aliasing from one use to the next; the panel button uses
  them too.
- **Direct Selection**: dragging a curved segment bends it without moving its anchor points. “Constrain path dragging”
  keeps the direction of its handles.
- **Convert Point**: handles snap to guides and the grid.
- **Text styles**: Shift+click applies a style to the type layer, as a click does; Alt+click too for a paragraph style.
- A document with more than 1000 nested groups can be recovered after a crash. A layered TIFF in Intel byte order saves
  with less memory.
- **Glyphs** panel: it shows the whole font, whichever it is, and follows the font of the text.
- The **font list** opens on the font of the text and shows more names. An unknown name gives back the previous one.
- **Double-clicking a type style** opens its options.
- Typing is faster in a long text of several paragraphs with **Tsume**, and actions keep this setting.
- 16-bit RGB **PNG** files with a transparent color open correctly.
- A **dialog box** larger than the screen shrinks to fit: its content scrolls and its buttons stay visible.
- On X11, **floating windows** stay in front of the main window and keep their order after full screen.
- The **flyout of a panel icon** opens above floating images (except on Wayland).
- A panel alone in a **floating window** keeps its tab and its menu.
- **Reset workspace** also brings back the hidden options bar and toolbar.
- The **task bars** of shapes, masks and gradients hide during a gesture on the image.
- **Escape**, button held, abandons a drag of a slice, a guide, a path point, a shape, an Object Selection or a zoom
  box.
- Confirming a **move** of large layers is more than ten times faster.
- **Alt** or **Shift + Alt** draws a first selection when there is none; a single row or column shows as soon as you
  press.
- On a display scaled to **125, 150 or 175%**, the image shows with no repeated or missing lines.
- A **rotated view** keeps crisp pixels from 200% up.
- When the **brush angle** follows the direction, the first dab of the stroke follows it too.
- The **Camera Raw**, **Lens Correction**, **Adaptive Wide Angle** and **Vanishing Point** previews are smooth between
  100 and 200%.
- **Contracting** a selection that extends past the image starts from its real outline, with no gap at the image edge.
- **Escape** abandons a drag of the transform box without closing it.
- The **Info** panel gives hints during **Content-Aware Scale**.
- **Dashes** on a closed shape are no longer cut at its starting point.
- **Character style** options also set kerning, case, position and the vertical Roman alignment.
- In a narrow window, the **options bar** of every tool scrolls instead of vanishing.
- Typing is faster in a long text, on a path and when many words are underlined.
- **Tabs** stop at the right place with tracking or Tsume.
- **New Artboard** takes a width and height in cm, inches or another unit, from 4 to 32,000 px.
- Without a selection, **Copy** and **Paste** take whole layers even when their mask is targeted; show the mask
  (Alt+click) to copy or paste inside it.
- A **floating panel** opens at the size of its content and shows its active tab; a file dropped on it opens.
- In the **Character** panel, an out-of-range value is replaced by the closest one.
- Type: Horizontal and Vertical Type and the two Type Mask tools (`T`): a click starts point text, a drag a paragraph box; font, style, size, anti-aliasing, alignment and colour in the options bar and in the floating Contextual Task Bar under the text being typed (font, size, colour, alignment, Warp Text; drag it by its grip, pin or reset its position, Window › Contextual Task Bar); Ctrl+Enter or Esc commits, Ctrl+. cancels; text layers stay editable through resizing and transforms; Type menu: anti-aliasing, orientation, Create Work Path, Convert to Shape, point/paragraph conversion, Rasterize Type Layer
- While editing text, Alt+Backspace and Alt+Delete delete a word. Ctrl+Shift+L, C, R, J or F aligns the whole text left,
  center or right, justifies it, or justifies its last line too.
- **Dynamic Text** (Type › Convert to Dynamic Text › Block) sizes every line to fill the width of its box. The Dynamic Text
  button in the options bar or the task bar turns it on and off. In Properties, set the word and line spacing: the box takes
  the height of the block. PSD files keep the setting. Circle, Arch and Bow are kept, but not drawn yet.
- Type › Save Default Type Styles remembers the document's character and paragraph styles, also for the next launch; Load
  Default Type Styles adds them to another document. For names it already has, choose Replace, Skip or Cancel.
- Type conversions apply to every selected type layer; from the right-click menu, only to the clicked one. **Convert to
  Shape** and **Create Work Path** keep underline and strikethrough.
  A locked layer is not converted. **Create Work Path** drops the selection.
- **Type › Anti-Alias** changes all selected type layers and checks the method of the topmost one.
- With **Horizontal Type Mask** or **Vertical Type Mask**, the letters reveal the image and its
  transparency grid. The overlay around them uses the Quick Mask color and opacity. Commit the
  text to create a selection without adding a layer.
- Double-click a type layer's thumbnail, or a text with the Move tool, to edit it; scroll bars on the document
- Character panel: leading, tracking, kerning, scales, baseline shift, faux bold and italic, caps, super/subscript, underline, strikethrough
- With a variable font, the Character and Properties panels show one slider per axis (weight, width, slant…).
  When both static and variable versions of a family are installed, you can still choose the additional weights and widths.
  The values are kept in character styles and Imagine files. This requires a build with Qt 6.9 or later.
- Hover over a font family in the Contextual Task Bar, options bar or Character panel to preview it on the selected characters. Outside a text edit, the preview applies to the active type layer. Leave the list to restore the previous font or click to apply it.
- The Character panel leaves fields blank when the selected layers have different values. Numeric kerning presets are available while editing text. Press Escape in the font family list to restore the current font and return keyboard control to the canvas.
- In **Preferences › Units & Rulers › Type**, choose points, pixels or millimeters for font size, leading,
  baseline shift, paragraph indents and spacing. Entries without a suffix use that unit. For example, at
  144 ppi a 12 pt font reads 24 px. Changing units preserves the text measurements.
- Enter font sizes in points, pixels, inches, centimetres, millimetres or picas. The options bar and Character panel warn when a value is invalid or outside the range of 0.01 to 1,296 pt.
- The Character panel and its menu mirror the Type menu for Proportional Metrics, Kana and Roman Italics. Proportional Metrics stays on. Kana and Roman Italics are available for Japanese text when the font supports them.
- In Edit › Keyboard Shortcuts › Type, assign a key to Toggle Point/Paragraph Text. The shortcut commits the current edit and asks for confirmation before discarding text that overflows the frame.
- At the start of a paragraph, type `1.`, `a)`, `*` or `-` followed by a space to start a list. Enter continues the list and Backspace at the start of an item removes its marker. In a text box, the following lines of a left-aligned item hang under its text. Undo immediately after conversion restores the typed prefix. Pasted plain text stays as written.
- Turn automatic list detection on or off in Preferences › Type. The Imagine format saves list markers separately from the editable text. In PSD and PSB files, the markers are only part of the rendered layer pixels.
- With a Type tool, click a path to write along the curve, or click inside a closed shape to fill it with text. With Path
  Selection or Direct Selection, drag the start and end marks, or drag the text to the other side of the path.
  **Release Type from Path** in the context menu makes it straight again.
  Direct Selection and the point tools also edit that path or shape, and the text reflows along it.
- Click the start mark, the end mark or the text, then use the arrow keys to move it one unit along the path, or ten with
  Shift.
- After you click a mark, Tab and Shift+Tab move between marks, and Esc releases it.
- The `type.setPathPlacement` command of `imagine-cli` sets where the active text sits on its path: `start`, `end`, `flip`
  and `lowerHalf`. With `lowerHalf`, on a closed path, the lines after the first follow the opposite half, upright. A PSD
  does not keep this setting; Imagine warns when saving.
- Paragraph panel, set paragraph by paragraph, with the text direction (automatic, left to right or right to left): the seven alignments (justify included), indents, space before and after
- Character Styles and Paragraph Styles panels: create, apply, overrides ("+"), clear override, redefine, options,
  delete; the styles are kept in the document
- In the **Glyphs** panel, the entire font includes glyphs without an assigned character. Hover over
  one to see its glyph ID. Activating it leaves the text unchanged.
- **Paste Text Attributes** applies the style of the first character copied in Imagine to your selection.
  If the clipboard contains only plain text, the selection keeps its formatting.
  The alignment, indents, spacing before and after and hyphenation of its paragraph also go to the
  paragraphs you selected, or to the one with the insertion point.
- Glyphs panel: the font's characters by category, each followed by its OpenType alternates, alternates for the selected
  character, recently used glyphs, double-click to insert. Alternates set by Photoshop in a PSD are read and kept
- In the Essentials workspace, Window › Glyphs gives the panel its own icon below the others and opens it beside the column. In
  the other workspaces it opens in a floating window.
- Type › OpenType offers ligatures, alternates, swashes, ordinals, fractions, numerals and stylistic sets supported by the font, language and script. A feature is available if any selected text range or layer supports it. The usual options remain available if a range has no language or needs a fallback font.
- For Japanese text, the menu also offers Kana, Roman Italics and the Japanese 78, Expert and Traditional forms when the font supports them. Justification Alternates stays disabled.
- PSD and PSB type layers retain their fractional widths setting. When the file disables it, Imagine rounds character advances to document pixels using the layer transform. The Imagine format also preserves this setting.
- Character panel: text language, one of 59, per character
- Character panel: Digits (Western, Contextual, Indic scripts, Arabic-Indic, Persian), drawn without changing the typed text
- Put fonts in a **Document Fonts** folder next to a file, and Imagine uses them when you open it, without installing them.
- Type › Warp Text: the fifteen styles, horizontal or vertical, bend and distortions, with live preview; while typing, a click hits the letter as drawn
- Preferences › Type › Check Spelling as You Type is on by default. A red wavy line appears under an unknown word once the caret leaves it. The checker skips selected words, uppercase acronyms, links, email addresses and words containing digits. The lines appear only on the canvas and stay out of exported images.
- Right-click a word for up to three suggestions. Ignore All lasts until you quit Imagine. Add to Dictionary keeps the word for future sessions. The checker uses English by default and also supports German. For other languages, a message identifies each missing dictionary once per editing session.
- Edit › Check Spelling (English and German dictionaries, as in PhotoCraft; Change, Change All, Ignore All, Add to your dictionary; all layers or the selected ones, or the text being typed)
- Edit › Find and Replace Text (all layers or the selected ones, forward or backward, match case, whole word, ignore accents): the match is selected in its layer, even in warped text, the view scrolls to it, the search starts at the caret while typing, and Imagine asks what to do with a hidden or locked layer. The window stays open while you work and keeps its fields from one opening to the next
- Type › Match Font…: a box on the image, adjusted by its corners, sides and inside, and the ten installed fonts closest to the text it holds (Roman or Japanese); a click shows the font on the selected type layers, OK applies it and makes it the Type tool's font; favourite star (PhotoCraft's recognition)
  Check **Favorites Only** to search only your favorite families.
- Type › Replace All Missing Fonts, Resolve Missing Fonts, Save and Load Default Type Styles
- When you click text with a missing font, Cancel keeps the current selection. Replace uses the default font for the affected runs on that layer. A single undo restores both the font and the text. Manage lists missing fonts throughout the document.
- On PSD and PSB layers, the Type tool follows the letters visible in the file even when local fonts shift the layout. When the layout matches, you can also click between letters.
- Type › Language Options: Default, East Asian or Middle Eastern Features (a remembered choice)
- Type › Font Preview Size: a sample of each font in the font list
- A colour picked in the Color panel or Swatches applies to the selected type and shape layers. So do `Alt+Backspace` and
  `Ctrl+Backspace`; with Shift, these shortcuts preserve transparent areas.
- One font, size, colour or style per range of characters in the same layer
- Auto type size, glyph alternates offered under the selected character (click one in Show Alternates for Selection to apply it),
  Paragraph Type Size dialog
- The Character Styles and Paragraph Styles panel menus load the styles of a PSD or PSB file. Replace updates styles with
  the same name, Skip keeps them. Ctrl-click selects several styles to delete.
  Keep an `.imagine` copy if you use named styles and disable hyphenation of capitalized words.
  In that case, saving the PSD again in Photoshop can remove the style names and their links to the text.
- Paragraph panel menu › Justification…: auto leading goes from 0 to 500 % of the type size, for each paragraph (120
  % by default). The same dialog sets word spacing, letter spacing and glyph scaling. Lines use the desired value, and
  justified lines start from it. A PSD keeps these settings.
- Paragraph panel menu › **Roman Hanging Punctuation**: in a text box, the period, comma or quotation mark that starts or
  ends a line stands outside the edge, and the letters line up with the box. A PSD keeps this setting.
- Paragraph panel menu › **Reset Paragraph**: indents, spacing, alignment and lists return to their starting values. Characters do not
  change.
- **Hyphenate** (Paragraph panel) breaks words at the end of a line, in the language of the text. In a vertical text
  box, it breaks them at the bottom of the columns. In a right-to-left paragraph, only Latin words are hyphenated.
- Only words of more than six letters break. The limits in a PSD (word length, letters kept, consecutive hyphens, zone,
  capitalized words) are followed and kept, paragraph by paragraph. Paragraph panel menu › **Hyphenation…** changes them.

## Paths and shapes

- Click the colour swatch in the Pen or Shape tool’s gear menu to change the path display colour.
  **Default** restores the theme colour and keeps the line thickness. Preferences shares these settings.
- With **Direct Selection**, click an anchor or drag a rectangle around
  several anchors. The arrow keys move the selected anchors and their handles
  by 1 px, or by 10 px with **Shift**. Clicking a segment alone does not select
  its anchors for keyboard movement.
- Click another layer's shape with **Direct Selection** to make that layer active.
- Open **Panel Options…** in the **Paths** panel menu to hide thumbnails or
  choose small, medium or large previews. **Ctrl-click** a thumbnail to load
  the path as a selection.
- In the Paths panel, the stroke button uses the Brush. Alt-click to open Stroke Path and choose from 17 painting
  and retouching tools, each with its own settings. Simulate Pressure increases pressure from zero to full at the
  midpoint of each subpath and reduces it back to zero at the end. Stroking is refused on a hidden layer and with
  several layers selected. Undo removes all the strokes in one step.
- To stroke a path with the Clone Stamp or the Healing Brush, first set the source with Alt-click in the image.
- With the **Pen**, press the last anchor to remove its outgoing handle, or drag from it to pull a new one. Hold Alt to
  adjust the previous anchor's handle.
- With the **Curvature Pen**, drag an anchor to reshape the curve. Hold Ctrl to move it
  without recalculating the neighbouring handles. Double-click an anchor to switch between
  a corner and a smooth point. Click a segment of a finished path to add an anchor and drag
  it into place in the same gesture. Click the end of an open path to select it, then click again to
  continue the path.
- With **Rubber Band** in the gear menu, the Curvature Pen shows as a dashed line the curve that the next click would draw.
- With the **Freeform Pen**, open the gear menu and adjust **Curve Fit**. A lower value
  follows small details in your stroke. A higher value smooths out minor deviations.
  Sharp corners and changes of direction guide anchor placement.
- The chosen work path stays chosen when a shape layer becomes active.
- To extend a work path with the **Freeform Pen**, draw from its first or last anchor.
  In **Shape** mode with **New Layer**, extend the chosen open shape the same way, unless it is locked.
  Press Escape to cancel the stroke. To close a loop, release
  the pointer over the starting point.
- To add straight segments, hold Alt as you release the mouse button, then click to
  place each point. Right-click or press Backspace to remove the last segment.
  Release Alt to finish the entire path.
- With the **Freeform Pen**, enable **Magnetic** and click near an edge. Follow the edge with
  the pointer and click to pin points. Press Enter to finish an open path. Click the first point
  or double-click to close the path. Alt-double-click closes it with a straight line. Backspace
  removes the last point and Escape cancels. Use the gear menu to set detection width, contrast,
  frequency and pen pressure independently of the Magnetic Lasso.
- Paths: Pen, Freeform Pen and Curvature Pen (`P`), Add, Delete and Convert Anchor Point, Path Selection and Direct Selection (`A`); Paths panel (work path, saved paths, fill, stroke, load as selection with Ctrl+Enter, make work path from the selection, Clipping Path… with its flatness, kept in PSD files); the work path is shown and edited without being chosen, and Ctrl+Enter hides it; Free Transform Path (with Path Selection or Direct Selection, or a path chosen in the Paths panel with any other tool and no selection, Edit › Free Transform and the Transform commands act on the chosen path alone, warp and distort included); Direct Selection deletes a single clicked segment; paths follow crops, resizes and rotations
- The path of an active shape layer is shown and can be edited without being selected: in Path mode, the Pen starts a work
  path. Select its row in the Paths panel to draw into it. **Merge Shape Components** also works on a targeted vector mask.
  It cuts curves exactly: original points stay in place and corners are sharp.
- Shapes: Rectangle, Ellipse, Triangle, Polygon (with stars), Star, Line (with arrowheads) and Custom Shape (34 built-in shapes from PhotoCraft, Shapes panel, Edit › Define Custom Shape) (`U`), in Shape mode (shape layers), Path mode or Pixels mode; Shift for squares, circles and 45° lines, Alt to draw from the centre, a click opens « Create Rectangle »; Rectangle, Ellipse, Triangle, Polygon, Star and Line make live shapes: size, corner radii, sides, star ratio and line weight stay editable in the Properties panel (Shape section; a line's Transform shows its length, thickness and angle), moves and scales keep them, the path tools ask before turning one into a regular path, and PSD files keep them (vogk); shape layers can be edited with the path tools and transformed with Free Transform
- In Properties, a live line’s flip buttons mirror the line and its linked layers around the line’s own centre.
  Other selected layers stay in place.
- With Path Selection (`A`), arrow keys move the selected components by 1 px, or 10 px with `Shift`.
  Live shapes stay editable. Preferences › Tools can group successive arrow presses into one undo step.
  The default interval is five seconds. The setting also applies to layers, selected pixels and selection outlines.
- With a shape tool, hold `Ctrl` to use the Path Selection tool.
- A shape selected with Path Selection or a shape tool shows its box on the canvas. Drag the handles to resize it (**Shift** on a corner keeps the proportions) and
  the round widgets to round its corners, with **Alt** for a single rectangle corner.
  With the Ellipse tool in Path mode, the last ellipse of the work path has the same box.
  With the Ellipse and Line tools in Path mode, a right-click fills or strokes the last drawn shape alone.
- The **Eyedropper** also takes the color of what surrounds the image. In Quick Mask mode, on an alpha channel or a single color channel, it reads its value as gray.
- **Smooth** keeps the soft edge of a selection: corners get rounder, and specks and small holes disappear.
- **Save Selection** and **Load Selection** combine partly selected pixels like channels: loading a luminosity twice with Intersect narrows it to the lighter tones.
- **Tree** stands whole inside the selection, or inside the image without one.
  On a Smart Object, the filter keeps the original selection bounds even if you edit it with a different selection active.
- **Image Size** also scales the feather of masks.
- **Auto Tone**, **Auto Contrast** and **Auto Color** need a single layer that is visible and whose pixels are not locked.
- **Auto Color** also needs an RGB document.
- **Blur**, **Sharpen** and **Smudge** each keep their own **Strength**.
- **Pencil**: a stroke snaps to a nearby guide; **Auto Erase** compares only the targeted channels.
- **Eyedropper**: with a mask targeted, it reads the mask's gray. Alt-click in another window sets the background color.
- **Esc** during a **History Brush** or **Background Eraser** stroke ends the stroke and keeps it.
- A hidden layer cannot be filled, cleared or filtered: show it first. Copy still works.
- Inside an artboard, **Select All** takes that artboard only.
- Paths panel: **Alt+click** on "Load Path as Selection" proposes to subtract, **Shift+Alt** to intersect.
- The work path chosen in the panel rotates and flips on its own with Edit › Transform.
- The **Gradient** options bar sets the next gradient; change a layer's gradient in **Properties**.
- The anchor points you transform can belong to several subpaths, a shape or a vector mask. Rotate and Flip also apply
  to those points only.
- With Direct Selection, pick anchor points and choose **Free Transform** (`Ctrl+T`) to transform only those points.
  **Edit › Transform › Again** also works on paths.
- Select a shape and open **Properties › Appearance › Stroke** to choose a gradient or pattern.
  The same menu is available in the options bar and the contextual task bar for rectangles.
  Preview the angle, scale and alignment on the canvas. You can adjust dashes and width separately.
  Cancel restores the original stroke and leaves the fill untouched.
- Select **Align Edges** in the options bar to fit a shape’s rendered
  edges to whole pixels. The fill and stroke move together. The original
  anchor points and dimensions stay intact. Clear the option to restore
  the original rendering. With it on, Path Selection drops a whole moved shape on whole pixels.
- Open **Stroke Options › More Options…** to set up to 32 dash and gap
  pairs. Lengths are multiples of the stroke width. On a 4 px stroke, a dash
  of 3.5 measures 14 px. For dots, use round caps and a dash length of zero.
  **Offset** shifts the start of the pattern. You can also choose **Custom…**
  in Properties or on the rectangle’s contextual task bar.
- Drag a thumbnail from the **Shapes** panel onto the image to create a
  shape layer centered where you drop it. The shape keeps its proportions
  and uses the shape tool’s fill color. Your current tool stays active.
- In **Shapes**, double-click a shape or group to rename it, or select it
  and press **F2**. Press **Delete** and confirm to remove it. Deleting a
  group removes its shapes from the library. Existing shape layers stay in
  the document.
- Right-click in **Shapes** and choose **New Group…**. Drag shapes into
  the group or choose **Move To**. Drag shapes and groups to reorder them.
  Empty groups are kept when you close the application.
- With the Line tool, type a width, height or weight with its unit, for example `5 mm`.
- Drag an end of a line to change its length without changing its weight; Alt keeps its middle in place.
- With the **Line** tool, click without dragging to set the length, angle
  and weight. The click places the start of the line. Select **From Center**
  to place its midpoint there instead. If a line is active, the dialog starts
  with its length and angle.
- To rotate a line, select its layer and enter the **Angle** in
  **Properties › Transform**. The line pivots about its midpoint and keeps its
  length. At 0° it points right and at −90° it points up.
- Layer › Combine Shapes (unite, subtract, intersect, exclude, merge components).
  A shape with holes or a line with arrowheads counts as a single component in these operations
- Compound shapes and frames are stroked along the edges left by a union, subtraction or intersection.
  Merging closed polygons preserves the coordinates of their vertices and intersections.
  Curves and very complex paths are approximated.
- Layer › Round Corners… and Properties › Quick Actions round the corners of selected path-based shapes.
  Preview the joins on straight and curved segments. Smooth anchors and the ends of open paths stay in place.
  Live shapes keep their own radius settings.
- With Path Selection, Stroke Path strokes only the selected components.
- With Path Selection or Direct Selection, **Edit › Cut** cuts the selected anchors or components. You can then paste them
  into another path.
- **Delete** removes a selected anchor point with its two segments. The Delete Anchor Point tool joins its neighbors.
- With Convert Point, Alt-drag a corner to pull a single handle. With Delete Anchor Point, **Enter** hides the selected saved path.
- On a shape, the first Delete Anchor Point click shows the anchors and the next one removes an anchor.
- With Add Anchor Point, drag to curve the path; the space bar moves the new point.
- With Add Anchor Point on a shape, Esc deselects the anchors; a second Esc hides the path.

## Automation

- Actions panel: records menu commands with their dialog settings, gestures in the Layers, Channels, Paths and History
  panels, and the selection, crop, move, fill, type and transform tools (Warp, Puppet Warp and Perspective
  Warp included), and the Content-Aware Fill settings; path transforms, on-canvas gradient edits,
  Smart Filter visibility, Quick Selection, Object Selection, blending options and scripted fills; optionally records
  painting strokes with their timing (Allow Tool
  Recording); Insert Path; Save As and Export As keep their format and location; plays actions back (accelerated, step by step, with a
  pause), steps and dialogs turned on or off, stops, Insert Menu Item, function keys, Button Mode, sets saved and
  loaded; File › Automate › Batch (folder or opened files, save and close or folder, file naming, error log)
- You can open, play and save Photoshop actions (`.atn`), including actions that run another one. Steps Imagine cannot play are kept and listed.
  Saving as PDF or non-interlaced GIF plays when the folder exists on this computer.
- File › Automate › Create Droplet: an action and its batch settings saved as a droplet, with a launcher beside it (a
  `.desktop` entry on Linux, `.command` on macOS, `.cmd` on Windows); files dropped on it are processed
  (`imagine --droplet file`)
- **File › Scripts › Image Processor** processes open documents or a folder including subfolders.
  Select any combination of JPEG, PSD and TIFF and set the maximum dimensions for each format.
  The optional action runs before resizing. Load and Save use JSON configuration files.
  - **Open first image to apply settings** opens the first readable raw file in Camera Raw. Its crop and
    settings override subsequent sidecars for this run only. Other formats keep their own rendering.
    Cancelling stops the batch before any output is written.
  - Each format gets its own folder. You can preserve the source folder hierarchy. Existing files are
    kept and copies numbered unless you select **Skip existing files**. A destination inside the input
    folder is excluded. When saving in place, the scan ignores JPG files in JPEG, PSD files in PSD and
    TIF files in TIFF. Save the per-file report as a text file.
- File › Scripts › Load Files into Stack (one layer per file, first file on top)
- **File › Scripts › Load Multiple DICOM Files…** loads files from one folder, excluding subfolders.
  Imagine reads uncompressed and lossless RLE frames, 8-bit baseline JPEG and 8- or 16-bit JPEG 2000
  with or without loss. JPEG and JPEG 2000 frames can span multiple fragments. Signed grayscale samples
  are mapped to the document range. Imagine sorts `.dcm`, `.dc3`, `.dic`, `.dicom` and extensionless files with
  a DICM signature by name in natural numeric order. Each frame becomes a numbered layer with the first
  frame on top. **File › Open** also loads all frames from a single file. The stack stays grayscale unless
  a color image requires RGB. Any 16-bit image makes the stack 16-bit. Canceling or encountering a read
  error leaves the workspace unchanged.
- File › Import › Video Frames to Layers: the images of a folder (and the frames of an animated GIF or WebP, the pages of
  a TIFF) become layers of the active document
- File › Scripts › Statistics (median, mean, maximum… of a stack of images)
- File › Scripts › Browse: runs a script file, one command id per line (followed if needed by its dialog settings as a
  JSON list, in the Actions format: `filter.blur.gaussianBlur ["s:4.5"]`) or a JSON list of steps; recorded in an action
  as one step naming the file. Photoshop ExtendScript (.js, .jsx) is refused
- File › Scripts › Script Events Manager: a script or an action runs when Imagine starts, or when a document is created,
  opened, saved, closed, printed or exported (or on every event)
- Edit › Auto-Align Layers: six projections (auto, perspective, collage, cylindrical, spherical, reposition), vignette
  removal and geometric distortion; Auto-Blend Layers: panorama or image stack (extended focus), seamless tones and
  colors, fill of transparent areas
- **File › Automate › Photomerge** creates a panorama from a folder or the open documents.
  If none of the images align, each source stays on its own layer. With blending enabled, masks
  manage overlaps and the initial snapshot keeps the unmasked sources. Edge filling requires alignment.
- File › Automate › Merge to HDR Pro: two or more exposures (files, a folder or the open documents) merged into a high
  dynamic range image: exposures from EXIF (or set by hand), automatic alignment, ghost removal, and a 32-bit result or a
  16/8-bit one toned by Local Adaptation, Equalize Histogram, Exposure and Gamma or Highlight Compression.
  The preview responds to tone mapping and ghost removal. It uses the aligned sources, scaled down
  if necessary. Fine details in large images may differ from the final result. In 32-bit mode, the preview
  shows the radiance without applying tone mapping.
  In 8- or 16-bit mode, you can reuse your **HDR Toning** `.hdt` presets. Choose **Local Adaptation**
  to smooth edges and edit the curve. The histogram shows the tonal distribution of the preview.
  Select an interior point and tick **Corner** to make an angle.
- File › Automate › Contact Sheet II (folder, files or open documents; captions as type layers; optional flattening; inches, cm or pixels; grayscale, RGB, CMYK or Lab, 8 or 16 bits)
- **File › Automate › Crop and Straighten Photos** finds photos spaced apart on a uniform background
  in the merged image. Select part of the scan to limit the search. Each straightened photo opens in
  a numbered copy with the scan’s color mode, bit depth, profile and resolution. The original stays
  unchanged. The command is unavailable in Indexed Color mode or when the active layer or any of
  its parent groups is hidden or has its pixels locked.
- After **Crop and Straighten Photos**, the first photo is in front.
- File › Automate › Lens Correction: corrects a folder of images, using each file’s EXIF focal length or a single LCP or Lensfun profile for the folder.
  **Search Online** lets you choose a Lensfun profile. Imagine stores the profile with the batch settings
  and adapts it to each file’s EXIF data, even offline. Include All Subfolders preserves the folder structure at the destination.
- Actions panel: “Default Actions” set; Contact Sheet II: settings saved and loaded
- Window › Timeline: creates a timeline (30 frames @ 30 fps), plays it in a loop, moves the playhead and shows one track per layer.
- An Indexed Color or Bitmap document cannot have a video timeline.
- Click the frame rate in the Timeline panel, such as **30 fps**, to change it. Without a video layer, the length in seconds stays the same.
- Layer › Video Layers: a layer whose frames can each be painted, blank or from an image, an animated GIF or WebP, or a multi-page TIFF; insert, duplicate, delete, restore and reload a frame, replace and interpret the footage. Video files (mp4, mov…) are not read. Every frame is kept in an .imagine file; a PSD keeps the timeline and the current frame.
- A video layer made from a file goes above the active group.
- File › Export › Render Video: a numbered sequence of PNG images over black.

## Command line

`imagine-cli` works without a screen. `convert` changes a file's format, `info` describes a document as JSON, `run` executes
menu commands, `batch` plays an action on a folder, `droplet` runs a droplet and `commands` summarizes the
commands by group (`--all` lists them all, `commands select` shows one group). `run` and `info --detail` report type cut off
by its box, with the size the box needs.
A source file is never replaced without `--in-place`. `imagine-cli <command> --help` lists the options.
Settings are given by name, as in photocraft-cli; `imagine-cli commands ID` shows them. Without settings, a filter uses its
default values. Shell completions and man pages are installed on Linux.

    imagine-cli convert photo.psd photo.webp --quality 85
    imagine-cli run photo.png --cmd image.adjustments.invert --out negative.png
    imagine-cli run photo.png --cmd filter.blur.gaussianBlur --params '{"radius":2}' --out soft.png
    imagine-cli run photo.png --cmd filter.filterGallery --params '{"list":true}'
    imagine-cli batch --actions web.atn --action Resize --in photos --out web --format jpg
    imagine-cli convert poster.psd poster.pdf --pdf-standard x4-2008 --pdf-bleed-mm 3

`--params '{"list":true}'` lists the Filter Gallery effects; each one can also be run as `filter.gallery.EFFECT`.

With the AppImage, a link named `imagine-cli` to the file runs the command line.

For a PDF/X, `--pdf-output-profile` picks the printer's profile and `--pdf-keep-colors` keeps the document's.
In `imagine-cli run`, `file.saveAs` refuses a type that does not keep the whole document. Add `--allow-loss`, or use
`file.saveACopy`.

### Driving Imagine from another program

`imagine-cli serve` keeps a session open, without a screen, and reads JSON requests, one per line:

    imagine-cli serve --automation-read-root photos --automation-write-root out
    {"id": 1, "method": "doc.open", "params": {"path": "photo.png"}}
    {"id": 2, "method": "engine.execute", "params": {"command": "image.adjustments.invert"}}
    {"id": 3, "method": "doc.save", "params": {"path": "negative.png"}}

The `methods` method lists them all. With `--port`, the program listens on a port of this machine.

`imagine-cli mcp` serves the MCP protocol, so that an assistant can edit images. It needs the same two folders.

`imagine --control PORT` lets a program drive the open window; `imagine-cli mcp --bridge PORT` connects an assistant to it.

- Nothing listens without these options, and the port is only open on this machine (127.0.0.1).
- A token is required. It is shown at startup, or kept in a file with `--control-token-file`.
- Files are only read and written in the folders you give. Without a folder, no file at all.
- Commands that open other files or change the preferences are refused.
- `imagine-cli run --control PORT --control-token-file FILE script.jsonl` runs a command file in the open window. Each line is a
  JSON object: `command`, plus `params` and `saveAs` if needed. `saveAs` keeps the result; `"$name"` or `"$name/field"` puts it
  in a later line, and `"$$name"` writes a real dollar. The whole script is checked before connecting and stops at the first
  error, giving its line. What is already done stays done.

## Files, export and printing

- Export As starts only from its **Export** button; Enter commits the field you are typing in.
- File › Save All saves each modified document once and returns to the original tab. If you cancel one save,
  the others continue. The report lists any documents that still need saving, including those saved only as
  flattened copies.
- Layered file format `.imagine` (layers, positions, masks, selection, color mode, depth and profile)
- Photoshop files (PSD and PSB): opened and saved with their layers, groups, masks, layer styles, adjustment layers, type,
  shapes, Smart Objects, channels and profile. Layered files saved with Maximize Compatibility preserve Unicode path
  names. Imagine reports oversized RLE rows and recovers the layer pixels.
  When saving back to the same format with Maximize Compatibility, Imagine preserves the original merged image
  if it is valid and the content is unchanged, including after undoing an edit.
- For **Color Lookup**, Imagine saves the 3D LUT and the ICC profile Photoshop uses to render the
  effect. If an older PSD or PSB lacks the profile, open it in Imagine and save a copy. The file
  must still contain the LUT. For a 256³ LUT, Imagine resamples only the profile grid to 255³.
- In a PSD, a noise gradient layer shows Photoshop’s own pixels until you edit its gradient.
- An intermediate save in `.imagine` preserves unknown PSD blocks, resources and unsupported settings.
  Color samplers, slice groups and slice bounds survive edits. Set Maximize Compatibility to **Ask** in
  File Handling preferences to choose whether to include a composite image when saving interactively.
- A linked Smart Object saved by Imagine in a PSD or PSB includes a copy of the contents and the source
  file name. Imagine does not access external sources when opening the document.
  If Photoshop saved only a preview, find the missing link in the Layers panel and choose
  **Layer › Smart Objects › Relink to File**. The selected file replaces all intact previews of that
  source at their respective positions. One undo restores them. If a transform or filter cannot be
  restored, Imagine keeps the previews. If Photoshop refuses to save an older Imagine document with
  a linked object (error −32005), open it in Imagine and save a copy.
  Stack mode and additional Camera Raw calibration and
  vignette settings are specific to Imagine.
- Unfilled shapes remain editable. Gradient and pattern strokes remain editable. Type on a path stays on its
  path in the PSD and is edited on the curve. Type inside a shape becomes paragraph type there.
- Imagine opens Photoshop frames in PSD and PSB files, either empty or containing an image.
  After you edit the path or stroke in Imagine, Photoshop can still edit the frame. New frames made
  in Imagine, either empty or containing a Smart Object, are editable in both Photoshop and PhotoCraft.
  Imagine saves rectangles with fractional coordinates as freeform paths to keep Photoshop from
  rounding their edges. Curved strokes can look different. Older PhotoCraft frames, frames containing
  multiple layers and unsupported paths keep their groups, vector mask and separate border.
- OpenRaster files (`.ora`): opened and saved with their layers, groups (isolated or pass through), positions, names,
  opacity, visibility, blend modes (SVG and Krita names) and locks; other layers are saved as their pixels, masks applied
- Krita files (`.kra`, `.krz`): opened with their paint layers (RGB and grayscale, 8 and 16 bits), groups, transparency masks,
  blend modes and profile; other color spaces open as Krita's merged image
- GIMP files (`.xcf`, `.xcf.gz`): opened with their layers, groups, layer masks, blend modes, locks, color labels, alpha
  channels, selection, guides, resolution and profile; RGB, grayscale and indexed images, 8, 16 and 32 bits
- Affinity files (`.af`, `.afphoto`, `.afdesign`, `.afpub`) open with their pages and artboards, groups, shapes, text, pixel layers,
  masks and placed images, in their own colour mode and depth: RGB, Grayscale, CMYK or Lab, 8, 16 or 32 bits. If that mode would drop an
  adjustment layer, the document stays in 8-bit RGB and Imagine says so. Layer effects become layer styles, and Levels, Curves, HSL, Brightness and Contrast (as
  Curves), Black and White, Invert, Recolor and Selective Color become adjustment layers you can edit. Gaussian blurs and Add Noise become
  filter layers, transparency gradients become masks. Other adjustments and live filters are not
  imported; Imagine tells you what is missing or only close. Text stays editable, with its paragraph formatting, underline, strikethrough,
  capitals and OpenType features, even on a path or inside a shape. An outline around a whole text becomes a Stroke
  layer style. A CMYK document keeps its embedded profile. A frame with several columns opens as one column. A table opens as a group, with a
  text frame for each filled cell and its lines; cell fills are left out. The content of
  master pages and the page numbers open on every page. An object with several fills or strokes opens as a group, one shape
  layer per fill, and an image fill becomes a Pattern. The Average mode becomes
  Normal at half opacity, and Erase becomes a Shallow **Knockout**.
  If the document cannot be read, its small preview opens instead. Imagine does not write this format: Save asks for a new file.
- Paint.NET files (`.pdn`) open with their layers, names, visibility, opacity and all 14 blend modes.
  The Layers panel shows a Paint.NET-specific mode when the selected layer uses it. The `.imagine`
  format keeps all of them. OpenRaster preserves Reflect, Glow and Negation. When saving a PSD or PSB,
  Imagine warns you about modes with no equivalent and saves them as Normal.
- Opens the formats Qt can read and saves PNG, JPEG, TIFF and BMP. A TIFF over 4 GB is saved as
  BigTIFF, layers included; some programs cannot read this form.
- Imagine opens and saves **WebP** files even when the Qt WebP plugin is missing. It reads EXIF
  orientation, transparency and embedded ICC profiles. To load each frame of an animated WebP into
  a separate layer, use **File › Import › Video Frames to Layers**.
- Large JPEGs, progressive ones included, and OpenEXR images load in bands directly into layer tiles to reduce memory use.
  Images that need EXIF orientation correction use the Qt reader.
- In **JPEG Options**, choose **Progressive**, then select **3**, **4** or **5** scans. The
  file size estimate updates as you change this setting. More scans let compatible viewers
  display the image in more stages as it loads. At the same quality, the final image matches
  baseline JPEG. Imagine remembers the last confirmed scan count.
- For **JPEG 2000**, Imagine opens `.jp2` files and raw `.j2k`, `.j2c` and `.jpc` codestreams.
  Raw codestreams omit profiles and channel roles. Imagine treats them as grayscale or RGB,
  with alpha for two or four components. **File › Save a Copy › JPEG 2000** creates a grayscale
  or RGB JP2 file with transparency and an optional ICC profile. At **100%**, the flattened 8-bit
  or 16-bit image is saved losslessly. Imagine converts 32-bit documents to 16 bits.
- Imagine opens and saves **JPEG XL** still images (`.jxl`) in RGB or grayscale with transparency
  at 8, 16 or 32 floating-point bits per channel. Choose **File › Save a Copy › JPEG XL**.
  At **100%** quality, the flattened image is saved losslessly. Lower the quality for a smaller
  file. Keep **Embed Color Profile** checked to preserve the document profile. Animated images
  and separate extra channels are unsupported.
- HEIF, HEIC and AVIF import opens the primary image with its transparency and ICC profile. The editor
  opens 10-bit and 12-bit sources at 16 bits. It does not reproduce PQ or HLG HDR transfer functions.
  Grid-based HEIC photos, such as those from iPhones, open without holding the image in memory twice
  (libheif 1.19 or later).
- To export **AVIF**, choose **File › Save a Copy**, then AVIF. Set quality from 1 to 100 and
  choose whether to embed the ICC profile. The flattened image retains transparency. Output is
  8-bit RGB for 8-bit documents and 10-bit RGB otherwise. Saving without a profile converts colors
  to sRGB. AVIF appears in the save dialog when libheif has an AV1 encoder.
- TIFF files retain layers, groups and masks in Photoshop data blocks and include a composite for other
  readers. In TIFF Options, choose RLE or ZIP for the layers or select Discard Layers and Save a Copy.
  Image Processor also keeps layers. Photoshop TIFFs with Intel byte order and RLE or ZIP compression
  also retain type layers, artboards, shapes, frames, styles, embedded Smart Objects and Filter Gallery
  effects. Adjustments such as Levels, Curves and Hue/Saturation remain editable.
  Notes, group styles, timeline data and 16-bit patterns are also read and saved in Intel byte order.
  In these files, data that is damaged or unknown to Imagine is set aside and reported on opening; the layers are kept.
  Imagine keeps linked Smart Object references without accessing external files. When the source is
  missing, the preview stays visible. Editing or moving its pixels can break the link.
  If the stack is unreadable, Imagine opens the composite and shows a warning.
  Imagine also opens 8-bit grayscale, RGB and CMYK TIFFs with modern JPEG compression.
  Both strips and tiles can use shared JPEG tables.
- Save, Save As and Save a Copy apply the current transformation before writing the file. Saving a copy leaves
  the original marked as modified.
- Save, Save As and Save a Copy offer format-specific options.
  - **JPEG** quality ranges from 0 to 12 with Low, Medium, High and Maximum presets. The estimated file size
    reflects the quality, matte color and Baseline, Baseline Optimized or Progressive format.
    Choose Foreground, Background, White, Black or a custom color to replace transparency.
    None removes transparency without blending the colors against a background.
  - **TIFF** offers interleaved or per-channel pixels, None, LZW, ZIP or JPEG compression, an image pyramid
    and transparency. JPEG uses lossy compression for the composite at a quality from 0 to 12. It supports
    interleaved 8-bit grayscale, RGB and CMYK images up to 65,500 pixels wide without transparency or extra
    channels. Clear **Save Transparency** to composite over white. Layers still use RLE or ZIP compression.
    Choose IBM PC (Intel) or Macintosh byte order for both layered and flat images. An unknown block
    from a PSD cannot be converted to Intel byte order: it is left out of the file with a warning. Macintosh byte order keeps it.
  - **Targa** saves color images at 16, 24 or 32 bits per pixel, with optional RLE compression. The 16-bit
    option uses five bits per color. Only the 32-bit option keeps the alpha channel.
  - **DDS** lets you choose layer transparency or an alpha channel. Selecting a channel composites
    the image over white before applying that channel. Uncompressed DDS stores 8-bit alpha. BC1
    uses a 50% threshold, BC2 keeps 16 levels, and BC3 compresses opacity in blocks. BC4 (grayscale)
    and BC5 (red and green) discard alpha. Mipmaps weight colors by opacity to prevent fringes.
- Save a Copy to PSD, PSB or a layered TIFF can leave out the alpha channels; PSD and PSB copies can also be flattened.
  Spot channels stay.
- Save asks before replacing a file that another application changed after you opened or saved it.
- Imagine estimates JPEG quality when you open the image. Leave the slider at its initial position to reuse
  that estimate without rounding it to the displayed step. The `.imagine` document keeps the value even
  if you move or replace the original JPEG.
- Targa, DDS, FITS, DPX, Cineon, Amiga IFF and Netpbm (PBM, PGM, PPM, PAM, PFM): opened and saved (flattened image);
  QOI, PCX and DICOM (uncompressed, lossless RLE, baseline JPEG or JPEG 2000): opened. A 32-bit Targa opens as a Background with an “Alpha 1” channel, and the
  only alpha channel is saved as the 32-bit Targa alpha. Imagine reads and writes uncompressed and BC1
  through BC5 DDS textures. It also opens BC7 textures as 8-bit RGBA and BC6H textures as 32-bit
  floating-point RGB, preserving highlights and negative values in signed textures. Cube maps and DX10
  arrays open with one named layer per full-resolution face or texture. Only the top layer is visible.
  Saving as DDS writes a single 2D texture. FITS: 8, 16 and 32 bits;
  DPX: 8 to 16 bits
- FITS keeps observation details such as the object, telescope, exposure time and successive comments.
  Imagine updates the image dimensions and pixel encoding when you save.
- DPX keeps the creator, project, copyright, creation date, transfer characteristic, colorimetry, frame
  number, frame rate and timecode. You can save your edits as an `.imagine` document and return to FITS
  or DPX later with the metadata intact.
- For 32-bit FITS files, Imagine converts colors from the document profile to sRGB or sGray using
  floating-point precision. Values in images without a profile stay unchanged. PFM files are saved in linear light, without transparency.
- Open camera raw files (DNG, NEF, CR2, CR3, ARW, RAF, RW2, ORF, 3FR and more, depending on the camera).
  Imagine develops sensor data in 16-bit ProPhoto RGB and reads a matching `.xmp` sidecar. Edit › Preferences ›
  RAW Defaults sets demosaicing, output space, bit depth, resolution, sharpening and Smart Object opening.
  Batch processing uses these settings without a dialog. Save As keeps the original RAW file intact.
  Open as Smart Object embeds the sensor file in the `.imagine` document. Double-click its thumbnail
  to develop it again, even offline. Crop sets the four edges and angle. Save Settings writes a separate
  XMP file including the crop. PSD and TIFF retain the developed image only.
- 16-bit PNG; TIFF in 8, 16 and 32 bits (RGB, grayscale, CMYK, Lab); grayscale and CMYK JPEG; OpenEXR and Radiance HDR in
  32 bits
- File › Open EXR Parts: the parts and channel groups of a multi-part or layered OpenEXR render open as layers (stereo
  view filter, beauty precomp from the AOVs)
- PDF (and Illustrator `.ai` files that contain a PDF): each page becomes an artboard; resolution and page range in
  Preferences › File Handling
- EPS and Illustrator `.ai` files saved without a PDF: the artwork opens as pixels in one artboard the size of its bounding
  box, on a transparent background, at the resolution chosen for PDF files. A system font replaces one that is not
  in the file. Imagine reports the substitution and looks for ZapfDingbats symbols among the Unicode characters
  available on the system.
- Save as PDF: plain text and shapes at the top of the stack stay vectors, and the text can be selected; one page per
  artboard. The PDF keeps the document mode (RGB, grayscale or CMYK) and its ICC profile.
  Spot channels are written as overprinting inks, and a Multichannel document as its inks alone. A viewer that does not simulate
  overprint shows only the last ink. A spot color named "All" or "None" gets another name in the PDF, which reserves both
- File › Open As (format chosen in the dialog, whatever the extension) and File › Automate › Fit Image
- File › Package (a folder with the document and its Links folder)
- **File › File Info** preserves the title, author, author’s position, description, keywords, copyright
  status, copyright notice and URL. Imagine reads and writes these fields as XMP in PNG, JPEG, TIFF and
  WebP files, and keeps the file’s other information. The **Camera Data**, **History** and **Raw Data** pages show what the
  file contains.
  If a JPEG packet exceeds 65,504 bytes, Imagine reports the error before replacing the file.
  **Export As** and **Quick Export** can omit these fields or keep only the author, position and rights.
  Image Processor keeps the copyright notice and status in JPEG files.
  The **GPS Data** page shows the position, altitude, direction and time stamp stored in the photo.
- File › Export › Export As and Layer › Export As (PNG, JPG, GIF, SVG, WebP, ICO; image and canvas size, Scale All with suffixes)
  When exporting multiple files, choose which layer and size to preview. Side by Side compares
  the image before compression with the decoded file at the same dimensions. Scroll to zoom around
  the pointer and drag to pan both views together. Use 100% to inspect individual pixels or double-click
  to fit. Navigating the preview does not change the exported files.
  In a document with several artboards, tick the ones to write. Each gets its own file, named after it.
- For **WebP**, clear **Lossless** to set the quality from 1 to 100. Quality 100
  can still change colours. Use **Lossless** to preserve them. The preview decodes
  the file at the chosen output size.
- For **GIF** and **PNG** with **Smaller File (8-bit)**, Imagine chooses up to
  256 colours from the image. With **Transparency** on, pixels below 50% opacity
  become transparent. The remaining pixels become opaque, blended over white in GIF
  or keeping their own colour in PNG-8.
- Choose **SVG** for a self-contained sRGB file. In an sRGB document, solid shapes
  with a single path at the top of the layer stack stay editable, including solid
  centred strokes. Layers below these shapes, photos and complex effects are embedded
  as a PNG image. Use **Layer › Export As** for a separate file cropped to the visible
  bounds of each selected layer.
- Select **SVG** in **File › Export › Export Preferences** to export the document
  in one step. Clear **Transparency** to put transparent areas on a white background.
  Quick Export in the Layer menu still writes PNG files.
- In the same preferences, choose **WebP** to keep transparency and the colour profile.
  **Lossless** is on by default. Clear it to adjust quality from 1 to 100 independently
  of JPEG quality. Choose **OpenEXR** to preserve HDR values in linear light.
  If you type a different file extension in the destination dialog, Quick Export uses
  that format for the document.
- File › Automate › Generator Plug-Ins › Image Assets (with Preferences › Plug-ins › Enable Generator): layers named like files
  (`logo.png`, `200% logo@2x.png`, `48x48 icons/a.png8`, `photo.jpg80%`, several separated by commas; a `default 50% low/`
  layer for variants) are written into a `<document>-assets` folder, now and on every save
- Image Assets: a layer with its own size keeps it in every variant. A "?" in a file name becomes "_".
- If two layers write the same image asset, the lower one keeps it.
- File › Export › Save for Web (Legacy): Original, Optimized, 2-Up and 4-Up previews with file size and download time; GIF, PNG-8, PNG-24, JPEG, WebP and WBMP; presets, colour table, matte, metadata, image size; slices with an HTML page
- File › Export › Export Preferences (Quick Export format, quality, location in a `name-assets` folder, metadata)
- Image › Variables (Define, Data Sets) and Image › Apply Data Set (with preview): a layer's visibility, text or pixels (method, alignment, clipping; a smart object gets the image as its contents) bound to sets of values; File › Import › Variable Data Sets (CSV or tab-separated, Automatic, ISO Latin 1, Mac OS Roman, UTF-8, UTF-16 encodings); File › Export › Data Sets as Files (one PSD per set, file naming tokens, Unix compatibility) (PhotoCraft's rules)
  Exporting data sets shows progress, can be cancelled and reports missing images.
- Under **File › Export**, **Layers to Files**, **Layer Comps to Files** and **Artboards to Files** support
  BMP, JPEG, PDF, PSD, Targa, TIFF, PNG-8 and PNG-24. Each command remembers its own format settings.
  **Layer Comps to Files** also sets PNG-24 transparency and interlacing, 24- or 32-bit BMP, ZIP or JPEG encoding for PDF,
  and PSD compatibility.
  - **PNG-8** writes a `.png` file with up to 256 palette entries. Interlacing and transparency are optional.
    With transparency on, pixels below 50% opacity become transparent and the rest blend with white.
    With transparency off, all pixels blend with white. An Indexed Color document keeps its color table.
  - **Targa** writes an sRGB `.tga` file without an ICC profile. Choose 32 bits to keep partial transparency
    or 24 bits to flatten onto white.
  - For layers, you can export only visible layers, trim each layer, adjust JPEG quality and select TIFF compression.
    **JPEG (white background)** composites each TIFF over white and enables the quality setting from 0 to 12.
    To retain transparency, choose None, LZW or ZIP.
- File › Export › Artboards to Files and Artboards to PDF (one multi-page document or
  one per artboard, reversed page order, ZIP or JPEG encoding): overlapping areas, background, artboard name in a border with its
  font, style, size and color, and the document's spot colors in PDF; View › Fit
  Artboard on Screen, Show › Artboard Guides, Clear Selected Artboard Guides
- **File › Export › Color Lookup Tables** requires a background and at least one adjustment layer.
  A Clarity and Dehaze layer must be hidden first: a table cannot hold an adjustment that reads neighboring pixels.
  Select one or more formats (3DL, CUBE, CSP or ICC Profile) and enter a shared file name.
  Imagine asks before replacing existing files.
  - In RGB, **All Visible Layers** replaces the background with a color grid during export.
    Pixels, groups and masks affect the result at each grid point. If the image is too small,
    reduce the grid size or select the adjustments.
  - **Selected Adjustments** is the default when only visible top-level adjustments are selected.
    This option ignores their masks and clipping. In Lab and CMYK, choose all visible top-level
    adjustments or just the selection. The resulting table is always RGB.
  - Choose 7 to 256 grid points per axis (32 by default). At 256, only the RGB device link profile
    uses 255 points. To reload CUBE or 3DL files in Imagine, use 129 points or fewer.
  - For dark looks, choose CUBE or CSP. Some 3DL readers infer bit depth from the highest value
    and may brighten or reject a 12-bit table.
- File › Export › Paths to Illustrator (.ai)
- Layer › Copy CSS (class, background, corner radius, line height, opacity, position, size and z-index as Photoshop writes them)
- File › Print and Print One Copy (position, scale to media, crop and registration marks, labels, emulsion down, negative; printer or PDF).
  In a PDF, spot colors are printed as inks, or on their own page with separations. A printer does not receive them
  You can add a border and a paper background color.
  Colors are managed by the printer or by Imagine (printer profile, rendering intent, black point compensation, proof preview).
  A CMYK document can also be printed as separations.
- Layer › Copy SVG: the layer or group as SVG, shapes and type included
- PDF: type with several styles stays vector
- Save as PDF: **PDF/X-1a**, **PDF/X-3** and **PDF/X-4** for a print shop, with the output profile, trim and bleed. The page is
  flattened and spot colors are left out, with a warning.
- An ordinary PDF keeps the document's notes, except with artboards. Artboards to PDF follows the ICC profile, up to PDF 2.0.
- GIF: an adjustable loss makes the file smaller.
