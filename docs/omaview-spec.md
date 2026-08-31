# OmaView — Engineering Specification

**A Quickshell-hosted, C++-accelerated image viewer for Omarchy.**

| | |
|---|---|
| Status | Draft 1 — architecture validated by spike |
| Author | glomar (@p134c0d3) |
| Date | 2026-08-30 |
| Target | Omarchy 4.0.1+ / Quickshell 0.3.1 / Qt 6.11.2 |
| Reference impl | qView 6.x (`jurplel/qView`) |

---

## 0. Summary

OmaView is a native image viewer that runs **inside a Quickshell process** and offloads all
image decoding to a **custom C++ QML module**. It borrows qView's preloading model, replaces
qView's full-resolution decode with a two-tier scaled/full decode, and adds the one thing
qView structurally cannot do: **live participation in Omarchy's theme system**.

### Why this is worth building

Not "qView but themed." Three concrete differentiators, each validated below:

1. **Live re-theming.** `omarchy theme set` recolours an already-open viewer, mid-session,
   with no restart. (§2.3)
2. **Zero-startup opens.** A resident daemon + IPC makes the second and every subsequent
   open cost ~0 ms of process startup, against qView's 111–116 ms. (§2.4, §3.2)
3. **Scaled decode.** qView never calls `setScaledSize()`. On large images a scaled decode
   is measurably faster. (§3.3)

### What was actually proven before writing this

Every claim in §2 and §3 comes from code run on this machine on 2026-08-30. Reproduction
commands are in Appendix A. Nothing here is inferred from documentation alone.

---

## 1. Context

### 1.1 Current state

- Omarchy's default image handler is **imv** (`default/applications/mimeapps.list:4-9`).
- This machine's actual default is **qView** (`xdg-mime query default image/png` →
  `com.interversehq.qView.desktop`), i.e. the stock choice was already rejected in practice.
- Both `imv` and `qview` are installed.

### 1.2 Non-goals

Explicitly out of scope for v1, to keep the surface honest:

- Editing, cropping, rotation-on-disk, or any mutation of image files.
- Thumbnail browser / grid view.
- Video or animation beyond what `QMovie`-free `AnimatedImage` gives for GIF/WebP.
- Replacing `imv` as the Omarchy default (that is an upstream decision, not ours — see §7.3).
- Being merged into `basecamp/omarchy`. This ships standalone. (§7.3)

---

## 2. Architecture

### 2.1 The constraint that shapes everything

**Quickshell cannot be linked against.** The Arch package is 123 files: two binaries
(`/usr/bin/qs`, `/usr/bin/quickshell`), QML plugins under `/usr/lib/qt6/qml/Quickshell/`,
and share data. It ships **no headers, no CMake config, no shared library, no pkgconfig**.

```
$ pacman -Ql quickshell | grep -E "\.h$|\.hpp$|cmake|\.so$|pkgconfig"
(no output)
```

So "a native C++/Quickshell application" cannot mean linking Quickshell into our binary.

### 2.2 The architecture that does work — VALIDATED

Quickshell runs a stock `QQmlEngine`, and that engine will load **out-of-tree C++ QML
modules** off `QML_IMPORT_PATH`. A `QQmlEngineExtensionPlugin` gets `initializeEngine()`
called with Quickshell's own engine, which is enough to install a `QQuickImageProvider`.

```
  ┌──────────────────────── quickshell process ────────────────────────┐
  │                                                                    │
  │  QML layer (Quickshell)          C++ layer (libomaview.so)         │
  │  ─────────────────────           ─────────────────────────         │
  │  FloatingWindow  ─────────────►  OmaView singleton  (Q_INVOKABLE)  │
  │  Image { source:                 ImageProvider  (QQuickImageProvider)│
  │    "image://omaview/…" } ─────►    └─ QImageReader, scaled decode   │
  │  FileView (colors.toml)          DecodeCache  (LRU, byte-budgeted)  │
  │  IpcHandler (open/next/prev)     Preloader    (QThreadPool)         │
  └────────────────────────────────────────────────────────────────────┘
```

**Proof it works.** A probe module was built and loaded:

```
INFO: [probe] C++ image provider registered into the host QML engine
qml:  QML->C++ singleton says: cpp-module-loaded
INFO: [probe] decoded …/02-beskar-charge.jpg QSize(2560, 1440) -> QSize(1200, 675) in 64 ms
qml:  PROBE_OK provider returned 1200x800
```

That single run demonstrates all four things we need: the module loads into Quickshell,
`initializeEngine` fires, QML→C++ calls work, and a C++ image provider with scaled decode
serves an `Image` element.

**Division of labour.** QML owns the window, layout, input, toolbar, animation, and theme
binding. C++ owns everything touching pixels: decode, cache, preload scheduling, EXIF
orientation, colour management. The boundary is the image provider URL plus a handful of
`Q_INVOKABLE`s.

### 2.3 Theming — VALIDATED

Omarchy writes the live theme to `~/.local/state/omarchy/current/theme/`:

| File | Role |
|---|---|
| `colors.toml` | Foundational palette — `background`, `foreground`, `accent`, `muted`, … |
| `shell.toml` | Per-surface roles (mode `0600`) |

Omarchy's own shell reads these through `shell/Commons/Color.qml`, a `pragma Singleton`.
OmaView uses the same source of truth via `FileView { watchChanges: true }`. The spike
loaded the live Mandalorian palette:

```
OmaView spike: theme -> #15191d #c6d0d8 #d98e2b
```

Because `FileView` watches the file, a theme change repaints an open window with no restart.
**This is the feature qView cannot have**, and it is the strongest reason for the project.

> **Decision:** parse `colors.toml` ourselves rather than importing Omarchy's `Color.qml`.
> Importing it would couple OmaView to `/usr/share/omarchy` internals that carry no
> stability guarantee. Re-implement the ~40 lines; treat `Color.qml` as the reference.

### 2.4 Process model — VALIDATED

Quickshell supports `--daemonize` and `--no-duplicate`, and ships an `IpcHandler` QML type
(`Quickshell.Io`). A resident daemon plus a thin client gives near-zero-cost opens.

Measured, with a live daemon already running:

```
IPC call 1: opened:…/01-mythosaur.jpg      round-trip: 34 ms
IPC call 2: opened:…/02-beskar-charge.jpg  round-trip: 32 ms
```

Both images appeared in the resident window. **Caveat:** that 32–34 ms is almost entirely
the `quickshell ipc call` client's *own* Qt startup. A minimal C++ client writing the socket
directly should land in the low single-digit ms. Budget in §3.2 assumes we write that client.

---

## 3. Performance evidence

Hardware: Intel i5-1135G7, 8 threads, 30 GB RAM, Qt 6.11.2, Quickshell 0.3.1.

### 3.1 Cold start, launch → window mapped

| Viewer | Run 1 | Run 2 | Run 3 |
|---|---|---|---|
| qView | 116 ms | 115 ms | 111 ms |
| Quickshell spike | 136 ms | — | — |

Quickshell costs **~20–25 ms** over qView. Smaller than feared, because qView is itself a
Qt6 application — both pay Qt startup, and the QML engine is the only true addition.

### 3.2 Latency budget

| Path | Target | Basis |
|---|---|---|
| Cold start → first pixel | ≤ 200 ms | 136 ms measured + decode headroom |
| Warm open via IPC | ≤ 20 ms | 32 ms measured, minus client Qt startup |
| Next/prev, image preloaded | ≤ 16 ms (1 frame) | cache hit, no decode |
| Next/prev, cache miss, 24 MP | ≤ 120 ms | 43 ms scaled decode + upload |

### 3.3 Decode: full vs scaled

`QImageReader::setScaledSize()` triggers libjpeg's scaled DCT path. Mean of 3 runs, warm
page cache, target 2560×1440:

| Source | Full decode | Scaled decode | Speedup |
|---|---|---|---|
| 2 MP (1920×1080) | 4.4 ms | 10.6 ms | **0.41× — slower** |
| 12 MP (4000×3000) | 34.0 ms | 21.3 ms | 1.59× |
| 24 MP (6000×4000) | 63.5 ms | 43.1 ms | 1.47× |

> **Design rule, evidence-backed:** only call `setScaledSize()` when the target is strictly
> smaller than the source in both axes. On the 2 MP case the "scaled" target was *larger*
> than the source, and asking libjpeg to upscale cost 2.4× more than a plain decode.
> Guard it: `if (target.width() < orig.width() && target.height() < orig.height())`.

> ⚠️ **Benchmark caveat — must be re-run.** These numbers come from *synthetic* JPEGs built
> from flat colour rectangles, which compress far better than photographs. Absolute times
> will be worse on real images and the crossover point may move. Re-running this against a
> real photo corpus is **Phase 0 task P0-4**, and the design rule above must be re-validated
> before Phase 2 hard-codes it.

### 3.4 Memory model

Decoded cost is `width × height × 4` bytes (`Format_ARGB32_Premultiplied`).

| Image | Full-res | At 2560×1440 |
|---|---|---|
| 24 MP (6000×4000) | 96 MB | 14.7 MB |
| 12 MP (4000×3000) | 48 MB | 14.7 MB |

Preloading ±4 at display resolution ≈ **9 × 14.7 MB ≈ 132 MB** — comfortable. Preloading
±4 at *full* resolution on a 24 MP corpus ≈ **864 MB** — not. This is precisely why we
scale, and why the cache is byte-budgeted rather than count-budgeted (§4.2).

### 3.5 Format support

Currently available via `QImageReader::supportedImageFormats()`:

```
bmp cur gif icns ico jfif jp2 jpeg jpg mng pbm pdf pgm png ppm
svg svgz tga tif tiff wbmp webp xbm xpm
```

**Missing: AVIF, HEIF/HEIC, JXL.** `libavif`, `libheif` and `libjxl` are already installed,
but the Qt plugins that expose them are not. `extra/kimageformats 6.29.0-1` supplies them.

> **Decision:** declare `kimageformats` an optional dependency; detect at runtime via
> `supportedImageFormats()` and surface the supported set in Settings rather than hard-coding
> a list.

### 3.6 What qView does, and where we diverge

Read from `src/qvimagecore.cpp`:

| Aspect | qView | OmaView |
|---|---|---|
| Preload distance | `1` (basic) / `4` (enhanced) | same, user-selectable (§4.2) |
| Cache budget | 256,000 KiB / 2,048,000 KiB | same defaults, byte-budgeted LRU |
| Cache key | `path + "\n" + fileSize + "\n" + colorSpaceHash` | same, **plus decode dimensions** |
| Threading | `QtConcurrent::run` + `QFutureWatcher` | `QThreadPool`, bounded (§4.2) |
| EXIF | `setAutoTransform(true)` | same |
| Scaled decode | **never calls `setScaledSize()`** | conditional (§3.3) |
| Pixel format | `Format_ARGB32_Premultiplied` | same |

**The one real tension.** qView decodes at full resolution, so zoom is free and lossless.
If we scale at decode, zooming past the decoded size shows softness. Resolved by the
two-tier scheme in §4.3 — and the cache key must therefore include decode dimensions, or a
scaled entry will be wrongly served to a zoomed request.

---

## 4. Phases

Each phase has an exit criterion that is *measurable*, not "feels done."

### Phase 0 — Foundations

Consolidate the spikes into a real repo and re-validate the shaky evidence.

| # | Task |
|---|---|
| P0-1 | Repo `omaview` under `@p134c0d3`; MIT; CMake + Ninja; `.editorconfig` |
| P0-2 | `qt_add_qml_module` skeleton: `URI OmaView`, `NO_GENERATE_PLUGIN_SOURCE`, `CLASS_NAME OmaViewPlugin` |
| P0-3 | CI: build on Arch container, `qmllint`, `clang-format`, ctest |
| P0-4 | **Re-run §3.3 benchmarks against a real photo corpus** (≥50 images, mixed 2–45 MP, JPEG+PNG+WebP); publish results in `docs/bench.md` |
| P0-5 | Decide the §3.3 threshold from P0-4 data, not from the synthetic numbers |

> **Two build gotchas already hit and solved** — bake these into P0-2 or you will lose an
> hour each: (a) any class carrying `QML_ELEMENT` must live in a **header**, because Qt's
> generated `*_qmltyperegistrations.cpp` reaches it through `__has_include(<name.h>)`; and
> (b) a hand-written `QQmlEngineExtensionPlugin` collides with the one `qt_add_qml_module`
> generates unless you pass `NO_GENERATE_PLUGIN_SOURCE`.

**Exit:** `cmake --build` produces `libomaview.so`; `QML_IMPORT_PATH=… quickshell -p probe.qml`
prints the singleton greeting; `docs/bench.md` has real-corpus numbers.

### Phase 1 — Core viewer

| # | Task |
|---|---|
| P1-1 | `FloatingWindow`, correct `title` (filename + dimensions), sane default geometry |
| P1-2 | `ImageProvider` with EXIF `setAutoTransform(true)`, conditional scaled decode |
| P1-3 | Directory model: enumerate siblings, natural sort, filter by `supportedImageFormats()` |
| P1-4 | Navigation: next/prev/first/last; wrap configurable |
| P1-5 | Fit modes: fit-window, fit-width, 1:1; pan on drag |
| P1-6 | Error states: unreadable / unsupported / zero-byte, themed and non-modal |
| P1-7 | CLI: `omaview <file>`, `omaview <dir>`, stdin list |

**Exit:** opens any supported file from CLI, arrows navigate the directory, EXIF-rotated
JPEGs display upright, cold start ≤ 200 ms measured.

### Phase 2 — Preloading and cache (the performance core)

| # | Task |
|---|---|
| P2-1 | `DecodeCache`: byte-budgeted LRU, key = `path + size + mtime + colorSpaceHash + decodeDims` |
| P2-2 | `Preloader` on a bounded `QThreadPool` (`maxThreadCount` = `idealThreadCount()-1`, floor 2; measured ideal = 8) |
| P2-3 | Modes: `off` / `adjacent` (±1, 250 MB) / `extended` (±4, 2 GB) — qView's constants |
| P2-4 | **Directional prediction**: on forward travel weight the window forward (e.g. +5/−1) |
| P2-5 | Cancellation: dropping out of the window cancels in-flight decodes |
| P2-6 | Instrumentation: cache hit rate, decode ms, bytes resident — exposed via IPC for tests |

> P2-4 is a genuine improvement over qView, which preloads symmetrically. Perceived speed
> comes from the direction you are actually travelling.

**Exit:** with `extended` on a 200-image corpus, held-arrow navigation sustains ≥ 30 fps with
cache hit rate ≥ 90%, and RSS stays under the configured budget +10%.

### Phase 3 — Theme integration

| # | Task |
|---|---|
| P3-1 | Parse `colors.toml`; map `background`/`foreground`/`accent`/`muted` to surfaces |
| P3-2 | `FileView { watchChanges: true }` → live repaint on `omarchy theme set` |
| P3-3 | Read `mode = "dark"/"light"` to pick chrome weights |
| P3-4 | Fallback palette when the theme dir is absent (non-Omarchy hosts) |
| P3-5 | Optional `shell.toml` per-surface roles, degrading gracefully (note: mode `0600`) |

**Exit:** `omarchy theme set` visibly recolours an open window within one frame, no restart,
no flicker; OmaView still launches correctly with the theme dir renamed away.

### Phase 4 — Toolbar and settings

| # | Task |
|---|---|
| P4-1 | Bottom toolbar, hidden by default, reveal on shortcut (default `T`) and on pointer-near-bottom |
| P4-2 | Slide/fade transition honouring the theme accent |
| P4-3 | Controls: prev/next, fit mode, zoom, rotate-view, Settings |
| P4-4 | Settings panel: preload mode, cache budget, toolbar shortcut, wrap, bg colour source, start-fullscreen |
| P4-5 | Persist to `~/.config/omaview/config.toml`; hot-reload via `FileView` |
| P4-6 | Keybinding editor for the reveal shortcut |

**Exit:** every §4 setting persists across restart and takes effect without one; toolbar
never steals focus from the image.

### Phase 5 — Daemon and IPC

| # | Task |
|---|---|
| P5-1 | `IpcHandler { target: "omaview" }` — `open`, `next`, `prev`, `raise`, `quit`, `status` |
| P5-2 | **Thin C++ client** writing the socket directly — do not shell out to `quickshell ipc call` (§2.4) |
| P5-3 | Launch protocol: try IPC; on failure start daemon and retry with backoff |
| P5-4 | `--no-duplicate` + `--daemonize`; single instance per `$WAYLAND_DISPLAY` |
| P5-5 | Multi-window: `--new-window` opts out of reuse |
| P5-6 | Idle shutdown after configurable timeout (default: never) |

**Exit:** warm open ≤ 20 ms measured end-to-end; killing the daemon mid-flight leaves no
stale socket; concurrent `omaview` invocations do not race.

### Phase 6 — Packaging

| # | Task |
|---|---|
| P6-1 | `PKGBUILD`; depends `quickshell`, `qt6-base`, `qt6-declarative`; optdepends `kimageformats` |
| P6-2 | Install QML module to `/usr/lib/qt6/qml/OmaView/` so no `QML_IMPORT_PATH` is needed |
| P6-3 | `omaview.desktop` with correct `MimeType=` from the runtime-supported set |
| P6-4 | Do **not** auto-register as default handler; ship `omaview --set-default` |
| P6-5 | Hyprland window rules snippet (float/centre/size) for `~/.config/hypr/` |
| P6-6 | AUR submission as `omaview-git` |

**Exit:** clean `makepkg` in a fresh chroot; install → `omaview <file>` works with no env vars.

### Phase 7 — Polish

| # | Task |
|---|---|
| P7-1 | **Two-tier decode** (§4.3 below): scaled first paint, full-res promotion in background |
| P7-2 | Colour management: honour embedded ICC, target display profile (qView does this) |
| P7-3 | Animated GIF/WebP via `AnimatedImage`, with playback controls |
| P7-4 | Smooth zoom to cursor; high-quality filtering above 1:1 |
| P7-5 | Slideshow |
| P7-6 | Session restore |

**Exit:** zooming a 24 MP image to 1:1 shows full detail within 150 ms of the gesture.

### 4.3 Two-tier decode (design detail for P7-1)

The resolution of the §3.6 tension:

1. **Tier 1 — display.** Decode scaled to `min(windowSize × devicePixelRatio, native)`.
   Fast (43 ms at 24 MP), small (14.7 MB), and what the preloader caches.
2. **Tier 2 — inspect.** The moment zoom exceeds the tier-1 resolution, enqueue a full-res
   decode of the *current image only*, at high priority, and swap it in when ready.

The cache key **must** include decode dimensions (P2-1), or a tier-1 entry will be served to
a tier-2 request and zoom will silently show a blurry image. Tier-2 entries get their own
small budget (default: 2 images) so a 96 MB full-res decode cannot evict the whole tier-1 window.

---

## 5. Risks

| Risk | Severity | Mitigation |
|---|---|---|
| Quickshell's C++ module loading is undocumented and could break | **High** | Pin `quickshell` in `depends`; CI smoke-test the probe against each release; §2.2 spike is the regression test |
| Synthetic benchmarks mislead the §3.3 threshold | **High** | P0-4 blocks Phase 2 |
| `Format_ARGB32_Premultiplied` at 4 bytes/px makes extended mode heavy on 45 MP+ corpora | Medium | Byte-budgeted cache; scaled tier-1; expose resident bytes in Settings |
| Quickshell's QML engine may restrict imports in a future release | Medium | Fallback: ship a standalone Qt6 QML app reusing the same C++ module — the module is engine-agnostic by construction |
| Scope creep in Settings (where these projects die) | Medium | Phase 4 list is closed; anything else waits for v2 |
| `shell.toml` is mode `0600` | Low | Read-with-fallback; never require it |

> The fallback in row 4 is why §2.2 puts *everything* pixel-related in the C++ module and
> nothing in Quickshell-specific QML. If Quickshell ever stops loading external modules, the
> port is a new `main.cpp` and a `QQmlApplicationEngine` — the decode/cache/preload core is
> untouched. **Do not let Quickshell types leak into the C++ layer.**

---

## 6. Open questions

1. **Zoom past 1:1** — resample in C++ (control, cost) or let the scene graph do it (free,
   bilinear)? Decide with a P7-4 prototype.
2. **Directory watching** — should adding a file to the open directory update the list live?
   `FileView` watches files, not dirs; would need `QFileSystemWatcher` in C++.
3. **Wide-gamut** — does the compositor advertise a display profile we can target, or do we
   assume sRGB for v1? (qView supports sRGB / Display P3 / detected.)
4. **Should `imv` stay the Omarchy default?** Not our call (§7.3) — but worth a Discussions
   post once OmaView is real.

---

## 7. Appendices

### Appendix A — Reproducing the evidence

```bash
# §2.1 — Quickshell ships nothing to link against
pacman -Ql quickshell | grep -E "\.h$|\.hpp$|cmake|\.so$|pkgconfig"   # empty
pacman -Ql quickshell | wc -l                                          # 123

# §2.2 — C++ QML module loads into Quickshell
#   build a qt_add_qml_module with NO_GENERATE_PLUGIN_SOURCE, then:
QML_IMPORT_PATH=$PWD/build/qml quickshell -p probe.qml

# §2.3 — theme source of truth
ls ~/.local/state/omarchy/current/theme/
sed -n '1,20p' ~/.local/state/omarchy/current/theme/colors.toml
sed -n '1,20p' /usr/share/omarchy/shell/Commons/Color.qml   # pragma Singleton

# §3.1 — cold start, window mapped (poll hyprctl clients for the class)
#   qView class: com.interversehq.qView

# §3.3 — decode benchmark
#   QImageReader with/without setScaledSize, mean of 3, warm cache

# §3.5 — runtime format support
#   QImageReader::supportedImageFormats()

# §2.4 — daemon + IPC
quickshell -p daemon.qml &                       # IpcHandler { target: "viewer" }
quickshell -p daemon.qml ipc call viewer open /path/to.jpg
```

Spike sources are in this session's scratchpad: `omaview-spike/`, `qs-cpp-probe/`,
`decode-bench/`, `ipc-probe/`. **Copy them into the repo in P0-1 before the scratchpad is
cleaned** — they are the executable form of this document's evidence.

### Appendix B — Environment as measured

| | |
|---|---|
| Omarchy | 4.0.1-1 |
| Quickshell | 0.3.1-1 |
| Qt | 6.11.2 |
| CPU / threads | Intel i5-1135G7 / 8 |
| RAM | 30 GB |
| Compositor | Hyprland (Wayland) |
| Monitors | 2 × 1920×1080, stacked vertically |

### 7.3 — Distribution stance

OmaView ships **standalone**, not upstream. `basecamp/omarchy` currently carries **2,318
open issues and PRs** (1,317 of them PRs); a whole new application is not a realistic merge
target, and Omarchy's viewer default is a maintainer decision. Ship it under `@p134c0d3`,
let it earn adoption, and only then open a Discussions thread about the default.

### Appendix C — A note on `gh` search

`gh pr list --search` / `gh issue list --search` **silently return empty** against
`basecamp/omarchy` — verified by searching known-present terms. Anyone checking this repo for
duplicate work will get a false all-clear. Enumerate and grep locally instead:

```bash
gh api --paginate 'repos/basecamp/omarchy/issues?state=open&per_page=100' \
  --jq '.[] | [(if .pull_request then "PR" else "ISSUE" end), .number, .title] | @tsv' > open.tsv
```
