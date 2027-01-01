# NebulaScope — User Manual

*Version 0.98.1. This is the complete guide; for a quick start see the
[README](https://github.com/hugues-talbot/nebulascope#readme). Every keyboard shortcut named here is a default — all
of them are reconfigurable in **Preferences ▸ Shortcuts** (stored in
`shortcuts.ini`, whose location is shown in the dialog).*

![Main window: overlay layout, image loaded, histogram panel open](screenshots/overview.png)

---

## 1. Opening images

**Formats read:** FITS (`.fits .fit .fts .fz`, including multi-HDU files and
tile-compressed images; integer data are scaled via BSCALE/BZERO), PixInsight
XISF (`.xisf`, including image properties and astrometric solutions), and
JPEG / PNG / TIFF / WebP. Everything is promoted to 32-bit float on load, so
the full pipeline is one code path; NaN/Inf blanks are respected throughout.

Ways to open:
- **File ▸ Open…** or the toolbar **Open** button (multi-select works).
- **Drag & drop** onto the window — or onto the app icon (macOS; the bundle
  declares the file types, so Finder's *Open With* also lists NebulaScope).
- **File ▸ Open Recent** — the last 10 images and last 5 annotation files.
- **Command line** — see §13.
- A **SAOImage DS9 region file** (`.reg`) dropped on the window, or given
  with its image, is not listed: it is imported onto the image as
  annotations (§9).
- **Multi-HDU FITS** appear in the image list as an expandable entry, one row
  per image HDU; click the HDU you want.

A newly opened image displays immediately — in the first *empty* view cell if
the view is split, otherwise in the active view. Opening *several* images
fills the empty cells **in the order given** (command line, Finder selection,
dialog), one image per cell, until the cells run out. The list holds each
image **once**: re-opening a listed image selects its existing row instead of
adding a duplicate (the status bar notes it). A large file is decoded in the
background: the window stays live, the status bar names the file, and a busy
indicator appears if the decode runs past four seconds (§15). An image is
shown **as stored in the file**, first row at the top; a plate-solved FITS
frame can instead be opened oriented as the sky (§8, and **Preferences ▸
Orientation at open**, §15). On first view an image gets a
plain **min→max linear ramp** (predictable, no guessing); press **Auto STF**
for a boosted stretch (§3). Exception: an XISF that carries the producing
application's **saved screen stretch** (the `DisplayFunction` element —
PixInsight writes its STF there) opens with that stretch applied, so a
PI-processed image looks the way it did on PI's screen; the status bar notes
it, and **Reset** returns to the plain ramp. A white point beyond the data
maximum (PI's convention places it on the normalized [0,1] container) is
**rebased onto the data range** in closed form — identical curve over the
data, up to a uniform brightness scale — so the histogram handles and value
boxes remain fully usable (derivation in the *Colour Transport* chapter's
appendix: the MTF family is closed under restriction-and-renormalisation).
If the saved STF is **unlinked** (strongly per-channel — it equalizes the
channels, visually cancelling a calibrated colour balance such as SPCC's),
the status bar says so and suggests **Shift+U**, the linked auto-stretch
that preserves the calibration.

**One-shot-colour (OSC) frames are debayered automatically.** A mono frame
whose header carries a Bayer pattern (`BAYERPAT`, honouring
`XBAYROFF`/`YBAYROFF` — written by ASIAIR, ASICAP, NINA, SGP, …) opens as
RGB. **Image ▸ Debayer** controls it per image: *Auto-Detect*, a forced
pattern (for frames with missing or wrong keywords), or *Off* to inspect the
raw mosaic. The algorithm is a global choice — in the same menu or in
Preferences: **RCD**
(default; directional, best on stars — validated against Siril's RCD),
**Bilinear**, or **Superpixel** (each 2×2 cell becomes one RGB pixel: half
size, zero artifacts, fastest). Debayer changes (pattern mode or algorithm) are **undoable** (⌘Z).
Debayering happens at load — the status bar notes the decision
(e.g. *debayered RGGB, RCD*), the Info panel records it, and auto-reload
(§7) and per-image stretch memory compose with it naturally.

**Mosaics with no metadata at all** — planetary/solar capture tools
(FireCapture, SharpCap, …) can dump the raw sensor mosaic into plain
grayscale PNG or TIFF, where no header will ever announce a Bayer pattern.
NebulaScope sniffs the pixels: a mosaic betrays itself statistically
(immediate neighbours differ far more than same-colour neighbours two
pixels apart, and the two green sites agree on one diagonal of the 2×2
cell). When a metadata-less mono image looks like an undecoded mosaic, the
status bar says so and names the two candidate patterns that fit the
detected green diagonal — red versus blue can't be told apart without
knowing the scene, so pick the one that looks right (the wrong twin shows
a blue Sun). Since one capture stream comes from one sensor, **Image ▸
Debayer ▸ Apply Choice to All in List** then stamps your forced pattern
onto every listed frame in one action (scripts: `debayer bggr rcd all`).

![Totality, August 12 2026: prominences at the lunar limb and a swift crossing the corona](screenshots/eclipse-totality.png)

*The capture session this feature was built for: the total solar eclipse of
August 12 2026, observed from Spain. The partial phases arrived as
metadata-less grayscale PNGs — raw BGGR mosaics that the sniffer flagged on
open — while totality itself was captured as FITS with `BAYERPAT`, decoding
automatically. Pink prominences ring the lunar limb; above one of them, a
swift crosses the inner corona.*

![Raw Bayer mosaic beside its RCD demosaic, 1×2 split](screenshots/debayer.png)

![Image list with a multi-HDU FITS entry expanded](screenshots/image-list-hdu.png)

## 2. The display pipeline

Raw data are never modified by display operations. Each frame goes through:

1. **Window** — per-channel black/white points inside the data range.
2. **Transfer function** — Linear (with midtone), Log, Asinh, or GHS,
   applied at full float precision across the window (all 4096 LUT samples and
   all output levels span the window — no posterization however narrow it is).
3. **Adjustments** — post-stretch tone & colour controls (§4).
4. **Colormap** (mono images) — false-colour lookup.
5. **Dithered 8-bit conversion** — removes banding in smooth gradients.

Rendering is asynchronous — and during a histogram-grip or slider drag the
image render is **deferred entirely until release**: the live feedback comes
from the histogram's output distribution (§3), which costs microseconds, so
even a 60-megapixel frame drags fluidly and renders exactly once, from the
final position.

## 3. Histogram & stretch control

The Histogram panel (toggle **F3**) is the heart of the tool. The filled
shape it draws is the **output histogram** — the distribution of the
displayed values, i.e. the *result* of the current stretch, computed by
pushing the data histogram through the transfer curve (no image pass, so it
tracks every drag live; this is the feedback that tells you when a stretch
fills the output range well). The **input** histogram stays as a faint
dotted outline — that is the axis the grips live on, and where the mode
marker points. The transfer curve overlays both.

Panel tour:

![Histogram panel: Linear mode, RGB image, per-channel lines](screenshots/histogram-linear.png)

- **Stretch functions** — tabs for **Linear / Log / Asinh / GHS**
  (keys: **I** / **L** / **S** / **G**).
  - *Linear* acts as the windowing stage: drag **B** (black), **M** (midtone),
    **W** (white) directly on the plot. RGB images additionally show each
    channel's own B/M/W as thin coloured lines — grab one **in the plot body**
    to move that channel alone; the labelled grips on the top strip move all
    three together. **On release, the plot zooms to the new B–W window** so
    the distribution inside a narrow window fills the width and its shape is
    legible (double-click to refit to the full data; Auto STF refits to the
    window it chose). Moving B or W carries the midtone M along as a ratio,
    so the window's ends are never blocked by M.
  - *Log* and *Asinh* compose with the linear window; the plot zooms into the
    window so their controls use the full widget width. Both keep the
    **per-channel** window *and midtone*: the draggable M grip moves the
    active channel's midtone in these modes too. The **M → identity** button
    resets every channel's midtone to neutral (the window midpoint) without
    touching B/W — start the mode from the pure Log/Asinh shape over your
    Linear setup.
  - **Who is per-channel?** *Linear*: B, M and W, all per channel. *Log* /
    *Asinh*: B/W and M per channel; the compression law itself is fixed.
    *GHS*: the shape (D, b, SP, LP, HP) is **one, shared by all channels**,
    but it is expressed in *windowed* coordinates — each channel still
    applies its own B/W window underneath, so SP at 0.18 lands 18 % of the
    way through each channel's *own* window: the shape is shared, its
    anchoring is per-channel. **The midtone M is not part of the GHS
    composition** — GHS is a complete curve family whose midtone role is
    played by D/b/SP (as in Siril's and PixInsight's GHS), so only B and W
    carry over from Linear. Practical consequence: per-channel balance
    expressed through the midtones does *not* survive into GHS — balance
    intended for a GHS session must live in the B/W windows. Intended workflow: balance the channels in
    Linear (windows and midtones), then shape in GHS on top of that balance.
    The **Shape → identity** button in the GHS box sets D to zero — an
    exact identity curve over your Linear window, with b/SP/LP/HP keeping
    their positions so raising D resumes from the same anchor.
  - **Neutralize Background from Sky Patch** (Stretch menu; scripts:
    `blackpatch x y w h`): with per-filter pedestals the risky part is the
    *estimate* — an automatic mode can land on nebulosity — so you point
    instead: arm the tool and drag a small rectangle over truly empty sky.
    The three channel backgrounds are **equalized to a common output
    grey** — the mean of their current levels — by solving each channel's
    black point numerically, with midtone and white held at their absolute
    positions. The background keeps its brightness (a barely visible dark
    grey, deliberately *not* true black: black hides faint nebulosity,
    grey lets it stand out) and loses only its colour cast; the movement
    per channel is the minimum neutrality requires — a dimmer channel's
    black may go *below* the data floor to lift its background up to the
    common grey. Non-destructive, one undo step, and the neutralized
    windows carry into Log/Asinh *and* GHS. Note: neutrality is
    established in the stretched values, before the colour adjustments —
    an active temperature/tint deliberately re-tints it.
    The output histogram shows the result instantly, including how much
    sky noise now clips below black — nudge B down afterwards if that
    matters for your target. Best applied **late in a session**, once the
    stretch is settled: in astro images the midtone sits close to the
    black point, so cutting the pedestal steepens the shadow response —
    doing it last keeps that from interacting with further tone work.
  - *GHS* (Generalised Hyperbolic Stretch): **D** (strength) and **b** (local
    focus) sliders, plus draggable **SP** (symmetry point — where contrast is
    concentrated) and **LP/HP** (shadow/highlight protection) handles, all
    defined inside the window like the other nonlinear modes.
- **Channels** — RGB (linked) or individual R / G / B chips.
- **Editable value boxes** — exact numeric entry; RGB images get a full
  **3×3 grid** (R/G/B × Black/Mid/White) in raw data units.
- **Log axis** button toggles logarithmic frequency scaling of the histogram.
- **The axis is not pinned to the data.** By default the plot fits the
  data range (Linear) or the black/white window (Log/Asinh/GHS), but the
  handles may go **beyond** it: black *below* the minimum lifts a floor,
  white *above* the maximum leaves headroom, and the GHS symmetry point
  may sit outside the window — on a mode that the black point has clipped
  away, say. Simply **drag a grip past the plot's edge** and the axis
  extends to follow it. The **− / +** buttons zoom the range about the
  view centre, the **mouse wheel** zooms about the cursor, and the
  **scrollbar beneath the plot** pans the visible range — its thumb *is*
  the visible portion of the extended axis, so its length shows how much
  you see. **Double-click** the plot to refit (the refit always keeps
  every handle in view). When the view extends past the
  data, dotted *min* / *max* lines mark where it ends, and a *0* line
  marks true zero, so negative values read as negative. The value boxes
  accept out-of-range numbers too. (The handle domain is one full span
  beyond the data on each side.)
- **Common axis** (RGB, default on) — all three channels are plotted on
  **one pooled range**, so their offsets — the colour cast — show as
  offsets and can be dragged into alignment. Off, each channel is
  normalised to its own range, which silently equalises them in the plot
  (the screen is identical either way: switching re-expresses the handles
  on the new ranges without moving them).
- A small **triangle** on the top edge marks the histogram **peak** (the
  mode) of the curve channel. In GHS, **SP → peak** (or a double-click on
  the SP grip) puts the symmetry point exactly on it — the usual anchor for
  a first GHS stretch, as in the Siril GHS tutorial — and SP may lie
  outside the window, where the curve becomes log-like and steepest at the
  sky.
- **Auto STF** (**U**) — per-channel automatic stretch (background → ~0.25).
- **Auto STF (linked)** (**Shift+U**) — one shared stretch from pooled statistics;
  preserves colour balance (use for colour-calibrated data).
- **Auto STF (PixInsight)** (**P**) — PixInsight's STFAutoStretch, exactly
  (equations by Juan Conejero: shadows clipped at median − 2.8σ with
  σ = 1.4826×MAD, midtone solved so the clipped background displays at
  0.25, no safety floors). The right first look for **narrowband linear
  masters**, whose background sits so close to zero that the classic Auto
  STF's guardrails leave the frame dark. Same statistics-only recipe as
  PixInsight, so the same data gets the same first view in both programs.
  Script: `autostf pi`.
- **Reset** (**R**) — back to the plain linear window (also clears adjustments).
- **Reload Original** (**⌘⇧R**, View menu) — fresh decode from disk with the
  first-view rules re-run (saved display function if the file carries one,
  else the plain ramp), forgetting this image's stretch memory: the image is
  exactly as if NebulaScope had just been started and it opened.
- **Every stretch and adjustment gesture is undoable** (**⌘Z**): edits
  coalesce into one history step per gesture, so the history walks back to
  the as-loaded state — through Auto STFs, pastes, transport fits, and
  Reload Original itself.
- **Apply to All** (**Shift+A**) — share the current stretch (+ adjustments) with **every
  image in the list**: each one applies it as it loads. Made for
  same-acquisition-session batches — set up one frame, share, then blink
  through the rest. From the command line: `--shared-stf` (auto-stretch the
  first image, share with all); in scripts: `stfall`. For a *subset* — or
  for **normalized** pasting that re-anchors on each image's own statistics —
  use Copy Stretch, select images in the list, and right-click ▸ Paste
  Stretch.
- The **colorbar** legend shows the current transfer over the window, with
  ticks in real data units; it follows the active colormap *and* the
  adjustments — what the bar shows is what a pixel of that value looks like.

**Copy/paste stretch** (Stretch menu; ⌘⌥C / ⌘⌥V): copies the full stretch.
Pasting **Normalized** re-anchors the window on the target's own
median/MAD statistics (right for comparing different exposures/filters);
**Absolute** carries the exact data-unit window.

**Per-image stretch memory** — every image remembers its last stretch (and
adjustments) and re-applies them when you return to it.

## 4. Adjustments (post-stretch)

The **ADJUST** section sits under the stretch controls — always visible, in
every stretch mode, with its own **Reset** (stretch untouched). All twelve
apply to the stretched display values, so they compose identically with
Linear/Log/Asinh/GHS:

**Adjustments are global — every channel at once**, whatever the R/G/B
selector shows (the selector scopes the histogram *view*, not the sliders;
the live output histogram makes this visible). The division of labour:
per-channel balance lives in the **B/M/W handles** — each channel carries
its own window and midtone, which is a per-channel brightness/contrast/gamma
family in calibrated form — while the sliders shape the whole image, and
half of them (temperature, tint, hue, saturation, vibrance) are
cross-channel by nature and could not scope to one channel anyway.

![ADJUST sliders, a temperature/saturation edit in progress](screenshots/adjust-panel.png)

| Left column | Right column |
|---|---|
| Bright | Contrast |
| Highlights | Shadows |
| White pt | Black pt |
| Gamma | Temp |
| Tint | Hue |
| Saturation | Vibrance |

- **Tone** (Bright…Gamma): per-channel curves, pinned at black/white ends
  where sensible; reflected live in the transfer-curve overlay.
- **Colour** (Temp…Vibrance): RGB images only. **Vibrance** is saturation
  weighted toward muted pixels — it boosts nebulosity without clipping star
  colour.
- **Click a slider, then use the mouse wheel** for fine steps (hover alone
  never edits).
- Adjustments are **per image** — reset on first visit, remembered per image
  in-session, and **persisted in the annotation sidecar** (§9) together
  with the whole display state; a sidecar restores the exact look on the
  next session's first view.

## 5. Colormaps (mono images)

Gray, Heat, Viridis, Magma, Inferno, Cividis — plus **SAOImage DS9's
classic palettes** (a, b, bb, he, cool, rainbow, standard, and the stepped
i8, aips0 and sls), reproduced from DS9's reference control points so
renditions match DS9 exactly. All selected in the toolbar; scripts:
`cmap <name>`. Two composable **modifiers** work with *every* map:

- **inv()** — full inversion.
- **split(t)** — below threshold *t* the map runs inverted, above it normal;
  excellent for perceiving faint background structure. Threshold adjustable.

RGB images ignore the colormap (the combo is disabled).

![Split colormap on a galaxy field, colorbar visible](screenshots/colormap-split.png)

## 6. Inspecting

Mouse (in any view):
- **Left-drag** — rubber-band zoom to the dragged region.
- **Wheel** — zoom at the cursor (**Shift+wheel** = 5× finer steps).
- **Right-drag / middle-drag / Shift+left-drag** — pan.
- **Ctrl, Alt or ⌘ + right-drag**, or **Ctrl+left-drag** (⌘ on macOS) —
  **contrast and bias, as in SAOImage DS9**: the pointer's horizontal position sets the bias, its vertical
  position the contrast (low at the top, DS9's 0–10 scale downward), and
  the position *is* the setting, as in DS9 — the middle of the left–right
  span is neutral bias, a tenth of the way down is neutral contrast. It is
  not a separate mechanism: DS9's map, (x − bias) × contrast + ½, is
  exactly what the **Brightness** and **Contrast** adjustments (§4)
  compute, so the gesture drives those two sliders — you see them move,
  the result works in every stretch mode, is undone like any stretch
  gesture, saved in the sidecar, and reset by the adjustments' Reset. The
  status bar shows the values on DS9's scale. While the drag runs, only
  the **visible region** is re-rendered, at about screen resolution, so it
  follows the pointer even on a 60-megapixel master; the full frame is
  rendered once, on release. For DS9 muscle memory,
  **Preferences ▸ Mouse** puts the same control on the **plain right-drag**,
  no modifier needed (pan then stays on the middle button and
  Shift+left-drag; a right-click is still the menu). Script: `contrastbias <contrast> <bias>`.
- **Right-click** — context menu (§10).
- **Hover** — status bar shows (x, y), raw channel values, and RA/Dec when a
  plate solution exists.

Zoom commands: **Zoom to Fit** (**F**), **Zoom to Width** (**W** — fill the
viewport width; a portrait image fills the screen and you scroll it
vertically, your vertical position kept) and **1:1** (key **1**) in the
View menu and toolbar — and keyboard zoom for mouse-free work: **>** / **<** step by 10%,
**.** / **,** by 3% (both percentages configurable in Preferences), centred
on the view. With the image view focused, the **arrow keys pan**; with the
image list focused, ↑/↓ walk the list (blinking itself stays on
**Space**/**Shift+Space**).

The **Info panel** (**F4**) shows dimensions, pixel format, per-channel
min / max / median / MAD, the FITS HDU structure, and the full header (FITS
cards or XISF properties) in a filterable, copyable table.

## 7. Sessions, blinking & the image list

- **Space** / **Shift+Space** — next / previous image, looping. Zoom and pan are preserved across same-size images, so you can
  blink a small region.
- **Shift+L** (or **F2**) toggles the image list; **C** closes the
  highlighted images (just the current one when nothing else is selected;
  closing the last image empties all views). Closing an image frees
  everything the app holds for it — decoded pixels, per-view copies,
  stretch memory — so a long culling session doesn't accumulate RAM. If
  any image being closed has unsaved annotation edits, one prompt covers
  the whole batch: **Save Annotations** writes every affected image's
  default sidecar (overwriting), **Ignore and Close** discards the edits,
  **Cancel** aborts the close so you can deal with images one by one.
- List management: **+** append, **−** / context-menu **Close & Remove
  from List** (same close-and-free as **C**), drag to
  reorder, export (**⤓**) and **File ▸ Import Image List…** re-load a saved
  list (one path per line, `#` comments, relative paths resolve against the
  list file). `--list` does the same from the command line. **Clear List &
  Close All** (**⌥C**, View menu or the list's context menu) empties the
  list and every view in one stroke.
- In-memory results (combine, transport, crop) are marked in the list;
  **Save Data As…** — or **Save Stretched As…** — turns the entry into the
  saved file (name, sidecars, and per-image state follow, and auto-reload
  starts watching it).
- **Blink culling** — every list row carries a **keep-check** (checked by
  default). Blink through a session with **Space**/**↓** and hit **B** to
  reject the bad frame under your eyes — debayering and live STF editing
  stay available the whole time, which is exactly what makes this blink
  different. **B** and the checkboxes are selection-aware: highlight
  several rows and **B** group-toggles them (checks them all; only when
  every one is already checked does it uncheck), and clicking a checkbox
  inside a multi-row selection retags the whole selection — a click on an
  unselected row stays single-row. Then act on the tags from the list's
  right-click menu:
  **Check/Uncheck Selected**, **Sort: Checked First**, **Move
  Checked/Unchecked To…** (files move with their annotation sidecars, and
  the list follows them to the new location), and **Remove
  Checked/Unchecked from List**. Scriptable as `tag`, `tagsort`,
  `tagremove`, `tagmove` (§13) for scripted culling pipelines.
- **Auto-reload** (View ▸ Auto-Reload Changed Files, default on): when
  another program — PixInsight, Siril, GraXpert, … — overwrites a listed
  file on disk, NebulaScope re-decodes it automatically (in every view that
  shows it, active or not). Stretch memory applies to the reloaded data, and
  zoom/pan survive when the dimensions are unchanged. Keep NebulaScope open
  beside your processing suite and every save appears as it lands.

## 8. Geometry: rotate & flip

Image menu / toolbar:
- **Rotate 90° CW / CCW** ( `]` / `[` ) and **Flip Horizontal / Vertical**
  (⌘H / ⌘J) — lossless, exact.
- **Rotate by Angle…** (⌘R) — the rotation dialog: a draggable **angle dial**
  (Shift = fine, wheel = ±1°, double-click = 0°), a precision spinbox, and a
  live preview thumbnail. **Apply** rotates without closing (for hunting).
  The angle is *absolute*: re-rotating always resamples **once** from the
  original data, so trying many angles never degrades the image. Bilinear
  resampling; uncovered corners become blank (NaN).
- **⬆ North Up** (in the dialog, when plate-solved) — one click sets the
  angle that puts celestial north up / the central Dec line horizontal.
- **Orient to Sky (North Up, East Left)** — Image menu, and the **⬆ North
  Up, East Left** button of the dialog. A rotation cannot undo a mirror, so
  North Up alone may leave east on the right. The plate solution knows the
  parity: on the sky, east lies counter-clockwise from north, and the sign
  of the solution's determinant says whether the frame is drawn that way.
  This action flips the image first when it is shown mirrored — choosing
  the flip that leaves the smaller rotation — then puts north up; one undo
  step. NebulaScope draws the first row of a file at the **top**, the
  convention of PixInsight and of most capture software; the FITS standard
  (and DS9) put it at the bottom, so a standard professional FITS frame
  appears here upside down and therefore mirrored — for such a frame the
  action is a single, lossless vertical flip. The astrometric-solution
  line of the Info panel says *shown mirrored* when it applies. The action
  reaches the **whole list**, like a preference: the image shown is
  oriented at once (and that is what Undo undoes); every other listed image
  is oriented the same way — each by its *own* plate solution, exactly
  north up — when it is next shown, and at once if it is visible in
  another view cell. Images without a plate solution are left alone, and
  **Reset Orientation** returns every image to the file.

![Rotation dialog with dial, preview, North Up and North Up, East Left](screenshots/rotate-dialog.png)

Everything follows the pixels through every transform: annotations, the
astrometric solution (reference pixel + CD matrix), and view-link
calibrations. Orientation histories are **normalized** — rotating back always
restores the exact original canvas (expansion borders never accumulate). The
orientation is recorded per image (and in sidecars), so an image re-opens the
way you left it. **Image ▸ Reset Orientation is the panic button**: rotation
state lives in three places — per-image data histories, calibrated-link
transforms, and each view's navigation (a calibrated Match legitimately puts
a rotation into the viewport, which same-size auto-links then propagate) —
and Reset Orientation vacates **all of it, for every image and every view**,
redisplaying everything as freshly read. No confirmation: the result is
exactly the well-defined just-opened state. Note: after an *arbitrary* rotation, **Save Data As** writes
resampled pixels — do photometry on unrotated data.

**Crop to Visible Region** (**Shift+C**, Image menu; scripts: `crop x y w h`
or `crop view`): frame the region by zooming — exactly as you would for a
screenshot — and crop it into a NEW in-memory list entry at **full bit
depth**; under a rotated navigation the crop is the largest rectangle
*inside* what you see (an axis-aligned crop cannot represent a rotated
framing, and its bounding box would include sky you don't); the original is untouched. *The plate solution survives exactly*: a
crop only translates the reference pixel (CRPIX), so the rebased solution is
written into the crop's header as standard FITS cards — even when the source
carried it only as PixInsight XISF properties. Annotations translate with
the pixels, the current stretch carries over, and **Save Data As…** writes
the result as FITS/XISF/16-bit TIFF. Undoable like any synthetic result.

## 9. Annotations

A pure **vector overlay** — never rasterized into the data.

![Annotated field: ellipses, a labelled segment, the RA/Dec grid](screenshots/annotations.png)

- **Draw** — toolbar tools: ellipse (drag outward from the centre), box
  (drag corner to corner; its two handles then resize it, and the first
  also rotates it, exactly as for an ellipse), line segment (drag; the
  label sits beyond the start point, never crossing the segment), text
  (click).
- **Edit** — click to select (grab handles: axis/endpoint resize, drag body
  to move), **double-click** to edit text & colour, **Delete** to remove,
  **⌘⇧C / ⌘⇧V** copy / paste-at-cursor, full **undo/redo**.
- **Save Annotations & Display** (File menu, or the image's right-click
  menu) is always available: besides shapes and the rotation/flip history,
  the sidecar snapshots the **entire display state** — transfer function,
  per-channel black/mid/white windowing, GHS parameters, colormap, and
  adjustments — so "keep this look" is one save. This is how a
  **non-destructive transport fit** (§11) is made permanent: the fit
  lives in the windowing *and* the adjustments, and both come back on
  the next open, taking precedence over the auto-stretch rules.
- **Show/hide** — key **A** (grid overlay is separate). Loading or importing
  annotations always makes them visible.
- **Invert contrast** — right-click menu, for bright fields.
- **Persistence** — JSON sidecars (`<image>_annotation.json`), auto-loaded on
  open (Preferences toggle). Positions in the file are pixel coordinates,
  counted from 0 with the centre of the first pixel at (0, 0), the same as
  the status-bar readout. *Save* overwrites silently; *Save As…* asks.
  Sidecars also carry the image **orientation** and the full **display
  state** (`display` key: stretch, windowing, GHS, colormap, adjustments —
  §4); saving works with no shapes at all. Unsaved annotations warn on
  quit. (Sidecars from before v0.95 carried adjustments only; re-save once
  to capture the stretch as well.) The `display` block is an **open,
  documented format**: every field maps to an equation, and a standalone
  reference renderer (`tools/render_sidecar.py`) reproduces NebulaScope's
  rendering from it — see the Colour Transport chapter, §6.
- **SExtractor import** — Tools ▸ Import SExtractor Catalog… reads ASCII
  catalogs (needs `X_IMAGE`/`Y_IMAGE`; uses `A/B/THETA_IMAGE` ellipses when
  present), with ellipse scale factor, `FLAGS` filtering, `CLASS_STAR`
  colouring, and `NUMBER`/`MAG_AUTO` labels. Detections map correctly onto
  rotated views.
- **DS9 region import** — Tools ▸ Import DS9 Regions… reads SAOImage DS9
  `.reg` files onto the shown image (a `.reg` dropped on the window, or
  given on the command line with its image, does the same). Circles,
  ellipses and annuli become ellipse annotations; boxes become box
  annotations, rotation included; polygons and segments become their
  exact outline as line segments; lines, vectors, rulers and projections become lines; points a small
  circle; text a text annotation. `color`, `text={…}` and the font size
  are kept. Coordinates may be `image`/`physical` pixels or `fk5`, `icrs`,
  `j2000`, `galactic` through the plate solution, in degrees, sexagesimal
  or `12h34m56s` form, with sizes in `"`, `'`, `d`, `r`, `p`, `i` (no
  unit: degrees on the sky, pixels in the image — DS9's rule). A region
  given on the sky is laid out *on the sky* — its angle runs from west
  toward north, as DS9 defines it — and each vertex is carried through the
  plate solution, so it lands correctly on rotated and mirrored frames;
  pixel regions follow the image through this session's rotations. Nothing
  is dropped silently: the status bar counts what was skipped and why —
  sky regions on an unsolved image, unsupported shapes (`panda`, `epanda`,
  `bpanda`, `compass`, `composite`) or systems (`fk4`, `ecliptic`),
  unreadable lines. One undo step. Script: `importreg <path>`.

![DS9 regions imported onto M81: ellipse, box, circle and two vectors given in fk5](screenshots/ds9-regions.png)

*A hand-written region file (`docs/screenshots/ds9-regions.reg`) on a frame
whose north points to the right. The ellipse, the box, the circle and the
two 5′ vectors toward north and east are given in `fk5`; each is laid out
on the sky and carried through the plate solution, so they land where they
should without the image being reoriented.*

## 10. Astrometry

![RA/Dec grid over a plate-solved luminance master, SExtractor ellipses overlaid](screenshots/grid-astrometry.png)

Solutions are read from FITS WCS keywords (TAN) and from PixInsight's XISF
properties: `AstrometricSolution` (PixInsight 1.9.6 and later) or
`PCL:AstrometricSolution` (earlier versions). The linear part of a
PixInsight solution is used, not its distortion model. Unsolved frames fall
back to telescope-pointing keywords for approximate coordinates.

- Hover readout: RA/Dec of the pixel under the cursor.
- **RA/Dec grid overlay** (**Shift+G**) with labelled, axis-aligned
  coordinate text (density set in Preferences).
- **Right-click menu**, grouped readout / annotations / lookup / zoom:
  copy RA/Dec, copy pixel value, annotate here, paste annotation,
  **Look up in Aladin** (opens Aladin Lite framed ~10× the clicked
  annotation), **Identify in SIMBAD** (cone search scaled to the annotation.
  The first lookup of a session checks that the Strasbourg server answers;
  if it does not, its official mirrors — CfA Harvard and IDIA — are asked
  together, the first to answer is used, and the status bar says so. That
  choice is kept until you quit, with no further checking),
  and **Point Stellarium Here** — drives a running Stellarium (its *Remote
  Control* plugin enabled, default port 8090) to the clicked sky position
  and a matching field of view: where Aladin answers *what is this*,
  Stellarium answers *where is it in tonight's sky from my site*.

## 11. Combining images

### Combine Channels (Tools ▸ Combine Channels…)

Merges up to **7 mono inputs** — R, G, B, S(II), H(α), O(III), L — into a
colour image via a linear-combination matrix:

![Combine Channels dialog, SHO preset, preview visible](screenshots/combine-channels.png)

*The dialog with three narrowband masters (M1) assigned S/H/O and the live
preview.*

![SII, Ha and OIII masters with their SHO combination in a 2×2 split](screenshots/combine-result.png)

*The created image lands in the first empty view: each channel beside the
Hubble-palette result.*

- **Palette presets**: SHO/Hubble, HOO, HSO, LRGB, plain RGB, bicolor.
- Per-channel **pre-normalization**: median / background-pedestal / min-max /
  none / **As displayed** — the last merges each channel *through its current
  view stretch*, i.e. exactly what you see is what combines.
- Both **luminance modes** (proper lightness transfer or linear add).
- Inputs must share dimensions (clear error otherwise).
- Large **live preview** responding to weight changes; per-channel toggles.
- The dialog **remembers its settings**; **Reset** restores defaults.
- The result lands in the first empty view (or the active one), auto-named
  from the palette; save it with **File ▸ Save Data As…**.

### Combine Stars (Tools ▸ Combine Stars (screen)…)

Recomposes a **starless** image with a **stars-only** image via screen
blending `1 − (1−starless)(1−k·stars)` — additive-like in the dark,
saturation-safe in the bright:

- Both images RGB (or both mono), same dimensions; picked from the list
  (auto-guessed from names containing "starless"/"star").
- **Star amount** slider (0–150%) scales the stars before screening.
- Runs on each image's **as-displayed** rendition; live preview; remembered
  pairing.

### Transport Colors (Tools ▸ Transport Colors from Reference…)

Recolours the current image to match a reference's colour distribution
(sliced optimal transport on the displayed values):

- Distributions are estimated **only from the pixels visible in each view**
  — zoom both views onto the object first; off-screen field never steers the
  match. Saturated pixels are excluded (star cores can't and shouldn't
  match).
- Works across modalities (e.g. borrow an RGB rendition's palette for an
  SHO image). Rotated images are handled in the disk frame — no borders are
  baked. The result is a new display-ready list entry; undoable.

**Apply as stretch fit** (checkbox in the dialog; scripts: `transport <row>
[strength] stretch [colour]`; a second checkbox *Also fit colour
adjustments* adds a cross-channel stage — temperature/tint/hue/saturation —
for hue-rotation matches; full theory in the *Colour Transport* chapter /
[docs/TRANSPORT.md](TRANSPORT.md)): instead of writing new pixels, NebulaScope fits each
channel's Black/Mid/White so the *display* matches the transported colours —
completely non-destructive, so nothing can posterize and noise is never
amplified by the mapping. The colour match is close rather than exact
(cross-channel rotations lie outside the per-channel stretch family); the
status bar reports the per-channel fit RMSE so you can judge. The exact
pixel-writing mode remains available for when fidelity matters more than
data purity.

![Colour transport in a 1×3 split: source, reference, transported result](screenshots/transport.png)

### Measure PSF (Tools ▸ Measure PSF (Stars)…)

The stellar instrument from the *Measuring a telescope against Hubble*
appendix, in-app: isolated stars are detected and each is fitted with an
**elliptical Moffat** profile (Moffat because real seeing profiles carry
wings a Gaussian misfits, biasing FWHM low). The report gives, per
channel: the number of stars used, median FWHM along the major and minor
axes (in pixels, and in arcseconds when the image carries a plate
solution), the eccentricity and its position angle, the Moffat β, and a
**3×4 field map**. The field map is the diagnostic: a *uniform*
elongation axis across the frame is one-axis drift (guiding, flexure,
polar alignment); an axis that *rotates toward the corners* is optics
(tilt, coma, collimation). **Annotate stars** drops rotated-ellipse
annotations on the brightest fitted stars — axes proportional to the
fitted FWHM, angle the fitted PA — so the elongation pattern is visible
on the image itself; one undo step, and they save to the sidecar like any
annotation. The label selector adds each star's numbers next to its
ellipse: FWHM (arcseconds when a plate solution exists), eccentricity, or
both. Results are **cached per image**: re-invoking the menu item reopens
the report instantly, and the fits are redone only when the image
actually changed — on disk, by rotation, or by debayer mode. Best run on **linear** data: a stretch widens every profile
(see the appendix). Scripts: `action measure_psf`, then
`psfannotate [channel] [count]`.

### Remove Stars (Analytic) (Tools ▸ Remove Stars (Analytic)…)

A starless image with a **stated construction** rather than learned
weights — the first half of the original MCS decomposition (Magain,
Courbin & Sohy 1998), where the point sources are fitted and taken out
and the smooth component kept. Every star is fitted, brightest first on
the running residual, with a Moffat of this image's *measured* shape
(Measure PSF, run first if needed): position, amplitude, local
background with its gradient and curvature are free, and a star with an
unclipped core also gets its own width scale; the Moffat exponent stays
at the field's measured median, which thousands of stars set better
than any single fit. A **clipped core contributes nothing** — the flux
comes from the wings, as PSF photometry does with saturated pixels
masked — so saturated stars are removed with a photometrically
meaningful amplitude. Stars are detected by local contrast against
their own surrounding ring, so noise on bright nebulosity is never
mistaken for a star, and a fit keeps out the pixels of neighbours not
yet subtracted, so close pairs come out one at a time. The model is
subtracted out to where it drops under the noise. Inside the *core* —
where the model exceeded the core threshold (default 100σ), so that a
few-percent fit residual would show — the pixels are replaced by the
**harmonic continuation** of the surrounding ring (the Poisson integral
on a round disc: exact, no iteration, no geometry to print), with noise
at the measured σ so the statistics stay uniform. The disc *grows*
while the ring outside it still holds a coherent offset or excess
scatter compared with a control ring further out — a bright star's
wings are rounder than its core, and the fill then covers exactly what
the model could not explain, bounded by where the model itself drops
under the noise. Faint stars need no core: subtraction alone lands
below the noise. Nebular knots and galaxies fail the shape gate and
stay.

What sits under a filled core is a smooth guess, as under any starless
tool; here the guess is declared. The tool **certifies its own work**:
the new `_starless` entry's header states the construction and, per
channel, the stars removed, the cores filled, the clipped ones, and the
worst residual left in the ring around a core relative to its control
ring (1 is nothing left), flagging what a Moffat cannot describe —
reflection halos, ghosts, diffraction spikes. The `_stars` complement (input minus
starless) is added too, for *Combine Stars (screen)* and for inspecting
what was taken out. Script: `removestars [detect_sigma] [core_sigma]
[stars]`.

### Deconvolve to Target PSF (Tools ▸ Deconvolve to Target PSF…)

The appendix's closing experiment as a tool: **deconvolution with a stated
model**. The kernel is the *measured* stellar PSF — each channel's own
elliptical Moffat from Measure PSF (run automatically first if needed) —
and the target is a *declared* circular Gaussian of the FWHM you choose,
so the field elongation is corrected by construction. The two are applied
in a single linear pass (the MCS single-filter transform: deconvolve by
the measured optical transfer function, reconvolve by the target's —
never forming the explosive partial kernel), which makes every output
pixel a stated linear functional of the input.

Three properties carry the method's honesty:

- **Contract-first regularization.** With λ left on *automatic*, each
  channel walks a descending ladder and keeps the **largest** λ whose
  *delivered* FWHM — the deconvolved image re-measured by the same Moffat
  fitter — honours the declaration within 5%. More regularization is
  safer; the first rung that keeps the promise wins.
- **Delivered-PSF verification.** Whatever λ is used, the result's stars
  are re-fitted and the delivered figure is reported in the status bar
  and written into the entry's header, next to the kernel parameters, the
  target, and λ. The declaration is checked, not assumed.
- **Saturated-core protection** (on by default). Clipped stellar cores
  are nonlinear — no longer truth convolved with the PSF — and
  deconvolving them rings; the brightest ~0.005% of pixels keep their
  input values, feathered in.

**Noise prior (starlet-RED).** The pure filter is honest about noise: it
amplifies signal and grain alike by a known factor, and λ is precisely
the knob that caps it. When the grain is unwelcome, the *Noise prior*
option runs the same inversion with a denoiser **inside** it —
*Regularization by Denoising* (RED): each iteration denoises the current
estimate with a starlet (à-trous wavelet) soft-threshold — the
astronomical sparsity prior, a declared assumption rather than learned
weights — then re-solves the data-consistency filter with the denoised
image as prior mean. The prior weight μ plays λ's role, obeys the same
contract-first ladder, and the delivered PSF is verified on the result
exactly as before; what changes is that the background stays quiet at
the same delivered width (a property the test suite asserts). Near
bright stars the prior is feathered out entirely (and saturated-core
protection uses round, smoothly feathered footprints), so neither the
wavelet frame's geometry nor the protection's can imprint itself around
stars — the prior governs background and nebulosity only. The pure
filter remains the default — it alone has the "every output pixel is a
stated linear functional" property; the RED result's header states the
full variational model instead (kernel, target, prior, μ, iterations).

**Starless input (Kernel from: another image).** The blur model is
linear, so a *starless* product — StarXTerminator's output, say — obeys
the same model minus the one component that violated it: the clipped
stellar cores. Deconvolving the starless image with the kernel *measured
on its starry sibling* is therefore valid by linearity, and the whole
class of star-generated artefacts — ringing scales with source contrast,
and nebular contrast rings below the noise floor — never arises: no core
protection, no star-neutral zones, the noise prior governs everywhere.
Show the starless image, open the dialog, and set **Kernel from** to the
starry sibling in the list (same grid, same orientation); its PSF is
measured first if it has not been, and the dialog returns with the
kernel shown. Two commitments keep the method honest. The delivered PSF
is verified **by proxy**: the same filter (same kernel, target and
regularization) is applied to the starry sibling and *its* stars are
re-fitted — for the pure filter the certificate transfers exactly, under
the RED prior approximately (the prior is star-neutral on the proxy, so
its stars see the data term alone). And the header states the chain: the
kernel source, the proxy figure, and that the star removal upstream is
not part of the stated model — only the deconvolution is. A sanity check
refuses a source that does not read as the sibling: on one grid the
starry image minus the starless one is the stars-only image, never
strongly negative, and a vertically flipped grid (the RC-Astro
command-line tool writes its FITS that way) or unrelated data fails at
the percent level — rather than silently getting a mirrored kernel.
Script: `deconv … from <row>` with the sibling's 1-based list row.

No sibling is needed at all with **Remove stars first (analytic)**: the
image's stars are removed by the tool above inside the same run, the
filter is applied to that frame, and the delivered PSF is verified by
proxy on the starry input — the whole chain, star removal included, is
then a stated operation. The intermediate `_starless` entry lands in
the list with its residual report, and the product is named
`_starless_deconv`. Script: `deconv … starless`.

The result is a **new in-memory list entry** (like Combine) carrying the
source's plate solution, stretch, and annotations — *Save Data As…* keeps
it. Run it on **linear** data: on stretched data neither the measured
kernel nor the linear model is valid. A target ~25% below the measured
width is reliably reachable; more aggressive targets are increasingly
paid for in regularization (watch the delivered figure). Script:
`deconv <target_fwhm_px> [lambda]`, or
`deconv <target_fwhm_px> red [iters] [weight]` for the noise prior,
either followed by `from <row>` for a starless input.

### Gaia DR3 lookups (online)

Two instruments over one connection to ESA's Gaia DR3 archive, both
requiring a plate solution. Only sky coordinates ever leave the machine;
offline, both fail softly with a status message.

- **Identify Star in Gaia DR3** (right-click on or near a star). The
  click is first refined to the star's *fitted centre* (a Moffat fit on a
  small cutout), then cone-searched; the **nearest** catalogued source —
  identification, not brightness — is reported in the status bar with its
  `source_id`, G magnitude, BP−RP colour, parallax (and the implied
  distance), and the separation from the fitted centre. A small violet
  annotation is dropped at the source's **catalogue position** — any
  offset from the star's centre is your plate solution speaking.
- **Gaia DR3 Overlay of Visible Region** (right-click). The brightest
  catalogued sources in the region **currently on screen** (default 500,
  G-magnitude labels on the brightest 30), drawn at their catalogue
  positions as one undo step — local inspection is the natural grain,
  and zooming out first covers the whole frame. Systematic offsets
  reveal plate-solution distortions; close pairs can be measured against
  the catalogue in-app. Dense galactic-plane fields are handled by a
  bright-first magnitude ladder, so the query stays fast everywhere.

In both cases DR3 positions (epoch 2016.0) are **propagated by proper
motion to the frame's `DATE-OBS`** before matching or drawing — nearby
stars move arcseconds per decade, and an honest match must account for
it. Scripts: `gaiastar <x> <y>`, `gaiaoverlay [count] [labelN]`.

## 12. Split views & linked navigation

**View ▸ Split View…** — one dialog with rows × columns spinners (max 5×5).

![2×2 split comparing renditions, one active cell](screenshots/split-views.png)

- One cell is **active** (blue border) — the histogram, info panel, tools,
  and rotation act on it. Click any cell to activate; then click a list
  entry to load it there — or simply **drag a list entry onto any cell**:
  the cell activates and shows that image (the row stays in the list;
  dragging *within* the list still reorders). Each cell keeps its own decoded image, so
  comparisons don't re-decode (unlike blinking large files).
- **Values in all views** (**V**, View menu; a toggle) — while comparing,
  hovering the active view shows the coordinates and pixel value(s) under
  the pointer as a small overlay in **every** cell, each read from *its
  own* data at the corresponding pixel: the same coordinates for
  same-size or unlinked views, and through the alignment for a
  calibrated pair, and a small **crosshair** in every cell marks the pixel
  being read — the tell-tale when two views are not where you think.
  Independent of the histogram panel's readout line (which keeps showing
  the active view only). Off again with **V**. (In the overlay layout a
  floating panel can hide a readout or crosshair; **Tab** clears them.)
- **Automatic linking** — cells with images of identical dimensions share
  zoom/pan. The **⇄** button on each cell opts out.
- **Calibrated linking** (different sizes) — align the two views manually
  (zoom/pan/rotate until features match), then tick **⇄** on the second
  image: the current correspondence becomes the calibration, and from then
  on the views navigate together, each at its own pixel scale. Calibrations
  survive rotations and flips of either image.
- **Match from plate solutions** (**M**) — when both views carry an
  astrometric solution (§10), **M** needs no picking at all: the
  correspondence is *computed* — pixel → sky in one image, sky → pixel in
  the other — sampled over the sky area the two fields share and fitted by
  an affine map (a projection is not affine, but is to far below a pixel
  over a few-degree field; the status bar reports the residual). With more
  than two views, the active view is the anchor and every other solved
  view matches to it. Unsolved views fall back to features:
- **Match from features** (**M**, then **Shift+M**) — calibrate by
  pointing instead of by eye. Rough-align the two views, press **M**,
  click a star (or any feature) in one view — a crosshair marks it — then
  click the *same* star in the other view. One pair **snaps the
  translation** exactly (scale and rotation stay as you aligned them). For
  a full fit, press **Shift+M** and click a *second*, different feature in both
  views: two pairs determine **scale + rotation + translation** in closed
  form (four equations, four unknowns — exact on both features, no
  fitting). The views are calibration-linked immediately; **V** then shows
  whether the crosshair lands on the stars everywhere else. **Esc** cancels
  a pick in progress; plain **M** starts over.
- `--split RxC` sets the grid from the command line (§13).

![NGC 7331 with SN 2025rbs: C11 (left) beside a 180mm camera lens (right)](screenshots/split-supernova.png)

*What linked views are for: the same supernova captured by two instruments —
a C11 and a 64mm-aperture telephoto lens — compared side by side, each at
its own pixel scale. With calibrated linking (⇄) engaged, panning and
zooming interrogate both optics at the same sky position.*

![Eastern Veil, two nights: Vixen 102/900 doublet, 5 h (left) matched to a TS 80/380, ~1 h (right), colours transported non-destructively](screenshots/veil-two-nights.png)

*Two acquisitions of the Eastern Veil (NGC 6992), matched and compared.
Left: 5 h with a Vixen 102/900 mm doublet, by a friend. Right: about 1 h
with a TS 80/380 mm refractor. The views are matched (**M**) so the same
filaments sit under the same pixels at each instrument's own scale, and
the colours are transported non-destructively (§11) toward the left
rendition — so what remains different is signal: integration time and
focal length, not processing. The comparison instrument in one frame:
computed geometry, untouched pixels, a probe (**V**) that reads both at
the same sky position.*

## 13. Command line

```
nebulascope [options] [files...]

  files                  Images to open (shell globs, or NebulaScope expands
                         unexpanded * ? [ patterns itself).
  -l, --list <file>      Load a saved image list.
      --split <RxC>      Split the view (max 5x5) and assign the first R*C
                         images to the cells in raster order.
      --shared-stf       Auto-stretch the first image and share that stretch
                         with every loaded image (same-session frames).
      --lang <code>      Override the UI language for this run (en, fr, it,
                         or system). The default is Preferences ▸ Language.
      --orient <mode>    How plate-solved FITS files are oriented when opened,
                         for this run: stored, sky (flip and quarter turns
                         only) or sky-exact (north exactly up, resampled).
                         The default is Preferences ▸ Orientation at open.
      --mouse <mode>     Right-button drag for this run: default (pan) or ds9
                         (contrast/bias). The default is Preferences ▸ Mouse.
      --run <script>     Execute a command script and exit with the number of
                         failed assertions (testing/batch; headless with
                         QT_QPA_PLATFORM=offscreen). One command per line,
                         #-comments; see below and tests/smoke.nsc.
      --run list         List all script commands with one-line summaries.
  -h, --help [command]   This help — or the detailed help of one script
                         command, e.g. nebulascope --help transport.
  -V, --version          Version and exact build id (git describe).
```

Examples: `nebulascope *.fits` · `nebulascope --list tonight.txt` ·
`nebulascope --split 1x2 lum.fits ha.fits`.
A `.reg` file given with an image is imported onto it (§9).
(macOS: invoke the binary inside the bundle, or symlink it onto your PATH —
see docs/BUILDING-macos.md. Finder-injected `-psn` arguments are ignored.)

### Script commands

A script drives the real application, one command per line. The
application itself is the reference: `nebulascope --run list` prints every
command with a one-line summary, and `nebulascope --help <command>` its
usage and details. By purpose:

| Purpose | Commands |
|:--------|:--------------------------|
| Files and list | `open`, `show`, `next`, `prev`, `split`, `activate`, `tag`, `tagsort`, `tagremove`, `tagmove` |
| Stretch and display | `fn`, `autostf`, `reset`, `window`, `axis`, `adjust`, `contrastbias`, `stfall`, `cmap`, `cmapmod`, `blackpatch`, `transport`, `debayer` |
| Geometry | `rot90`, `flip`, `rotate`, `crop`, `skyorient` |
| Annotations and catalogues | `importreg`, `psfannotate`, `gaiastar`, `gaiaoverlay`, `simbadprobe` |
| Processing | `removestars`, `deconv` |
| Output | `export`, `save`, `saveann`, `bake`, `screenshot` |
| Synthetic input | `histdrag`, `viewdrag`, `hover`, `regpick`, `action`, `dialog`, `dlgclick`, `dlgcombo`, `panels` |
| Control and tests | `assert`, `waitloaded`, `sleep`, `quit` |

`action <name>` triggers any menu action by its shortcut-registry name
(for example `toggle_grid`, `orient_to_sky`, `measure_psf`); avoid actions
that open a modal dialog, which would block the script, and use `dialog`
for the dialogs that can be driven. `assert` checks the displayed image
and the session (`size`, `channels`, `rows`, `annotations`, `skyoriented`,
`pixel`, `range`, `stretch`, `adjust`, `fn`, and more); the process exits
with the number of failed assertions. `waitloaded` blocks until the image,
its statistics and the list are ready, which is the deterministic
alternative to a fixed `sleep`.

**A scripted run never touches your settings.** With `--run`, the
preferences, the shortcuts and the recent-files lists live in a private
temporary directory that is removed on exit. A script therefore starts
from the built-in defaults on every machine, which also makes it
reproducible, and nothing it opens appears in **File ▸ Open Recent**. Set
what a script needs inside the script (`skyorient`, `debayer`, …) or with
the per-run options above (`--orient`, `--mouse`, `--lang`).

## 14. Export

In every save dialog, **click any existing image name to adopt its base
name** — FITS, XISF or picture files alike; the extension always comes
from the selected format. Clicking `M81.xisf` in a PNG export prefills
`M81`, saved as `M81.png`; with the matching format selected the original
name reassembles exactly, for overwriting or re-saving.

- **File ▸ Save Data As…** — the *data* (Float32, current orientation):
  FITS, XISF, or 16-bit TIFF. Saving an in-memory result renames its list
  entry to the file. **XISF interop:** float data are normalized to [0,1]
  (PixInsight's convention; `NSSCALE`/`NSZERO` keywords record the original
  range). Saving **FITS** preserves metadata carefully: keyword values keep
  their natural types (numbers stay numeric, not quoted strings), and when a
  PixInsight-native XISF carries its metadata only as XISF *properties*, the
  standard keywords (DATE-OBS, EXPTIME, FOCALLEN, XPIXSZ, RA/DEC, INSTRUME,
  …) are synthesized from them — units converted where the conventions
  differ. The XISF **compression** choice — Zstd (smallest; silently falls back
  to Zlib if your libXISF build lacks it), Zlib (widest compatibility), or
  Uncompressed — sits **inside the save dialog** (enabled when the XISF
  format is selected); blocks are byte-shuffled for better ratios, and the
  choice is remembered for the session.
- **File ▸ Save Stretched As…** — bakes the current display transfer
  (stretch + adjustments) into Float32 FITS/XISF/TIFF. Same XISF
  compression prompt.
- **File ▸ Export View As…** (⌘E) — the *displayed* image (stretched,
  colormapped): PNG / JPEG / TIFF / WebP. The format options live **in the
  export dialog itself** — no follow-up prompts: **8- or 16-bit** depth for
  PNG/TIFF (16-bit is built from the float render — band-free gradients),
  **quality** for JPEG/WebP; each enables with the matching format.
- **File ▸ Export Zoomed Region As…** (⌘⇧E) — same, but only the visible
  region — *as shown*: when a calibrated Match has put a rotation into the
  view, the export is resampled through it (WYSIWYG), not the unrotated
  bounding box. Scripts: `export region <path>`.
- **File ▸ Export / Import Image List…** — session round-trip (§7).
- Annotations and adjustments export via their JSON sidecars (§9).
- **On macOS the two rich save dialogs are native** (`NSSavePanel`): the
  format, depth/compression and quality controls sit in a native accessory
  row under the file browser — sidebar favourites, iCloud locations and
  folder behaviours included. Clicking any listed image still adopts its
  base name, and the saved extension always follows the chosen format.
  Other platforms keep the equivalent Qt dialog.

## 15. Layout, preferences & customization

- **Overlay layout** (default): the image list/info and histogram float
  translucently over the canvas. **O** switches to the classic docked
  layout and back. Panel opacity is a preference — 100% (opaque) is fastest.
- **Tab** — image-only mode (all panels hidden; Esc exits). **Fullscreen**
  on its own shortcut; **⌥F** is the green button on a key: native full
  screen in/out on macOS (menu bar hidden, own Space; on Linux/Windows it
  maximises/restores). **H** hides the scrollbars **and all view
  chrome** — the active-cell border and link buttons — in every view: a
  fully clean canvas (pans still work), e.g. to preview a wallpaper
  rendition in fullscreen.
- **Preferences…** (application menu on macOS):
  - **General** — interface language (system default / English / Français /
    Italiano — applied at the next launch; the `.nsc` script language and CLI output
    stay English, as a locale-independent API); default annotation colour,
    text size, line thickness; RA/Dec grid density; sidecar auto-load;
    overlay panel opacity; recent files list sizes; **image cache** size —
    decoded images kept in memory (default 4096 MB) so switching back to a
    recently viewed image is instant. The operating system only caches the
    file *bytes*; the slow part of a large master is the decode
    (decompression, float promotion, debayer, statistics), and that is what
    this cache keeps. Least-recently-viewed entries are dropped first; an
    externally modified file is never served stale (the cache checks the
    file's timestamp on every hit, and the auto-reload watcher evicts
    eagerly). 0 disables it. While you view an image, its list
    **neighbours prefetch** in the background — blinking is instant even on
    the first pass through a batch. A decode that does have to run for a
    list click, a blink or an open happens **off the interface thread**:
    the window stays live on the previous image, the status bar names the
    file being decoded at once, and a busy indicator joins it if the decode
    runs past four seconds. If you move on to another row meanwhile, the
    latest choice is the one shown; every decode that finishes still enters
    the cache. **Mouse** — right-button drag adjusts contrast/bias as in
    SAOImage DS9 (off by default: right-drag pans; see §6). **Orientation
    at open** — *as stored in the file* (default), or *as the sky*: a
    FITS file that carries a plate solution is then oriented when it is
    opened, east left of north and north up, exactly as **Orient to Sky**
    would. The first "as the sky" choice uses a flip and quarter turns only
    — every pixel keeps its value, north ends within 45° of up, and a
    standard unrotated frame comes out exactly as DS9 shows it; the second
    also rotates out the remaining angle, which resamples. The orientation
    is recorded like one you applied by hand: annotations, sidecars and
    DS9 regions follow it, and **Reset Orientation** shows the file as
    stored. It applies to files opened after the change, to FITS only
    (XISF frames come from PixInsight already in sky parity), and never to
    a file without a plate solution. Both this and the mouse setting can
    be set for one run from the command line (`--orient`, `--mouse`)
    without touching the saved preference.
  - **Shortcuts** — every action's binding, editable; stored in
    `shortcuts.ini` (empty value disables; stale clashes revert). Each
    entry records the default it was written with (`name.default`), so
    when a release changes a default key, bindings you never touched
    follow the new default while your own customisations are kept.
- **About** — version and copyright come from `src/app/AppInfo.h`
  (user-maintained), followed by the exact **build id** (`git describe`,
  e.g. `v0.92-3-ga6a8118`, `-dirty` when built from uncommitted changes) —
  so a test binary always says which commit it is. Also on the command
  line: `--version`.
  The dialog also states the licence: NebulaScope is free software under
  the GNU General Public License, version 3 or later (file `LICENSE`).

## 16. Troubleshooting

- *"No 2-D image in primary HDU"* — the image lives in an extension; pick
  the HDU from the image list entry.
- *Washed-out or black view* — Reset, then Auto STF; check the window
  handles aren't collapsed.
- *Adjustment sliders seem inert* — colour sliders (Temp…Vibrance) are
  disabled for mono images; tone sliders work everywhere.
- *A colour-calibrated (SPCC/PCC) image looks uncalibrated* — per-channel
  **Auto STF** (U) equalises the channels, cancelling the calibration's
  balance on screen. Use **Auto STF (linked)** (Shift+U), which preserves
  it — or save from PI with its STF active: the saved display function is
  applied on open.
- *NebulaScope XISF looks like noise in PixInsight* — fixed in v0.84+
  (floats normalized to [0,1]); re-save the file. Compressed blocks
  (v0.86+) are PI-verified and not the culprit.
- *RA/Dec missing on an XISF* — confirm the file carries
  `AstrometricSolution:*` or `PCL:AstrometricSolution:*` properties (Info
  panel filter: `Astrometric`).
- *An XISF saved by PixInsight 1.9.6 fails with "ZSTD decompression failed",
  or opens without RA/Dec* — that version changed how compressed data and
  plate solutions are stored. Update NebulaScope; a build from source needs
  libXISF 0.2.18 or later.
- *Annotations misplaced after import* — they map through the recorded
  orientation; if the sidecar predates v0.12, re-orient and re-save once.
- *A professional FITS frame looks mirrored, or upside down compared with
  DS9* — NebulaScope draws the first row of a file at the top, DS9 at the
  bottom. **Image ▸ Orient to Sky** puts north up and east left for every
  plate-solved image in the list (§8); **Preferences ▸ Orientation at
  open** does it for every FITS you open (§15).
- *North Up leaves east on the right* — a rotation cannot undo a mirror;
  use **Orient to Sky**, which flips first when the plate solution says so.
- *Right-drag pans but you expected DS9's contrast/bias (or the reverse)* —
  **Preferences ▸ Mouse**. With either setting, Ctrl, Alt or ⌘ +
  right-drag adjusts contrast/bias, and Shift+left-drag pans (§6).
- *Some DS9 regions did not import* — the status bar says how many and
  why. Regions given in sky coordinates need a plate-solved image; `panda`
  shapes, `compass`, `composite` and the `fk4`/`ecliptic` systems are not
  read (§9).
- *Identify in SIMBAD reports that no server answered* — the Strasbourg
  site and both mirrors were tried; check the network. The servers are
  checked again at the next lookup (§10).
- *A script ignores my preferences or shortcuts* — by design: a `--run`
  session uses private default settings (§13).
- *Slow zoom/pan with overlay panels* — set overlay opacity to 100% in
  Preferences (translucency costs repaints).
- Build issues — see `docs/BUILDING-{macos,linux,windows}.md`.
