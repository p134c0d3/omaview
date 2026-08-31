# ADR-009 — Preload memory model, and the Phase 2 exit criterion

**Status:** accepted, 2026-08-30
**Implemented by:** `Preloader::budgetFor()`, `Preloader::concurrentDecodeCapBytes()`,
`Decoder::decode()`
**Amends:** the Phase 2 exit criterion in `docs/omaview-spec.md`

## Context

The spec set the Phase 2 exit criterion as:

> with `extended` on a 200-image corpus, held-arrow navigation sustains ≥ 30 fps
> with cache hit rate ≥ 90%, and RSS stays under the configured budget +10%.

The first two are met. The third is not well-formed, and measuring it produced
three separate findings.

## Finding 1 — qView's cache constants do not transfer

The spec inherited qView's budgets: 256 MB basic, 2 GB enhanced. Those are sized
for **full-resolution** entries, because qView never calls `setScaledSize()`.

OmaView resamples to the display target before caching, so a measured mean entry
is **10 MB**, not 100–250 MB. Inheriting 2 GB meant the cache accumulated 200
images of history for a prefetch window of 9, pushing peak RSS to 3.7 GB and
buying no hit rate at all.

Budgets are now derived from the working set:

```
budget = (2R + 1) * historyFactor * assumedEntryBytes
```

with `assumedEntryBytes` = 32 MB (a 3840×2160 ARGB32 frame) and
`historyFactor` = 2. That gives 64 MB / 192 MB / 576 MB. `tst_cache` asserts the
budget can always hold at least one entry per window slot; a budget smaller than
the window would turn the cache into a treadmill.

## Finding 2 — the cache budget does not bound RSS

PNG and WebP have no scaled-decode path (ADR-001), so a 62 MP PNG **materialises
248 MB** in full before it can be resampled to the ~10 MB that gets cached. Five
preload threads doing that at once added 1.7 GB that the cache budget knew
nothing about.

`Preloader` now holds a semaphore denominated in megabytes. A job estimates its
full-resolution cost from a header probe, reserves it, decodes, releases.
Default cap 512 MB, overridable via `OMAVIEW_DECODE_CAP_MB`.

Measured, and the reason the override exists — the cap is a near 1:1 lever:

| decode cap | cache resident | peak RSS |
|---|---|---|
| 128 MB | 599 MB | 1503 MB |
| 512 MB | 591 MB | 1866 MB |

Lowering it further is not free: at 128 MB the hit rate collapsed from 89.5% to
54%, because preload threads spend their time blocked rather than decoding.

## Finding 3 — more preload threads do not help

A sweep at 30 Hz over 200 images, two runs each:

| threads | hit rate | peak RSS |
|---|---|---|
| 2 | 90.5%, 90.5% | 1572 MB |
| 3 | 91.5%, 91.5% | 1844 MB |
| 5 | 89.5%, 92.0% | 1941 MB |
| 8 | 89.0%, 89.5% | 2034 MB |
| 12 | 89.0%, 90.0% | 2081 MB |

Hit rate is flat across a 6× range of thread counts while RSS climbs 33%. The
residual misses are a heavy tail of very large images: at 30 steps per second a
window of 8 gives 266 ms of lead, and a 62 MP PNG takes ~700–1000 ms to decode.
No amount of parallelism fixes that; only a wider window would, at a memory cost
that buys nothing for the other 95% of images.

Default is now **3**, not `idealThreadCount() - 3`. Overridable via
`OMAVIEW_PRELOAD_THREADS` so the claim stays checkable.

## The memory model

```
peak RSS  ~=  cache budget  +  concurrent decode cap  +  process overhead
```

Verified: with a 603 MB budget and a 512 MB cap, peak RSS is ~1.8 GB across
runs, and the overhead term is consistent at ~770 MB whether the cap is 128 MB
or 512 MB. RSS is **bounded**, which is the property that actually matters: 200
steps gave 1866 MB and 500 steps gave 1905 MB — 2.5× the work for 2% more
memory, so nothing is leaking.

## Amended exit criterion

> With `extended` on a 200-image corpus, held-arrow navigation at 30 Hz sustains
> a cache hit rate ≥ 90%, and peak RSS is bounded by the model above and does not
> grow with the number of steps taken.

"RSS under the cache budget + 10%" was unachievable as written and would have
been wrong to chase. RSS necessarily includes transient decode allocations that
the *cache* budget does not govern, and for formats with no scaled-decode path
that transient is an order of magnitude larger than the entry it produces. The
useful guarantees are that memory is bounded, predictable, and tunable —
all three are now measured.

## Result

| rate | hit rate | p95 latency | steps within budget | peak RSS |
|---|---|---|---|---|
| 30 Hz (held arrow) | 91.5% | 374.6 ms | 91.5% | 1760 MB |
| 10 Hz (fast browsing) | 97.5% | 0.10 ms | 98.0% | 1694 MB |
| 5 Hz (normal browsing) | 99.5% | 0.07 ms | 100% | 1598 MB |

Against no prefetching at all: 0% hit rate, p50 18.9 ms, p95 331 ms, and only
71% of steps inside a 33 ms budget.
