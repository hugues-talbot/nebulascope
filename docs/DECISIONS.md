# NebulaScope — Design Decisions

Why things are the way they are. Newest entries at the bottom; don't delete
entries when circumstances change — strike through and note the successor.
(Companion to [ARCHITECTURE.md](ARCHITECTURE.md); this file records the *why*,
that one the *what*.)

## Core model

- **Everything promotes to Float32 on load.** One pipeline code path, NaN as
  the universal blank. Memory cost accepted (2× for 16-bit data) for the
  simplicity; original bit depth is recorded for save-time choices.
- **Display never touches data.** All stretch/adjust/colormap work happens in
  a render-only pipeline (StretchModel → DisplayRenderer). "Save Stretched
  As" is an explicit, separate bake.
- **Per-image state is keyed by path** (`m_*ByPath` maps in MainWindow), not
  per view. Views are dumb displays; a revision counter (`m_xformRev`)
  invalidates a cell's stashed pixels when the image's orientation changed
  elsewhere. Decision made after the "black border" bug family (see below).

## Histogram / stretch

- **Linear stretch = the window; nonlinear modes live inside it.** Log,
  Asinh, GHS all compose with the linear window and get the full widget
  width for their controls. Rationale: astronomical dynamic range makes the
  useful window a sliver of the data range — controls must operate on the
  window, not the range. *Refined (v0.96): the plot's axis is a zoomable
  view, not a constraint.* The fit-to-data/window remains the default
  framing, but handles live on a domain one full span beyond the data on
  each side (black below min, white above max, GHS SP/LP/HP outside the
  window) — the renderer's affine windowing was always well-defined there,
  and the GHS curve stays a valid monotone transfer since its slope
  function is positive everywhere. Motivation: the Siril GHS workflow
  (symmetry point on the histogram mode) was structurally impossible when
  the black point had clipped the mode out of the window.
- **RGB histograms share one pooled axis by default.** Per-channel
  normalisation (each channel over its own [min,max]) silently equalises
  the channels in the plot and hides exactly the offsets colour alignment
  needs to see. Common axis is the honest default; switching is
  display-invariant (handles are re-expressed on the new ranges). One
  consumer must NOT be pooled: the DisplayFunction import's far-white
  rebase reads t = 1 as the channel's own data maximum, so it runs on
  per-channel ranges and the pooling happens afterwards.
- **GHS follows the PixInsight formulation** (exponential-response D, focus
  b, SP symmetry point, LP/HP protection), windowed like Log/Asinh.
- **LUTs hold only the curve shape; windowing is per-pixel float — and every
  LUT consumer INTERPOLATES.** 4096-entry LUTs sampled over the *windowed*
  coordinate. Re-windowing inside the LUT posterizes narrow windows — this
  was rediscovered painfully twice; don't "optimize" it back. Third
  rediscovery (v0.96): the combine's "As displayed" bake read the LUT with
  NEAREST lookup while the display interpolated — through a steep GHS
  (slope ~100 around SP-on-the-mode) adjacent entries differ by slope/4096,
  so the baked DATA posterized to ~40 levels while the screen looked
  smooth. A steep transfer turns input quantization into output steps;
  interpolate, always, everywhere the LUT is read.
- **First view of an image = plain min→max linear ramp** (like Reset). The
  earlier percentile "boost" guessed wrong too often; Auto STF / Auto Linked
  are the explicit boosted options.
- **Post-stretch adjustments** (brightness/contrast/gamma/shadows/highlights/
  BP/WP + temp/tint/hue/sat/vibrance) apply to the stretched [0,1] values:
  tone ops compose into the LUTs (free), colour ops run per pixel only when
  non-identity. They are per-image state, persisted in annotation sidecars.

## Geometry

- **Orientation is a replayable history** (`m_xformByPath`), canonicalized:
  arbitrary rotations commute to the tail (angle negates across mirrors) and
  merge into at most ONE trailing rotation. Consequence: net-zero rotations
  restore exact original dimensions; expansion borders cannot accumulate.
  (Supersedes the earlier "record ops verbatim, never merge" rule, which
  caused permanent black borders.)
- **Arbitrary rotation is absolute**: always ONE resample from the pristine
  base, never rotation-of-rotation.
- **Every geometric op feeds four consumers**: pixels, annotations, WCS,
  view-link calibrations. Adding a new op means updating all four.

## Formats / interop

- **XISF float output is normalized to [0,1]** (NSSCALE/NSZERO keywords keep
  the inverse map): PixInsight assumes the [0,1] bounds convention and
  renders out-of-range floats as noise.
- ~~**XISF data blocks are written uncompressed by default.** The older gitea
  libXISF's compressed (shuffled) blocks decode as structured noise in
  PixInsight. Re-enable LZ4 only after a PI round-trip test with the
  installed libXISF.~~ *Superseded (v0.86): the "noise" was the
  un-normalized-float bug all along — libXISF ≥ 0.2.13 compressed output was
  verified spec-conformant and PI-round-tripped. Blocks are now compressed
  (byte-shuffled) with a save-time Zstd/Zlib/Uncompressed choice; Zstd falls
  back to Zlib where libXISF lacks it.*
- **FITS multi-HDU**: list entries expand per image HDU; "no 2-D image in
  primary HDU" is handled by scanning extensions.
- **Sidecars** (`<image>_annotation.json`) carry annotations + orientation +
  display adjustments. Manual *Load Annotations* re-maps shapes onto the
  current view (ignores the file's orientation as a view instruction);
  auto-load applies it.

## Tools

- **Colour transport (OT)** runs on the "as displayed" renditions, estimates
  distributions only from each view's *visible* pixels, excludes saturated
  pixels (≥0.98), and — for rotated sources — runs in the disk frame and
  adopts the orientation history afterwards (never bakes borders).
- **Star recomposition = screen blend** `1−(1−a)(1−k·b)` on displayed
  values; separate small dialog (Combine Stars), not a mode of Combine
  Channels (that dialog is mono-plane/role based).
- **Combine Channels "As displayed" prenorm** merges channels through their
  current view stretches — the user's prepared renditions are the input.

## UI / performance

- **Rendering is async and coalescing** (QtConcurrent): sliders never block;
  intermediate states are skipped. A frame is shown only if its source
  pixels are still current (pointer+size identity check). ImageData copies
  are DEEP — capture identity *before* copying.
- **Overlay panels are opaque by default**: any translucency defeats Qt's
  repaint clipping and slows zoom/pan. Opacity is a preference (50–100%).
- **Adjust sliders: click first, then wheel** — hover-wheel must not silently
  edit the display.
- **256→4096-level LUTs** killed visible banding; dithered 8-bit output
  handles the rest.
- **The display block is a specified, reference-implemented format.**
  The sidecar's `display` key is not private state: it has a schema
  version, names instead of enum integers, a written spec (TRANSPORT §6)
  mapping every field to an equation, and a standalone NumPy renderer
  (tools/render_sidecar.py) that CI checks against DisplayRenderer::
  renderFloat to a few float32 ULPs per pixel (tests/conformance). The
  point is scientific: a stretch becomes explainable and reproducible in
  other software, and a transport fit becomes a diffable object. Rule:
  any change to the transfer/adjustment math updates spec, reference,
  and schema version together — the conformance test is the tripwire.
- **Values in All Views = the link transforms made visible.** The per-cell
  readout + crosshair (V) is not new machinery: it fans the hovered pixel
  through the very `world` transforms calibrated linking navigates with, so
  the crosshair shows where the software BELIEVES the correspondence lies.
  That turns calibrated linking from a navigation convenience into a
  measurement instrument with a visible error — hover a star, see whether
  the other view's crosshair lands on it. Principle worth reusing: when a
  hidden state drives behaviour (a transform, a fit, a calibration), the
  cheapest high-value feature is usually to render that state, not to add
  a new one. (Prior art — DS9's crosshair lock, medical viewers — assumes
  a shared WCS or identical geometry; this works on unsolved frames of
  different scale/rotation aligned by eye, which is the comparison case
  that actually occurs in the field.)
- **Save dialogs: native on macOS via NSSavePanel accessory views.** Qt can
  host inline option rows only in its own non-native dialog — which is why
  the rich save dialogs were Qt-drawn at first. The platform's intended
  design for save-with-options is the accessory view (cf. Preview's export
  panel): MacSavePanel.mm reproduces the three behaviours that forced
  non-native (inline format-reactive options, every image type clickable,
  base-name-only adoption) with native controls, and enforces the
  chosen-format suffix in the delegate at OK time (no "name.xisf.png").
  Other platforms keep the Qt dialog: Windows' IFileDialogCustomize is not
  exposed by Qt.
- **Batch row removal runs signal-blocked, one display fix-up at the end.**
  Removing list rows one by one has a hidden cascade: whenever the row
  being deleted is the *current* one, Qt promotes its neighbour to current,
  and an unblocked `currentRowChanged` then synchronously decodes, stretches
  and renders that image — which is itself deleted next, promoting another.
  One full decode per closed row. The trap arms exactly when the current row
  sits at the top of the removal order, which is where a blink session
  leaves it (Space wraps to the top after the last image), so "close all"
  after culling hit it every time. Measured on 300 × 4 MB FITS blinked
  through then closed: +4.4 s with the cascade, +0.3 s with removals
  signal-blocked and a single explicit re-display at the end — and the cost
  scales with image size (tens of seconds for a session of full-size subs).
  Rule of thumb: any loop that mutates list rows must hold a
  `QSignalBlocker` and reconcile the display once, after the loop.

## Build / release

- **CI**: GitHub Actions build macOS (official Qt + macdeployqt), Linux
  (system Qt), Windows (vcpkg + FindCFITSIO stub + libXISF from gitea).
  All three jobs need the Qt image-formats module (TIFF/WebP plugins live
  there, not in qtbase). Tags `v*` publish a Release (zip ×3 + .deb).
- **Tests are framework-free CTest binaries** (`tests/nstest.h`) plus a
  scripted smoke run of the real app (`tests/smoke.nsc`, offscreen QPA) —
  the CI gate since v0.85. Failing ctest output is published to the job
  summary so failures are diagnosable from the run page. Test fixtures in
  `tests/testdata/` are explicitly exempted from the data-file gitignore
  rules (a `*.fits` ignore once silently swallowed the smoke fixture).
- **`src/app/AppInfo.h` is user-maintained** (version/copyright/About) — the
  assistant never rewrites it unasked (see CLAUDE.md). Version also lives in
  CMakeLists (CPACK), CITATION.cff and vcpkg.json; bump all four when
  tagging.
- **`-psn` arguments** (Finder) are ignored by the CLI parser.

## The visible region is a quad, not its bounding box (2026-08-30)

A calibrated Match legitimately puts a rotation into a view's navigation —
and `visibleImageRect()`, the bounding box of the rotated viewport quad,
silently became a *superset* of what the user saw. Three consumers
inherited the lie: OT's relevance masks sampled off-screen sky (the field
report: lossless transport of the pillars washed to khaki because the
reference distribution was dominated by surrounding nebulosity — reproduced
exactly by feeding OT a mismatched region), Export Zoomed Region wrote the
unrotated bbox ("not what I see"), and Crop to Visible cropped it. The fix
is one distinction, applied per consumer's needs: distribution *sampling*
(OT, crop) takes the largest rectangle INSIDE the visible quad — a subset
is a fair sample, a superset is contamination — while *export* renders
WYSIWYG through the view transform at ~1 image px per output px. Lesson:
any API returning "the visible region" as a QRect bakes in the assumption
that navigation is axis-aligned; every caller written before rotation
existed inherits that assumption invisibly.

## The hue knob that could never turn (2026-08-30)

Lossless colour transport washed out on STARLESS pairs and worked on starry
ones — the user isolated the variable in the field. The mathematics first:
stars pin all three channels at the bright end, dragging OT's map into the
per-channel family; a starless pair's transport is almost purely a
cross-channel rotation, which per-channel curves cannot express at all. The
colour-adjustment stage exists for exactly that — and it never worked,
because fitColorAdjust swept every field over [-1, 1] while hue is in
DEGREES: the one parameter able to rotate a palette was capped at one
degree. Fixed with per-field domains and a coarse scan before the golden
section (the hue objective is multimodal; descent from zero misses a
distant rotated minimum). Ground-truth unit test: a synthetic 60-degree
rotation must be recovered to <1 degree. Both lossless options now default
on (user call). Lesson: a fit that silently returns "no improvement" for a
whole parameter looks identical to a hard problem — sweep domains deserve
the same per-field scrutiny as the parameters themselves.

## The colour stage is a matrix, not four sliders (2026-08-30)

Even with hue freed, the lossless transport fit kept failing on starless
pairs — this time to grey, the MMSE escape of a SEQUENTIAL fit (curves
first against a rotated target, colour after on the curves' compromise).
Two changes. First, the fit alternates: each round re-fits the per-channel
curves against the colour-INVERTED target (the colour stage is invertible
in closed form), block coordinate descent instead of a one-shot pipeline.
Second, the colour stage itself became a full 3×3 mixer solved by weighted
least squares in closed form — temperature, tint, hue rotation and
saturation are all linear in RGB, so the matrix subsumes the slider family,
and its normal equations have no multimodality to trap a line search. The
display block spec moves to schema 2 (optional adjust.mix; written only
when present, so every existing sidecar and reader is untouched), with the
reference renderer and a conformance case updated in the same commit.
Lesson: when a fit keeps landing on desaturation, the family is too weak —
grey is what least squares does when the right map is outside the model.

## The histogram shows the result; the image waits for your hand (2026-08-31)

Two user calls from field practice with Siril's GHS, landed together
because each makes the other affordable. The histogram's filled shape is
now the OUTPUT distribution — the result of the current stretch — computed
as the measure pushforward of the input bins through the transfer curve:
no image pass, microseconds, so it tracks every drag tick. (Pushforward,
not point-mapping: mapping bin centres combs the plot wherever the curve's
slope exceeds one; each input bin's mass spreads over the output interval
of its edges.) The input histogram stays as a faint dotted outline, because
the grips live on its axis. And because that live feedback is free, the
image render — seconds per frame on a 60-Mpx master — is deferred entirely
until the grip or slider is released: one render, from the final state.
The old async-coalescing pipeline stays for everything non-interactive.
Lesson: when live feedback is demanded of something expensive, look for a
cheap statistic that answers the same question — the user was never
watching individual pixels during a drag; they were watching the
distribution.

## The PSF study comes home (2026-09-01)

The star_fwhm instrument — the linear stellar PSF measurement validated
against PixInsight in the Hubble study — is now Tools > Measure PSF, in
C++ inside astro_core. The user's design call shaped it twice. First, the
language: not a Julia (or any) sidecar runtime, whose "menu items if
available" would mean features existing on some machines and not others —
the numerics are 500 lines of C++ once the app's own detection, WCS and
annotation machinery is counted, and a native feature is testable in
ctest (an exact synthetic-Moffat recovery test, plus a field-recovery
test with ground truth). Second, the reporting: numbers alone do not show
a drift axis, so the report dialog drops ROTATED-ELLIPSE annotations on a
sample of fitted stars — the annotation model already had angleDeg
waiting — making the elongation pattern a visible overlay rather than a
table. One implementation lesson for the ages: a circularly-symmetric
initial guess zeroes the rotation gradient, and an LM solver that treats
the resulting singular system as fatal (rather than damping through it)
fails on every star — the second silently-pinned-parameter bug of this
project, found the same way (ground truth or it did not happen).

## Cache the decode, not the bytes (2026-09-01)

The user asked the right question precisely: app-level cache, or trust the
OS? The OS page cache spares only the disk read, and for a compressed
500 MB XISF the read is the cheap half — zlib inflation, byte-unshuffle,
Float32 promotion, debayer and statistics dominate, and they repeat on
every list switch. The decoded-image LRU (core/ImageCache) keeps the
POST-DEBAYER, DISK-FRAME decode plus its statistics; rotation replay and
per-image stretch memory sit on top exactly as on a fresh read, so cache
hits are semantically invisible. Correctness over speed at the boundary:
every hit re-checks the file's mtime+size (an external overwrite is never
masked), the auto-reload watcher evicts eagerly, and debayer changes —
per-image or global-algorithm — invalidate, because entries are
post-debayer. Measured: reopening a 495 MB master costs 0.3 s against a
13 s cold decode. The budget is a preference (default 4096 MB, 0 = off) —
the eviction boundary is honest and visible, unlike the page cache's.

## Starless deconvolution: kernel from the sibling, audit by proxy (2026-09-04)

Every star-generated artefact the deconvolution ever produced — the
square frames, the ringing moats, the wavelet halos — was the filter's
response to a source no Moffat describes: a clipped core, a contrast a
million times the sky. The protections built against them (round core
protection, star-neutral prior zones, apodized kernel) treat symptoms.
The principled cure is the user's own earlier design: apply the filter to
the STARLESS image. The blur model y = k * (n + s) is linear, so the
starless product obeys it minus the one component that violated it;
deconvolving it with the kernel measured on its starry sibling is valid
by linearity, and nebular contrast rings below the noise floor — no
protection, no neutral zones, the prior wanted everywhere. Two
commitments keep it honest, both enforced in code: the delivered PSF is
audited BY PROXY (the same filter on the starry sibling, its stars
re-fitted — exact for the pure filter by linearity, which a ctest asserts
as deconv(n + s) = deconv(n) + deconv(s); approximate under RED), and the
header states the chain (kernel source, proxy figure, and that the star
removal upstream is not part of the stated model). UI shape per the
user: a "Kernel from" selector INSIDE the existing dialog, not a new
menu; the sibling is measured on demand and the dialog returns with the
kernel shown; script `deconv … from <row>`. Live on a 2048-px crop of
the M16 master with its StarXTerminator sibling: delivered by proxy
1.96/1.92/1.95″ on a 1.90″ declaration (the starry control: 1.95/1.92/
1.95″), and at the twelve brightest star sites the annulus minima of the
starless product sit where the input's were (−0.3 to −3.9 noise sigmas)
while the starry control carries the physical moats (−7.6 and −12.7 σ at
the two saturated stars). One trap found on the way, now a guard: the
rc-astro CLI writes its FITS vertically flipped, and a flipped sibling
would have handed the filter a mirrored kernel — the starry-minus-
starless residual is the stars-only image, never strongly negative, so a
percent-level fraction of strongly negative pixels refuses the source.

## Analytic star removal: the MCS decomposition's first half (2026-09-06)

The starless deconvolution had one weak point: the star removal upstream
was StarXTerminator's, learned weights outside the stated model, and the
header had to say so. Asked whether the starless frame could be computed
in-app, the answer was that the deconvolution needs far less than a
cosmetic starless image: only that the residual near every core be
smooth and low-contrast, since artefacts scale with contrast. That is a
classical construction — the first half of Magain, Courbin & Sohy's
original algorithm, point sources fitted and taken out. core/StarRemove:
per star, brightest first on the running residual, a Moffat of the
measured field shape with free position, amplitude, background plane
and curvature (its own width and exponent when bright and unclipped);
clipped cores excluded from the fit so the flux comes from the wings;
subtraction to below the noise; and, where the model exceeded 100σ, a
harmonic fill of the core by the Poisson integral on a round disc — the
one shape that prints no geometry — with noise at the measured σ. The
tool certifies itself: per-channel counts and the ring residual rms in
noise sigmas, flagging what a Moffat cannot describe. Lessons from the
synthetic-truth test, each a real defect: a plain MAD of the high-passed
frame overestimates the noise ten-fold under bright-star halos (the
discrete Laplacian's MAD does not); on power-law wings amplitude, width
scale and exponent are degenerate, so a clipped star keeps the field's
shape and gives up only its flux; a subtracted clipped core is a hole of
large negative values until it is filled, so cores are excluded from
every later fit and ring (two passes); and the duplicate-maximum claim
must cover the plateau only, never the core disc, or a neighbour inside
it is buried under the fill. Then the M16 crop taught four more, each visible in a
montage against the StarXTerminator sibling: a per-star exponent that
slides low on a bright star's non-Moffat wings subtracts a hundred
times too much tens of pixels out (dark lobes along the elongation
axis) — the exponent now stays at the field's median for every star;
close pairs lost both members to each other's core through the shape
gate — a fit now keeps out the pixels of neighbours not yet subtracted,
and a fit may not wander from its peak; noise on bright nebulosity was
fitted as faint stars because the box high-pass rides high there —
detection is by local contrast against the star's own ring; and a
coherent ring left just outside a filled disc passed a relative-rms
test on textured nebula — the disc now grows while the ring's coherent
mean offset or excess scatter against a control ring persists, bounded
by where the star's model drops under the noise. Result: synthetic
truth recovered with RMS error at the noise and worst pixel 5σ; on the
crop 10 254 stars removed with 9 flagged, no pixel over-subtracted, and
the annulus minima around the brightest stars within a sigma of
StarXTerminator's — and the deconvolution through it moat-free, the
delivered PSF by proxy the same 1.96/1.92/1.95″. Shipped as Tools ▸
Remove Stars (Analytic) — with the stars-only complement for Combine
Stars — and as a checkbox in the Deconvolve dialog, where the whole
chain becomes a stated operation.

## The display decode leaves the interface thread (2026-09-14)

Field report: closing a heavily worked-on image "took a long time", and
opening a large master in a normal workflow made the application look
stuck. Diagnosis (Activity Monitor at 12 GB, no swap, 64 GB machine): the
close itself frees little; what the user waits for is the synchronous
decode of the row that becomes current — a compressed 500 MB XISF is a
13-second inflate/unshuffle/promote/statistics pass, and it ran on the
GUI thread. The prefetch already had a pure off-thread decoder; the
display now uses the same one. A navigation (list row, blink, open, the
close fix-up) that misses the cache starts that decode and returns; the
previous image stays live, the status bar names the file at once, and an
indeterminate bar joins it after four seconds (the decoder has no
milestones to report, so a busy indicator is the honest one). Latest
request wins the display; every finished decode still lands in the
cache, so a fast blink through a cold batch warms it. Two callers keep
the synchronous decode on purpose: the `--split` startup layout, which
renders each cell as it goes, and every re-decode of the current image
(reload, reset orientation, debayer change), whose callers continue with
the new pixels in hand. `--shared-stf` waits for the first decode.
Scripts see none of this: `waitloaded` also waits for a pending display.

## DS9 interoperability: regions in, contrast/bias on the mouse (2026-11-19)

First feedback from a daily DS9 user (Andrea Persici) trying NebulaScope:
his regions had to come along, and his right hand expected DS9's
contrast/bias drag.

*Regions.* `.reg` files import onto the annotation layer's vector
primitives. A DS9 box first came in as four line segments — exact, but
four unrelated objects; on review (the user: "a new annotation type, for
sure") the layer gained a BOX type. It shares the ellipse's geometry
fields (centre, half-sizes, angle), so handles, rotation/flip maps,
sidecar fields and undo came with it; it has its own toolbar tool
(corner to corner) and sidecar type `"box"`. Polygons, which have no
such parametrization, remain exact outlines in line segments.
The one decision with content is the angle of a region given in sky
coordinates. DS9 measures it from west toward north — the +x axis of a
north-up, east-left display — and corrects for the image's rotation and
parity with a special case. The import instead lays the shape out ON THE
SKY (each axis end and each box corner is the exact spherical destination
point from the centre) and carries every vertex through the plate
solution: rotation and parity are then consequences, not cases, and a
ctest holds the mirrored-image answer. Skips are counted and named, never
silent. Establishing the pixel convention for this exposed a bug in the
SExtractor import of July: THETA_IMAGE was negated while positions were
(rightly) not flipped — every imported ellipse was mirrored about the
horizontal. Fixed separately.

*Contrast/bias.* DS9 maps a stretched value x to (x − bias)·contrast + ½.
The existing Brightness and Contrast adjustments compute
½ + (x + b/2 − ½)·tan((c+1)π/4): the same affine map, with
b = 1 − 2·bias and c = (4/π)·atan(contrast) − 1. So the "emulation" is an
exact reparametrization, asserted in a ctest, and needs no new state: the
gesture drives two sliders the user can see, and inherits mode
independence, undo, sidecar persistence and reset. The position is the
setting, absolutely, as in DS9 (bias off x, contrast 0–10 off y).
Gesture: DS9 uses the right button, which pans here; per the standing
rule (new behaviour = new option), Ctrl/Cmd + left-drag always does it,
and a Mouse preference, off by default, gives the right button to it for
DS9 hands.

*Aladin.* The lookup opened an all-sky view: the Aladin Lite page (rebuilt
after the 2026 CDS incident) reads numeric `ra`/`dec`/`fov` and ignores
`target`/`survey`. The link now sends both forms — each page reads its own.
SIMBAD at Strasbourg was down. A second menu entry for the CfA mirror
lasted a day; the user's specification replaced it: try the main server
once, on failure go to a mirror, and stay there for the session. The
lookup opens a browser page, so the app cannot see a failure after the
fact — it probes first (a GET of the service root; up means HTTP 200 that
is not the outage notice). One refinement came from the first live run:
the Harvard mirror was hanging that afternoon, and probing mirrors in
order made the user wait out its timeout. The main site is probed alone
(when it answers, nothing else is asked); when it does not, the mirrors
are asked TOGETHER and the first to answer wins — half a second that
day, for IDIA. The official mirror list lives on https://cds.unistra.fr/.

## Display drags render what is on screen (2026-11-19)

Field report on the new contrast/bias drag: correct, but slow on a big
master. Measured on the 61 MP M16 frame, each live frame cost a 60 ms
deep copy of the pixels and a 25 ms pixmap conversion on the interface
thread around an 85 ms render — about 180 ms, half of it blocking the
pointer. The user's proposal was the fix: until the mouse is released,
render only the visible part. While a display drag runs, the visible
rectangle is cut from the data at about twice screen resolution (4 MP
cap), rendered by the SAME renderer under the same state, and laid over
the stale frame as a patch — 9 ms at zoom-to-fit, less when zoomed in;
on release one final preview shows the end state at once and the single
full-frame render replaces the patch when it lands. Two details carry
the correctness. The preview POINT-SAMPLES: averaging the linear data
before the stretch would bias noisy shadows (f(mean) is not mean(f)),
whereas a sample is unbiased through any transfer curve — mean levels of
patch and full frame agree to half a grey level; the oversampling by two
is there so the view averages the patch as it averages the frame. And
frames carry a state serial: a preview is never shown over a full frame
of the same or a newer state. The mode is a flag, not a counter, so a
lost mouse release cannot wedge it. Histogram-handle and adjustment-
slider drags keep their v0.96 behaviour (render deferred to release);
the same preview could make them live, as an option.

## Orient to Sky: parity is in the plate solution (2026-11-19)

Field report: a large LIGHTS survey frame came out mirrored left-right
after North Up. A rotation preserves parity, so North Up can only ever
fix half of the orientation. The other half is discoverable: on the sky
east lies counter-clockwise from north, and in the app's screen axes
(pixel y DOWN) that holds iff det(CD) > 0. The root cause is a row-order
convention, not the survey: the app draws row 1 at the top, as PixInsight
and capture software do (top-down is also what the amateur Bayer
conventions assume), while the FITS standard and DS9 draw it at the
bottom. A standard professional solution (det < 0) is therefore shown
upside down, hence mirrored. Orient to Sky (Image menu, and a button in
the rotation dialog — a NEW control; North Up is unchanged) flips first
when the frame is mirrored, picking the flip that leaves the smaller
rotation (H turns the needed rotation r into -r, V into 180 - r), then
rotates; for a standard FITS the whole operation is one lossless
vertical flip.

The load-time form followed the same day, in the user's words: by
default read the data as it appears in the file, and give the option to
open plate-solved FITS north up with the correct flip. It is the
contrast/bias pattern again — a preference, off by default, with a
per-run command-line override (`--orient stored|sky|sky-exact`, next to
`--mouse default|ds9`; overrides live outside the saved fields, so a
later Preferences save cannot persist them). Two decisions inside it.
(1) The plan is SEEDED into the image's orientation history — the record
a manual flip leaves — rather than applied in the reader: the decode
cache stays the file as stored, and annotation mapping, sidecars, DS9
pixel regions and Reset Orientation need no new case. Once per list row,
so a Reset Orientation sticks. (2) "North up" is offered in two
strengths, because an inspector should not resample data on its own: the
first uses a flip and quarter turns only (exact pixels, north within 45
degrees of up — for a standard unrotated frame, exactly DS9's view); the
second also rotates out the remainder. The plan is a pure function of
the solution (Wcs::skyOrientPlan), tested over all rotations and both
parities; quarter-turn direction is chosen by trial, not by a sign
convention. FITS only: XISF frames come from PixInsight in sky parity.

And the menu action itself reaches the whole list (user, testing: with
default preferences, Orient to Sky should apply "like a preference, to
all the images"). The shown image is oriented at once, undoably; every
other row is marked and oriented by its OWN solution when next shown —
through the same seeding point, now computing the plan on the solution
as it will stand after the row's existing history, and carrying
annotations already in memory through the added operations. No header
is read ahead of time, so a long list costs nothing until a row is
visited. Reset Orientation, which already acted on every image, is its
exact inverse.


## CFITSIO is entered by one thread at a time (2026-11-20)

Field evidence: the Windows CI job had failed since the asynchronous
display decode (06fecc3), always in `sidecar_conformance`, always on the
FITS fixture, about three cases in five: the application aborted
(0xC0000409) right after `open`. Not reproducible on macOS in 250 runs.
Cause: opening a FITS file queues the multi-HDU probe for the next
event-loop tick on the interface thread, and since 06fecc3 the decode of
that same file starts at the same moment on a worker. CFITSIO is
thread-safe only when built reentrant; the vcpkg build is not. Its table
of open files is global, and a file opened twice shares one internal
structure, so the two threads corrupted each other. Homebrew and Debian
build it reentrant, which is why only Windows showed it. v0.97 had the
same exposure in a narrower form (the neighbour prefetch on a worker
against a decode or a save on the interface thread, different files).

Two decisions. (1) Correctness does not depend on how CFITSIO was built:
every entry into CFITSIO/CCfits (reader, writer, HDU probe) holds one
process-wide recursive mutex, `io::fitsMutex()`. FITS I/O was never
parallel in this application, so nothing is lost. (2) The interface
thread must not wait on that lock for the length of a decode, which is
the stall the asynchronous decode removed. The HDU probe therefore stands
aside while a display or prefetch decode is in flight and is rescheduled
by the decode's completion; `waitloaded` waits for the probe queue too, so
scripts still see the HDU rows. A unit test runs the collision itself
(200 loads on a thread against 200 probes of the same file), and the
conformance driver now reports the application's stderr on a failed run.

## A scripted run has its own settings (2026-11-19)

Field report: File ▸ Open Recent listed test fixtures in place of the
user's own files. Every `--run` (the smoke test, the conformance check,
ad-hoc verification scripts) wrote the real settings directory: the
window fills in `shortcuts.ini` at start-up, each opened file goes into
`recent.ini`, and some commands save a preference (`debayer <pattern>
<method>`, the histogram common-axis toggle).

Decision: when `--run` is on the command line, `main()` points QSettings
(IniFormat, UserScope, which all three settings files use) at a private
QTemporaryDir before the first settings object exists; the directory is
removed on exit. Done in `main()` rather than by testing a "script is
driving" flag at each write: that flag is set after the window has been
built and the command-line files opened, so the first writes would
already be through. Consequence, accepted and documented: a script starts
from the built-in default preferences and shortcuts, not the user's. That
is also what makes a script reproducible from one machine to the next.
What a script needs is set inside it, or with the per-run options
(`--orient`, `--mouse`, `--lang`). A CTest (`settings_isolation`, Unix)
runs a script with HOME pointing at an empty directory and fails if any
`.ini` appears there.

## Licence: GPL-3.0-or-later (2026-12-23)

NebulaScope is under the GNU General Public License, version 3 or later
(`LICENSE` at the root, statement in the README, `license` field in
`CITATION.cff`). The choice follows from a dependency: libXISF is
GPL-3.0-or-later, so any binary that reads or writes XISF has to be
distributed under GPL 3 terms whatever licence the rest of the source
carries. A permissive licence on NebulaScope's own files would have
described the source but not the program people download. The other
dependencies are compatible: Qt 6 under LGPL-3.0, CFITSIO and CCfits under
permissive terms, pocketfft under BSD-3-Clause. "Or later" keeps the code
usable with a future GPL version, and lets code under "GPL 2 or later"
(the author's earlier viewer, imview) be reused here. The licence text
travels with each package: in `Contents/Resources` of the macOS bundle,
beside the executable in the Windows and Linux archives, and under
`share/doc/nebulascope` in the `.deb`. Source files carry no per-file
header; the root `LICENSE` covers them.

## XISF from PixInsight 1.9.6: libXISF pinned, two solution namespaces (2026-12-31)

PixInsight 1.9.6 (October 2026) writes files under two revisions of the
XISF specification made the same autumn, and NebulaScope could not open
them. Two things changed for a reader.

Compressed data blocks are now written as independent subblocks of 4 MiB
(the `subblocks` attribute, which existed before but was only used above
4 GiB), and Revision 2 lets a subblock that does not shrink be stored
uncompressed, with equal compressed and uncompressed lengths. About half
the subblocks of a real Float32 master are stored that way. libXISF reads
them from 0.2.18 on; 0.2.13 failed with "ZSTD decompression failed" on
Zstandard blocks and returned wrong pixels without an error on zlib ones.
The CI workflows therefore clone the tag `v0.2.18` instead of the head of
the repository, which also makes the three packages reproducible; CMake
warns about an older library (version read from `libxisf.pc`, the header
has none). The fix is the library's, not ours: decoding stays in libXISF.
The test fixtures `sub_zstd_sh.xisf` and `sub_zlib_sh.xisf` are synthetic
(`tests/testdata/make_subblock_fixtures.py`) because a real file with
subblocks is larger than 4 MiB.

The plate solution moved from `PCL:AstrometricSolution:*` to the standard
`AstrometricSolution:*` namespace (Revision 1), and the one solved 1.9.6
file examined carries no WCS keywords. `Wcs::fromHeader` reads the standard
namespace first, then the older one. The specification makes the standard
namespace self-sufficient, so when it holds a solution we cannot use (a
projection other than gnomonic) the older namespace is not used in its
place. Only the first layer is read (reference point and 2x2 matrix), as
before. On a 9528 x 6352 frame at 0.76 arcsec per pixel, that linear
layer reproduces the file's own control points to 0.2 pixel rms within
300 pixels of the centre and 1.7 pixel rms over the whole frame; the
difference is the distortion model, which is not evaluated.

A side effect on writing: libXISF 0.2.18 stores a block that does not
shrink uncompressed, as Revision 2 asks. Readers older than that revision
cannot read such a block. It only arises for data that compression cannot
reduce at all.

## PixInsight image coordinates are corner-based: half a pixel, not one (2026-12-31)

A PixInsight solution was read with a reference pixel half a pixel off.
`Wcs::fromPclProperties` set CRPIX to `ReferenceImageCoordinates` + 1, on
the belief that PixInsight's image coordinates were ours (0-based, top-left)
and only FITS's 1-based count had to be added. They are not ours. The
XISF specification gives pixel (i, j) the area [i, i+1) x [j, j+1), centre
at (i + 0.5, j + 0.5); `Wcs` works with the centre of pixel (i, j) at
(i, j), which is what the hover readout, the PSF centroids and the FITS
path (centre of the first pixel at CRPIX 1) use. The right offset is 0.5,
and PixInsight's own code says so: when it wrote WCS keywords it converted
with x_image = x_FITS - 0.5 (PCL 2.16.0, `AstrometricMetadata::
ComputeWCSKeywords`).

Measured before changing anything, on a 9528 x 6352 frame solved by
PixInsight 1.9.6 (ImageSolver 6.7.1, 0.764 arcsec per pixel). The file
stores 2304 control points, the star positions the solver used. Gaussian
centroids of the same stars in the pixel data, sample (i, j) taken at
(i, j), differ from the stored image coordinates by 0.500 px in x and
0.499 px in y over 2184 unsaturated stars, with a scatter of 0.005 px and
no dependence on the position in the frame. Through the solution as
NebulaScope read it, catalogue positions fell (+0.47, +0.45) px from the
centroids for the 17 control-point stars within 300 px of the reference
point, and (+0.48, +0.44) px for 18 Gaia DR3 sources fetched
independently (standard errors 0.03 to 0.04 px; the linear layer alone
scatters by 0.12 to 0.18 px there). With the half-pixel offset the first
figure becomes (-0.03, -0.05) px. In the application, Identify Star in
Gaia DR3 on eleven of those stars reported a median separation of 0.54
arcsec before and 0.22 after; 0.54 arcsec is half a pixel on each axis.
(The 0.22 still held a rounding of the reference point, found next and
removed on 2027-01-01: second entry below.)

What was wrong before, for PixInsight solutions only: the RA/Dec of the
hover readout and of the context menu, the separation reported by
Identify Star in Gaia DR3, Match from WCS between a PixInsight frame and
a FITS one, and the CRPIX written when a crop of such a frame was saved
(crops saved by earlier versions carry the half-pixel shift). The test
`wcs_pixinsight_coordinates_are_corner_based` holds the 17 stars; the two
older tests that compared the parsers had the same wrong belief written
into them (CRPIX 400.5 against 399.5) and now compare 400.5 with 400.0.

Reading PixInsight solutions correctly exposed a second half pixel, in the
annotation layer, which had cancelled the first for PixInsight files: the
next entry.

## Annotations hold pixel coordinates; the scene is half a pixel away (2026-12-31)

Two coordinate systems meet at the annotation layer, and it treated them
as one. PIXEL coordinates put the centre of pixel (i, j) at (i, j): the
plate solution, the hover readout, the PSF centroids, DS9 pixel regions
after their 1-based shift, and the annotation transforms (a flip maps x to
(w-1) - x) all use them. Qt's SCENE coordinates give pixel (i, j) the
square [i, i+1) x [j, j+1), centre at (i + 0.5, j + 0.5). Annotations
were filled with pixel coordinates by every computed source (Gaia
circles, PSF markers, DS9 and catalogue imports, the RA/Dec grid) and with
scene coordinates by the mouse, and drawn at those numbers in the scene.
So everything computed was drawn half a pixel up and to the left of the
pixel it named, for FITS and XISF alike, and a hand-drawn shape moved by
one pixel against the image under a flip.

Decision: an annotation holds pixel coordinates, in memory and in the
sidecar file, and the conversion happens in two places only.
`AnnotationLayer` adds the half pixel when it draws (shapes, labels,
handles, the curves of the sky grid) and takes it off when a dragged
handle is read back; `ImageView` takes it off the mouse position before
it reports an ellipse, a box, a line or a text point. Sizes are never
shifted. `core/PixelCoords.h` defines both systems and the two
conversions, and nothing else adds or subtracts 0.5 for this purpose.
Pixel coordinates were kept as the annotation's own because every computed
source and the transforms already used them and only the mouse did not;
the other choice would have moved the half pixel into the plate solution,
the PSF fit and the DS9 reader.

Left in scene coordinates on purpose: what selects whole pixels or
combines with the view transforms. The sky patch and the crop are
rectangles of pixels; the pixel under the pointer is floor(scene); the
Match picks go into view-to-view transforms, which map scene points; the
pixel grid drawn without a plate solution marks pixel boundaries.

Checked on screen, not only in the model: a 21 x 15 image with two bright
pixels and a DS9 circle on each, rendered at 56.7 screen pixels per image
pixel. The circle centres were (-0.50, -0.50) px from the centres of
their pixels before, and (0.00, 0.00) after. `tests/test_annotations.cpp`
(the `annotations` test, widgets on the offscreen platform) holds the
drawn position of each shape, the handles and their read-back, a sky
position drawn on the pixel it names with the meridian through it, and
the coordinates each drawing tool reports for a real mouse press; every
case fails with the half pixel removed.

Consequences. New shapes drawn by hand appear exactly where they were
drawn, as before. Shapes drawn by hand with earlier versions and saved in
a sidecar now appear half a pixel down and to the right of where they
were; computed shapes saved earlier now appear where they belong. The
sidecar format does not change and its version stays 1: the file never
said which of the two it held, and now it holds pixel coordinates. Any
other reader of these files (the imview successor reads and writes them)
has to draw them the same way.

Known and not changed here: Match from WCS fits a transform between two
images in pixel coordinates and uses it between scene points. The two
agree for frames in the same orientation and differ by up to one pixel
for frames turned by half a turn (read from the code, not measured).

## XISF floating-point properties come from the file, not from libXISF's strings (2027-01-01)

The XISF reader keeps each property as a string. It asked libXISF first
(`Variant::toString()`) and scanned the XML header itself only for what
libXISF had not returned. Since libXISF 0.2.18 returns vector and matrix
properties, its strings won for the astrometric solution, and they lose
digits: an F64Vector is printed with six significant digits, a Float32 or
Float64 scalar with six decimals (`std::to_string`). Matrices keep all
their digits. PixInsight stores the reference point of a solution as two
F64Vectors, so (55.248510357232, -35.280151534591) degrees was read as
(55.2485, -35.2802) and (4764.0176094776, 3176.0150481664) px as
(4764.02, 3176.02).

Measured on the frame of the two entries above: every Gaia annotation
sat a constant (+0.217, -0.073) px from where the solution in the file
puts it (standard deviation 0.013 and 0.004 px); the rounding predicts
(+0.221, -0.071) px, 0.18 arcsec. Six significant digits leave up to
0.18 arcsec in declination and in right ascension below 100 degrees, and
up to 1.8 arcsec in right ascension from 100 degrees on; two decimals on
a four-digit pixel coordinate leave up to 0.005 px.

Decision: for floating-point properties the header scan wins. A Float32
or Float64 scalar keeps the text of its `value` attribute, which is what
PixInsight wrote. An F64Vector or F64Matrix is decoded from its bytes and
printed with the fewest digits that give back the same double (the scan
used 13 significant digits before). Everything else stays libXISF's:
strings, integers, time points, and any compressed block, which only
libXISF decodes. The scan used to read the bytes of a compressed block as
if they were the values (harmless while libXISF's string won, garbage in
the property list when libXISF returned nothing); it now leaves them.

Seen in the Info panel: a vector reads `55.248510357232,
-35.280151534591` where it read `{55.2485,-35.2802}`, a small matrix
`[2×2] a, b, c, d` where it read `{{a,b},{c,d}}`, and a scalar `2000`
where it read `2000.000000`. `Wcs` parses both spellings.

Checked on the same frame: the annotations moved by (-0.221, +0.071) px,
and their mean distance from the star centroids went from (+0.21, -0.13)
px over 8 stars to (-0.03, -0.05) px over 16, which is what the linear
layer gives there (entry above). Identify Star in Gaia DR3 reported a
median separation of 0.24 arcsec before and 0.15 after on the 8 stars
common to both runs. The test
`xisf_astrometric_solution_keeps_full_precision` reads a small file laid
out as PixInsight writes one (`tests/testdata/pi_astrometry.xisf`, made by
`make_astrometry_fixture.py`) and asks for the exact doubles; against the
previous reader it fails with the reference pixel 0.22 px off.

Not checked: a build against libXISF 0.2.13. The reader's earlier comments
say it returned no vector properties, in which case the scan's 13 digits
were used; CMake warns about such a build since 2026-12-31.
