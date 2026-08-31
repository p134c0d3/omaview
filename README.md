# OmaView

A fast, Omarchy-themed image viewer: QML on Quickshell for the window and input,
a C++ QML module for every pixel.

**Status: Phase 1.** It opens images and navigates directories. Preloading,
theming, the toolbar and the daemon are Phases 2–5 of
[`docs/omaview-spec.md`](docs/omaview-spec.md).

## Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Requires Qt 6.5+ (`qt6-base`, `qt6-declarative`) and `quickshell` at runtime.
`kimageformats` is optional and adds AVIF, HEIF and JXL.

## Run

```bash
./scripts/omaview ~/Pictures/photo.jpg   # a file, siblings become the list
./scripts/omaview ~/Pictures             # a directory
find . -name '*.jpg' | ./scripts/omaview -
```

| key | |
|---|---|
| `→` `Space` `PgDn` | next |
| `←` `Backspace` `PgUp` | previous |
| `Home` `End` | first / last |
| `F` `W` `1` | fit window / fit width / actual size |
| `Ctrl`+wheel | zoom |
| `F11` | fullscreen |
| `Q` `Esc` | quit |

## Why it exists

Three things a conventional viewer structurally cannot do here:

1. **Live re-theming.** `omarchy theme set` will recolour an open window with no
   restart (Phase 3).
2. **Zero-startup opens.** A resident daemon makes every open after the first
   cost no process startup (Phase 5). Cold start today is 118–126 ms against
   qView's 70–77 ms.
3. **Measured decode.** The scaling policy is derived from 322 real images, not
   from folklore — see [ADR-001](docs/adr/001-scaled-decode-policy.md).

## Development

```bash
./scripts/check   # format, build, tests, qmllint, structure, Quickshell smoke test
```

Read [`AGENTS.md`](AGENTS.md) first. Decisions live in
[`docs/adr/`](docs/adr/), verified environment facts in
[`docs/environment.md`](docs/environment.md), and benchmark method and results in
[`docs/bench.md`](docs/bench.md).

## Licence

MIT.
