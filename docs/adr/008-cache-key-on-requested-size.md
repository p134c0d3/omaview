# ADR-008 — Key the cache on the requested size, not the decoded size

**Status:** accepted, 2026-08-30
**Implemented by:** `CacheKey` in `src/decodecache.h`

## Context

A cache entry is a decoded image, and the same file yields different images at
different decode targets. The key must separate them, or a resize would serve
pixels at the wrong resolution.

There are two candidates for the size component:

1. **The size the caller asked for** — the viewport's quantised target.
2. **The size actually decoded** — what `Decoder::scaledDecodeSize()` resolves
   the request to, which for a JPEG is snapped onto libjpeg's n/8 grid and for a
   PNG is the full native size (ADR-001).

## Decision

Key on the **requested** size, together with path, file size and mtime.

## Rationale

Keying on the decoded size would deduplicate: several requested targets often
resolve to one decode, so one entry could serve them all. But resolving requires
knowing the source dimensions, which means a header probe on **every lookup** —
on the path that is supposed to be free.

More importantly, the preloader and the provider must agree on the key or the
cache is useless: the preloader would warm entries under keys nobody looks up,
and the hit rate would be zero while everything appeared to work. Keying on the
requested size makes that agreement structural — QML pushes one decode target
down through `OmaView::setDecodeTarget()`, and both sides use it verbatim.

`fileSize` and `mtimeMs` are both present because either alone misses a real
case: an edit that preserves length, or a restore that preserves mtime.

## Consequences

Two requested targets that resolve to the same decode are stored twice. In
practice the viewport quantises to 256 px steps, so this only happens across a
genuine window resize — at which point the old entries are stale anyway, and
`setDecodeTarget()` clears the cache outright rather than waiting for the LRU to
age them out behind the new ones.

The cost of the mistake in the other direction is much worse than the wasted
memory here, and silent: a hit rate of zero with every component apparently
functioning.
