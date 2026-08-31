# ADR-007 — Hand-rolled natural sort, not QCollator

**Status:** accepted, 2026-08-30
**Implemented by:** `DirectoryModel::naturalCompare()` in `src/directorymodel.cpp`
**Found by:** CI, on the first run

## Context

Navigation order comes from sorting filenames, and `img2.jpg` must precede
`img10.jpg`. The idiomatic Qt answer is:

```cpp
QCollator collator;
collator.setNumericMode(true);
collator.setCaseSensitivity(Qt::CaseInsensitive);
```

That is what OmaView shipped first. It passed locally and failed in CI:

```
FAIL!  : TestDecoder::directoryModel_sortsNaturally() Compared lists differ at index 1.
   Actual   (names): "img10.jpg"
   Expected         : "img2.jpg"
```

Reproduced on the development machine:

```bash
LC_ALL=C ./build/tst_decoder directoryModel_sortsNaturally   # FAIL
./build/tst_decoder directoryModel_sortsNaturally            # PASS
```

## The actual defect

`QCollator` delegates to ICU and the process locale. With no locale configured,
`setNumericMode(true)` **silently degrades to a byte comparison** — no warning,
no error, no failed call to check.

This is not a CI artefact. It is a user-visible bug for anyone whose environment
has no locale: a systemd user unit, a `LC_ALL=C` wrapper script, a minimal
container, a stripped-down install. They would silently get `img1, img10, img2`
and no way to tell why.

## Decision

Implement the comparison directly. It consults no locale and no ICU.

- Digit runs compare numerically: skip leading zeros, then more significant
  digits wins, then digit by digit. No integer conversion, so a 30-digit run in
  a filename cannot overflow.
- Everything else compares by case-folded code point.
- Strings equal ignoring case and leading zeros fall back to an exact
  comparison, making the result a **total order** — `std::sort` with a
  comparator that is not a strict weak ordering is undefined behaviour, not
  merely wrong output.

## Consequences

File ordering is now identical on every machine regardless of environment,
which matters because it is directly user-visible: it is the order the arrow
keys walk.

CI runs in a bare `archlinux:base-devel` container with no locale set, so it is
now a permanent regression guard for this class of bug. `tst_decoder` also
asserts antisymmetry across a sample set rather than only checking a few
expected orderings.

The lost capability is locale-aware collation of non-ASCII filenames — a Swedish
user will not get `å` sorted after `z`. That is a deliberate trade: deterministic
ordering everywhere beats locale-correct ordering only where a locale happens to
be configured.
