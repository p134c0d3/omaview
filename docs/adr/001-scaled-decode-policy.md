# ADR-001 — When to ask QImageReader for a scaled decode

**Status:** accepted, 2026-08-30
**Supersedes:** `docs/omaview-spec.md` §3.3
**Implemented by:** `Decoder::scaledDecodeSize()` in `src/decoder.cpp`

## Context

`QImageReader::setScaledSize()` can decode an image directly at a reduced size.
The engineering spec claimed this was a 1.47–1.59× win at 12–24 MP and set the
rule as *"scale whenever the target is strictly smaller than the source in both
axes."*

Those numbers came from **synthetic flat-colour JPEGs**, which compress far
better than photographs. The spec flagged re-measuring as blocking task P0-4.

## Measurement

322 images, `~/Pictures`, median of 3 runs, warm page cache, target 2560×1440.
Reproduce with `./build/omaview-bench ~/Pictures --csv docs/bench.csv`.

Three decode strategies were timed per image: full decode, `setScaledSize()` to
the exact aspect-fitted size, and `setScaledSize()` to the nearest n/8 of the
source (libjpeg's native scaling grid).

Grouped by format and by the DCT numerator *n* the request implies:

| format | n (of 8) | ratio | images | median speedup | win rate |
|---|---|---|---|---|---|
| jpeg | 3 | 0.375 | 7 | **1.12×** | 100% |
| jpeg | 4 | 0.500 | 39 | **1.34×** | 100% |
| jpeg | 5 | 0.625 | 2 | 0.90× | 0% |
| jpeg | 6 | 0.750 | 30 | 0.76× | 0% |
| jpeg | 7 | 0.875 | 3 | 0.66× | 0% |
| png | 2–6 | any | 14 | 0.96× | 0% |
| webp | 6–7 | any | 6 | 0.86× | 0% |
| pdf | any | any | 3 | 1.31–3.09× | 100% |

The separation is total: **every JPEG at n ≤ 4 got faster, every JPEG at n ≥ 5
got slower, and no PNG or WebP got faster at any ratio.**

## Decision

Scale only when it was measured to help:

- **JPEG**: scale only when the aspect-fitted target is at most **half** the
  source in both axes (n ≤ 4), and request the **n/8-aligned size**, not the
  exact fitted size.
- **PNG, WebP, everything else raster**: never scale. Decode whole.
- **PDF, SVG**: always render at the fitted size — these are rendered, not
  decoded, so the request *is* the resolution.

## Why the obvious rule is wrong

libjpeg can only decode at n/8 of native size, and libjpeg-turbo only has
reduced IDCT paths for n ≤ 4. Above that it runs the full IDCT anyway, so the
scaled path saves nothing and Qt then pays for a smooth resample to hit the
exact requested size. Asking for the n/8-aligned size skips that resample —
worth a further 1.19× → 1.34× at n = 4.

PNG and WebP have no scaled-decode path at all. `setScaledSize()` there is a
full decode *plus* a resample: strictly more work, which is exactly what the
0.86–0.98× numbers show.

The spec's rule would have scaled all 124 candidates and made **78 of them
slower**.

## Consequences

Validated end to end against the shipped implementation over the same corpus:

```
SHIPPED POLICY (Decoder::scaledDecodeSize), raster formats only
  raster images          :      291 (31 rendered formats excluded)
  full decode everywhere :    13641 ms
  policy                 :    12888 ms  (1.058x)
  images scaled          :       46
  images made SLOWER     :        0
```

1.058× across the whole corpus looks modest because most images are small and
the policy correctly leaves them alone; on the 46 it does touch the median is
1.34×. **Zero regressions** is the number that matters.

Rendered formats are excluded from that ratio on purpose. For a vector source,
rendering at display resolution is a *quality* decision: a 612×792 PDF page
rendered at 1112×1440 costs more time and looks correct, where rendering small
and letting the GPU upscale is cheap and blurry. Folding that into a speed ratio
would be dishonest.

## Caveats

- Corpus skew: 164 of 322 images are under 2 MP, and the largest JPEG group is
  39 identical-resolution 4032×3024 phone photos. The n ≤ 4 boundary is
  well-supported; the n = 3 and n = 5 rows rest on 7 and 2 images.
- Single machine (i5-1135G7, 8 threads). The n ≤ 4 boundary follows from
  libjpeg's IDCT paths, not from this CPU, so it should port; the magnitude
  will not.
- Threshold is overridable at runtime via `OMAVIEW_MAX_DCT_NUMERATOR` for
  re-measurement without a rebuild.
