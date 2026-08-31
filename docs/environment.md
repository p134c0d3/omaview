# Environment — verified facts

Every row was checked on the target machine, not recalled. Re-verify before
trusting any of it on a different Omarchy or Quickshell version; the command is
given so that is cheap.

Machine: Omarchy 4.0.1-1, Quickshell 0.3.1-1, Qt 6.11.2, Hyprland/Wayland,
Intel i5-1135G7 (8 threads), 30 GB RAM, 2 × 1920×1080 stacked vertically.

## E1 — A real photo corpus exists locally

```bash
find ~/Pictures -type f \( -iname '*.jpg' -o -iname '*.png' -o -iname '*.webp' \) -print0 \
  | xargs -0 identify -format '%m %w %h\n'
```

294 images by extension, mean 5.5 MP, max 61.9 MP; JPEG 183, WebP 69, PNG 39,
AVIF 3. This is what `docs/bench.md` measures against.

## E2 — Half the corpus is under 2 MP

139 of 294 (47%) below 2 MP — the bucket where the spec's synthetic benchmark
had scaled decode 2.4× *slower*. That made re-measuring blocking rather than
nice to have. See [ADR-001](adr/001-scaled-decode-policy.md).

## E3 — File extensions lie

```bash
find ~/Pictures -type f \( -iname '*.png' -o -iname '*.jpg' \) -print0 \
  | xargs -0 identify -format '%m|%e|%f\n' | awk -F'|' '...'
```

4 of 294 mismatch: 3 AVIF-as-`.png`, 1 JPEG-as-`.png`. Hence
`QImageReader::setDecideFormatFromContent(true)` for decoding, with extension
filtering used only as a cheap directory prefilter.

## E4 — Qt has no AVIF, HEIF or JXL decoder here

```bash
ls /usr/lib/qt6/plugins/imageformats/
# libqgif libqicns libqico libqjp2 libqjpeg libqmng libqpdf libqsvg
# libqtga libqtiff libqwbmp libqwebp   -- no libqavif
pacman -Q libavif libheif libjxl      # all installed
pacman -Ss '^kimageformats$'          # extra/kimageformats 6.29.0-1
```

The codec libraries are present but the Qt plugins that expose them are not.
`kimageformats` supplies them and is an optional dependency. Until it is
installed, those 3 corpus files are undecodable — which is why the error state
is a real code path, and why [ADR-006](adr/006-sniff-format-for-missing-decoders.md)
sniffs the container so the message can name the missing package.

## E5 — No EXIF-rotated JPEGs exist in the corpus

```bash
find ~/Pictures -iname '*.jpg' -print0 | xargs -0 identify -format '%[orientation]\n' \
  | sort | uniq -c
```

Every one reads `Undefined`. There is no natural test data for orientation
handling, so `tests/tst_decoder.cpp` generates all 8 variants by splicing a
minimal EXIF APP1 segment into a JPEG it writes itself.

## E6 — FloatingWindow cannot position itself

`/usr/lib/qt6/qml/Quickshell/_Window/quickshell-window.qmltypes:86` exposes
`title`, `minimumSize`, `maximumSize`, `minimized`, `maximized`, `parentWindow`,
`fullscreen` — and no `x`, `y` or `screen`.

Under Wayland the compositor places windows. Default *size* is all the app
controls; placement belongs in a Hyprland window rule (spec P6-5), which makes
that task load-bearing rather than polish.

## E7 — QQuickAsyncImageProvider is available

```bash
grep -n 'QQuickAsyncImageProvider\|QQuickImageResponse\|virtual void cancel' \
  /usr/include/qt6/QtQuick/qquickimageprovider.h
# 39: class QQuickImageResponse : public QObject
# 50:     virtual void cancel();
# 81: class QQuickAsyncImageProvider : public QQuickImageProvider
```

`cancel()` exists only on the async response, which is why the provider is async
from the start. See [ADR-004](adr/004-async-image-provider.md).

## E8 — Qt host tools are not on PATH

`qmllint`, `qmlformat`, `qtpaths6` are in `/usr/lib/qt6/bin/`, which Arch does
not add to `PATH`. `scripts/check` resolves them explicitly.

## E9 — Quickshell leaves stale IPC sockets behind

```bash
ls $XDG_RUNTIME_DIR/quickshell/by-id/     # 9 instance dirs
# every instance.lock names a dead pid; every dir still holds a live ipc.sock
```

Quickshell does not reap its own runtime dirs, and `instance.lock` is a binary
format, not JSON. Two consequences for Phase 5: OmaView's daemon must
`connect()` first and only unlink-and-rebind on `ECONNREFUSED`, and it should
own a documented `QLocalServer` socket rather than reverse-engineering
Quickshell's undocumented wire format.

## E10 — Toolchain

| tool | version |
|---|---|
| cmake | 4.4.2 |
| ninja | 1.13.2 |
| gcc | 16.2.1 |
| Qt | 6.11.2 |
| quickshell | 0.3.1-1 |

`clang-format`, `clang-tidy` and QtTest are present. `ccache` and `namcap` are
not installed; both are optional (build speed, and PKGBUILD linting in Phase 6).


## E11 — Quickshell loads out-of-tree C++ QML modules

The architectural claim, re-confirmed against the real module:

```bash
QML_IMPORT_PATH=$PWD/build/qml OMAVIEW_PATH=/path/to.jpg quickshell -p qml/omaview.qml
# INFO omaview: image provider registered into host QML engine
# DEBUG omaview: decode request "home/..." -> "/home/..." QSize(1024, 1280)
```

`pacman -Ql quickshell` lists 123 files with no header, no CMake config, no
shared library and no pkgconfig, so linking against Quickshell is impossible.
Loading a module into its engine is not — and `initializeEngine()` receives
Quickshell's own `QQmlEngine`, which is enough to install an image provider.

## E12 — QCollator numeric mode needs a locale, and fails silently without one

```bash
LC_ALL=C ./build/tst_decoder directoryModel_sortsNaturally   # FAIL before ADR-007
./build/tst_decoder directoryModel_sortsNaturally            # PASS
```

`QCollator::setNumericMode(true)` degrades to a byte comparison when no locale
is configured, with no diagnostic. Anything user-visible that depends on
collation must not use it. See [ADR-007](adr/007-locale-independent-natural-sort.md).
