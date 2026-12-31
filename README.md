# NebulaScope

A cross-platform **Qt6** desktop tool for **inspecting and annotating
astronomical images**, focused on the thing most tools do poorly: **precise,
draggable RGB-histogram control** — including a Generalised Hyperbolic Stretch
(GHS) for pulling faint galaxy signal out of a high-dynamic-range background
without blowing out cores and stars.

Reads **FITS** (incl. multi-HDU and tile-compressed), PixInsight **XISF**
(including PCL astrometric solutions), and ordinary **JPEG / PNG / TIFF /
WebP**. Everything downstream of loading consumes one `astro::ImageData` model
and never needs to know the source format.

> **Where it fits:** between viewers like SAOImage DS9 (regions, WCS readout,
> but dated stretch ergonomics) and processing suites like PixInsight/Siril
> (powerful stretches, but not fast annotation-centric inspectors). NebulaScope
> combines modern histogram manipulation, blink comparison with per-image
> stretch memory, and an editable, undoable vector annotation layer that can be
> fed from SExtractor catalogs — e.g. for building machine-learning training
> sets.

![M81: GHS stretch with the histogram panel — draggable SP/LP/HP handles, strength D and focus b](docs/screenshots/readme-ghs.png)

![Split view: M81 (annotated) beside the Western Veil, linked navigation](docs/screenshots/split-views.png)

## Features

- **Formats** — FITS (CFITSIO/CCfits, multi-HDU + compressed) and XISF
  (libXISF), read **and** write; JPEG/PNG/TIFF/WebP read (via Qt) + 16-bit
  TIFF write. Integer images are promoted to Float32 on load so the whole pipeline is
  single-type (FITS scaling via BSCALE/BZERO; XISF/picture integers normalized
  to [0,1]); NaN/Inf blanks are handled throughout.
- **Stretch functions** — Linear (windowing, with MTF midtone), Log, Asinh, and
  **GHS** (exponential-response strength D, focus b, draggable symmetry point
  SP, shadow/highlight protection LP/HP). Linear sets the black/white window;
  the nonlinear modes zoom the plot into it so their controls span the full
  widget. Editable numeric fields for every parameter (per-channel 3×3
  Black/Mid/White grid for RGB images). New images open with a plain min→max
  linear ramp; Auto STF / Auto Linked provide the boosted stretch on demand.
- **RGB histogram** — per-channel or linked Black/Mid/White handles, log/linear
  frequency axis toggle, live transfer curve and colorbar legend; one shared
  model keeps the curve and the image in lock-step.
- **False colour** — Gray, Heat, Viridis, Magma, Inferno, Cividis base maps
  with composable **Invert** and threshold **Split** modifiers, plus a
  colorbar legend spanning the display window.
- **Inspection** — drag-rectangle zoom, wheel zoom (Shift = fine), right-drag
  pan, hover pixel readout; **split views up to 5×5** with linked pan/zoom —
  automatic for same-size images, user-calibrated between differing ones
  (links survive rotation); right-click menu with copyable RA/Dec + pixel
  values, **Aladin / SIMBAD lookups** (SIMBAD falls back to its official
  mirrors when the main site is down), **Gaia DR3** star identification and
  field overlay, and *Point Stellarium Here*; an Info panel with data
  range, statistics, FITS structure and a searchable header. Large files
  decode in the background, with a decoded-image cache and neighbour
  prefetch so blinking is instant.
- **For SAOImage DS9 users** — DS9 **region files** (`.reg`) import as
  annotations, laid out on the sky through the plate solution; DS9's
  **contrast/bias** mouse control (a modifier + right-drag, or the plain
  right-drag as a preference); the DS9 colour palettes; and **Orient to
  Sky**, which shows a plate-solved frame north up and east left, as DS9
  does, on demand or for every FITS opened (a preference, off by default).
- **Astrometry** — WCS from FITS keywords (TAN) *and* PixInsight's
  `PCL:AstrometricSolution` XISF properties; live RA/Dec hover readout,
  copyable coordinates, RA/Dec coordinate grid overlay with labelled lines,
  telescope-pointing fallback for unsolved frames. The solution follows
  every rotation, flip and crop, and its parity tells whether a frame is
  shown mirrored.
- **Annotations** — a vector overlay (never rasterized into the data):
  ellipses, boxes, line segments, and text with per-annotation colour and
  size. Draw
  with toolbar tools, move/resize with grab-handles, double-click to edit,
  copy/paste, full undo/redo. Persisted as JSON sidecars
  (`<image>_annotation.json`, auto-loaded, orientation-aware), and importable
  from **SExtractor** ASCII catalogs (scaled A/B/THETA ellipses, FLAGS
  filtering, CLASS_STAR colouring) and from **DS9 region files** — handy for
  building NN training sets.
- **Adjustments** — post-stretch display tuning in the histogram panel:
  tone (brightness/contrast/gamma, shadows/highlights, black/white point)
  and colour (temperature/tint, hue, saturation, vibrance), reflected live
  in the transfer curve and colorbar, persisted per image in the JSON
  sidecar.
- **PSF tools** — *Measure PSF* (elliptical Moffat fits over the field:
  FWHM in px and arcsec, eccentricity, a field map), *Deconvolve to Target
  PSF* (calibrated, in linear space, with a declared output PSF that is
  re-measured and written to the header; works on a starless image with
  the kernel taken from its starry sibling), and *Remove Stars (Analytic)*.
- **Star recomposition** — Tools ▸ Combine Stars screen-blends a starless
  image with its stars-only counterpart (amount slider, auto-guessed
  pairing) for the starless-processing workflow.
- **Channel combination** — up to 7 mono inputs (LRGB + SHO) merged through a
  linear-combination dialog with palette presets (SHO/Hubble, HOO, LRGB…),
  per-channel normalization (including **“As displayed”**: merge each channel
  through its current view stretch), and a live weight-responsive preview;
  results land in the first empty view.
- **Colour transport** — transfer a reference image’s palette onto the
  displayed image via **sliced optimal transport** (iterative distribution
  transfer) in display space, estimated from each view’s visible pixels only;
  no alignment required, result is a new display-ready entry.
- **Sessions** — multi-image list (append / remove / drag-reorder / export +
  import); **Space/Shift+Space** blink between images (looping), with per-image
  stretch memory and zoom held across same-size frames; copy/paste stretches
  between images (normalized or absolute).
- **Export** — *Save Data As* (FITS/XISF/16-bit TIFF, XISF with optional
  Zstd/Zlib block compression), *Save Stretched As*
  (bake the display transfer into Float32 FITS/XISF/TIFF), and *Export View
  As* / *Export Zoomed Region As* (PNG/JPEG/TIFF/WebP, with JPEG quality and
  8/16-bit PNG/TIFF depth options).
- **Layout** — panels float translucently over the image by default (docked
  layout one keypress away), image-only mode (Tab), fullscreen,
  user-configurable shortcuts (`shortcuts.ini`), Preferences dialog (defaults,
  histories, shortcuts), recent images/annotations menus, undo/redo for
  annotations and image transforms. English, French and Italian interface.
- **Scripting** — `--run <script>` drives the real application headless
  (about fifty commands, with assertions) for tests, batch work and
  reproducible screenshots; a scripted run never touches your settings.

## Download

Prebuilt binaries for every tagged version are on the
[**Releases page**](https://github.com/hugues-talbot/nebulascope/releases):

- **macOS (Apple Silicon)** — `NebulaScope-macos-arm64.zip`: self-contained
  `.app`. Unsigned, so on first launch right-click ▸ Open (or
  `xattr -cr NebulaScope.app`).
- **Windows (x64)** — `NebulaScope-windows-x64.zip`: unzip anywhere, run
  `nebulascope.exe` (Qt and all DLLs included).
- **Linux (x64)** — `NebulaScope-linux-x64.zip`: run `./run.sh`; needs system
  Qt6 / cfitsio / ccfits (one `apt install`, see the script's comment).
- **Ubuntu/Debian** — `nebulascope_<version>_amd64.deb`:
  `sudo apt install ./nebulascope_*.deb` (dependencies auto-resolved).

Every push to `main` also builds all three platforms (GitHub Actions); the
per-commit artifacts are on the Actions tab.

## Repository layout

```
CMakeLists.txt          # project + dependency discovery
src/
  CMakeLists.txt        # build targets (+ macOS .app bundle)
  core/                 # ImageData, ImageStats, Stretch (+ GHS), Colormap, Wcs,
                        # Debayer, PsfMeasure, Deconvolve, StarRemove,
                        # Ds9Regions, SexCatalog, GaiaQuery, SimbadQuery, ImageCache, …
  io/                   # ImageReader/Writer + FITS, XISF, Qt-image, TIFF backends
  render/               # StretchModel (shared state) + DisplayRenderer
  ui/                   # ImageView, Histogram*, AnnotationLayer, dialogs,
                        # MainWindow, ScriptRunner (--run)
  i18n/                 # French and Italian translations (nebulascope_<lang>.ts)
  app/                  # main.cpp (entry + theme), app.qrc, AppInfo.h
tests/                  # CTest units (core, io, wcs, catalog, combine,
                        # colormap, debayer, psf, deconv, starremove, gaia,
                        # ds9reg) + script-mode smoke test (smoke.nsc),
                        # settings isolation, sidecar conformance
                        # + committed fixtures (testdata/)
tools/                  # render_sidecar.py (reference renderer), psf_study/
icon/                   # iconset PNGs + make_icns.sh (-> NebulaScope.icns)
docs/
  MANUAL.md, fr/        # user manual, English and French
  ARCHITECTURE.md       # data flow, the shared-model design, IO details
  DECISIONS.md          # why things work the way they do
  BUILDING-*.md         # per-platform build instructions
```

## Quick build

Requires Qt6, CFITSIO + CCfits, and libXISF.

```sh
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build
```

## Tests

Two layers, both run by CI on every push (all three platforms):

```sh
ctest --test-dir build --output-on-failure     # runs everything: unit tests + smoke
./build/src/nebulascope --run tests/smoke.nsc  # end-to-end smoke test on its own
```

Unit tests cover the stretch/LUT invariants (monotonicity, the
narrow-window anti-posterization rule), adjustments, lossless geometry
round-trips, statistics, format round-trips (including XISF
float-normalization and per-codec block compression for PixInsight
interop — plus fixtures written by PixInsight itself, in Float32
plain/Zstd/Zlib and UInt16, asserted to decode identically), the
WCS/astrometry math (TAN round-trips, keyword fallbacks,
transform rebasing, the parity and sky-orientation plan), SExtractor
catalog parsing, DS9 region parsing, channel combination, colour
transport, the colormap/modifier algebra, debayering, PSF measurement,
deconvolution, star removal and the Gaia query. The script mode
(`--run`, see the manual §13) drives the real application — open, stretch,
rotate, export, save/reload — with assertions, against the committed
synthetic FITS in `tests/testdata/`; it runs headless in CI as the `smoke`
CTest (`QT_QPA_PLATFORM=offscreen`). Two further script-mode tests check
that a scripted run leaves the user's settings alone, and that the
sidecar's display block reproduces the application's rendering in an
independent NumPy reference renderer.

**Linux / Windows** — the binary is `build/src/nebulascope`:

```sh
./build/src/nebulascope                 # empty session
./build/src/nebulascope *.fits          # open a whole set at once
./build/src/nebulascope --list set.txt  # reload a saved image list
./build/src/nebulascope --help          # all options
```

**macOS** — generate the dock icon once, then build a proper `.app` bundle:

```sh
./icon/make_icns.sh                     # creates icon/NebulaScope.icns (needs iconutil)
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build
open build/src/NebulaScope.app          # dock icon + native app menu (About …)
```

The `.app` carries an Info.plist and the galaxy icon; the About entry appears
under the application menu. Command-line use still works via the inner binary
(`build/src/NebulaScope.app/Contents/MacOS/NebulaScope`). The icon step is
optional — the app builds without it, just without a custom dock icon.

Files passed on the command line are registered instantly; each is decoded only
when you view it. Walk the loaded set with **Space** (next) / **Shift+Space**
(previous), or click entries in the Open Images list.

macOS specifics (Homebrew, building libXISF, common link errors) are in
**[docs/BUILDING-macos.md](docs/BUILDING-macos.md)**; see also
**[docs/BUILDING-linux.md](docs/BUILDING-linux.md)** and
**[docs/BUILDING-windows.md](docs/BUILDING-windows.md)**.

## Documentation

- **[docs/MANUAL.md](docs/MANUAL.md)** — the complete user manual: every
  feature, shortcut, dialog, and file format. Also in French:
  **[docs/fr/MANUAL.md](docs/fr/MANUAL.md)**.
- **[docs/RELEASES.md](docs/RELEASES.md)** — release notes, version by
  version.
- **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** — developer map: layers,
  data flow, and the geometry/windowing invariants to preserve when extending.
- **[docs/DECISIONS.md](docs/DECISIONS.md)** — design-decision log: why the
  pipeline, geometry model, and format interop work the way they do.

## Citing

If NebulaScope is useful in your research, please cite it — citation metadata
is in [CITATION.cff](CITATION.cff) (GitHub renders a “Cite this repository”
button from it).

## License

Copyright © 2026 Hugues Talbot.

NebulaScope is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version. It is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE. The full text is in [LICENSE](LICENSE)
(SPDX: `GPL-3.0-or-later`).

The libraries NebulaScope is built on carry their own licenses, all
compatible with the above:

| Component | License |
|---|---|
| Qt 6 (Core, Gui, Widgets, Concurrent, Network) | LGPL-3.0 |
| libXISF | GPL-3.0-or-later |
| CFITSIO, CCfits | permissive (NASA/GSFC HEASARC) |
| zlib, lz4, zstd, pugixml (used by libXISF) | Zlib, BSD-2-Clause, BSD-3-Clause, MIT |
| pocketfft (in `src/third_party`) | BSD-3-Clause |
