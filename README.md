# OmaView

A fast, Omarchy-themed image viewer: QML on Quickshell for the window and input,
a C++ QML module for every pixel.

**Status: Phase 2.** It opens images, navigates directories, and prefetches
around the cursor so navigation is instant. Theming, the toolbar and the daemon
are Phases 3–5 of [`docs/omaview-spec.md`](docs/omaview-spec.md).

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
| `P` | cycle prefetch: off / adjacent / extended |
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

Prefetching moves a held arrow key from a 0% cache hit rate to 91.5% at 30 steps
per second, and 99.5% at a normal browsing pace — p95 latency 331 ms to 0.07 ms.
Method and numbers in [`docs/bench.md`](docs/bench.md).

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
