# Decode benchmark — real corpus

Replaces the synthetic numbers in `docs/omaview-spec.md` §3.3 (spec task P0-4).

```bash
cmake --build build
./build/omaview-bench ~/Pictures --target 2560x1440 --csv docs/bench.csv
```

## Method

- 322 decodable images from a personal photo library, walked recursively.
- Median of 3 runs per image per strategy; page cache warmed first, so this
  measures decode, not I/O.
- Target 2560×1440 — a plausible maximised window on a 1920×1080 display at
  scale 1 rounded up by the viewer's 256 px quantisation.
- Three strategies per image: full decode; `setScaledSize()` to the exact
  aspect-fitted size; `setScaledSize()` to the nearest n/8 of the source.
- Only the numbers are published. The images are personal and stay local.

## Corpus

| | |
|---|---|
| Images | 322 decodable (294 by extension, plus files whose extension lies) |
| Formats | JPEG 183, WebP 69, PNG 39, AVIF 3, PDF 31 |
| Mean | 5.5 MP |
| Max | 61.9 MP |
| Under 2 MP | 164 (51%) |

Note the skew: half the corpus is small, and the largest single JPEG group is 39
identical 4032×3024 phone photos.

## Result by bucket

| bucket | n | full ms | exact-scaled ms | speedup | n/8-scaled ms | speedup |
|---|---|---|---|---|---|---|
| <2 MP | 164 | 13.6 | 16.7 | 0.82× | 8.6 | 1.58× |
| 2–8 MP | 84 | 19.4 | 29.8 | 0.65× | 33.4 | 0.58× |
| 8–16 MP | 54 | 62.7 | 61.6 | 1.02× | 57.5 | 1.09× |
| 16–30 MP | 15 | 267.2 | 259.4 | 1.03× | 257.3 | 1.04× |
| >30 MP | 5 | 628.6 | 628.1 | 1.00× | 621.9 | 1.01× |

Buckets mix formats and are only useful as a first look — the `full` column
averages over every image in the bucket while the scaled columns average over
the subset that had a downscale to measure. The per-format, per-ratio breakdown
in [ADR-001](adr/001-scaled-decode-policy.md) is the analysis that produced the
shipped rule.

## Headline

Megapixels turned out to be the wrong axis entirely. The discriminator is the
**libjpeg DCT numerator** the request implies, and format:

- JPEG at n ≤ 4 (target ≤ half the source): 1.12–1.34× faster, **100% win rate**
- JPEG at n ≥ 5: 0.66–0.90×, **0% win rate**
- PNG and WebP: 0.86–0.98× at every ratio, **0% win rate**

## Shipped policy, measured

```
SHIPPED POLICY (Decoder::scaledDecodeSize), raster formats only
  raster images          :      291 (31 rendered formats excluded)
  full decode everywhere :    13641 ms
  policy                 :    12888 ms  (1.058x)
  images scaled          :       46
  images made SLOWER     :        0
```

## Cold start

Launch → window mapped, polled via `hyprctl clients -j`.

| | run 1 | run 2 | run 3 |
|---|---|---|---|
| OmaView (`quickshell -p omaview.qml`) | 126 ms | 122 ms | 118 ms |
| qView 6.x | 77 ms | 71 ms | 70 ms |

OmaView meets the ≤ 200 ms Phase 1 budget but is roughly 1.7× slower to cold
start than qView. Closing that is the entire point of the Phase 5 daemon, not
something to optimise here.


---

# Navigation benchmark — Phase 2

Measures whether the preloader keeps up with a held arrow key.

```bash
./build/omaview-navbench ~/Pictures --mode extended --steps 200 --rate 30
```

It drives the real `DirectoryModel`, `Preloader` and `DecodeCache` at a fixed
step cadence and reports the latency of getting each image on screen: a cache
hit is ~0, a miss pays a full decode on the foreground path, which is what the
user would feel. The corpus is walked recursively, because revisiting a short
list caches everything after one pass and inflates the hit rate — the tool warns
when there are fewer images than steps.

## Prefetching on and off

200 steps at 30 Hz over 325 images.

| mode | hit rate | p50 | p95 | steps within 33 ms | peak RSS |
|---|---|---|---|---|---|
| off | 0% | 18.9 ms | 331 ms | 71.0% | 407 MB |
| adjacent (±1) | 72% | 0.05 ms | 355 ms | 73.5% | 901 MB |
| extended (±4) | 91.5% | 0.05 ms | 375 ms | 91.5% | 1760 MB |

## By navigation rate, extended

| rate | hit rate | p95 | steps within budget | peak RSS |
|---|---|---|---|---|
| 30 Hz — held arrow | 91.5% | 374.6 ms | 91.5% | 1760 MB |
| 10 Hz — fast browsing | 97.5% | 0.10 ms | 98.0% | 1694 MB |
| 5 Hz — normal browsing | 99.5% | 0.07 ms | 100% | 1598 MB |

30 Hz is a stress test: a continuously held arrow key through 200 images. The
residual ~8% of misses there are a heavy tail of very large images — a 62 MP PNG
takes 700–1000 ms to decode against 266 ms of lead time — and no amount of
parallelism closes that gap. See [ADR-009](adr/009-preload-memory-model.md).

## Memory

```
peak RSS  ~=  cache budget  +  concurrent decode cap  +  ~770 MB overhead
```

Bounded, not merely large: 200 steps gives 1866 MB and 500 steps gives 1905 MB.
Both terms are tunable and were measured to be levers, not guesses —
`OMAVIEW_DECODE_CAP_MB` and `OMAVIEW_PRELOAD_THREADS`. The full derivation, the
thread-count sweep, and why the spec's "RSS under budget +10%" criterion was
amended are in [ADR-009](adr/009-preload-memory-model.md).
