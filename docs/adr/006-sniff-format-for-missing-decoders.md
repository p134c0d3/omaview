# ADR-006 — Sniff the container when no decoder claims a file

**Status:** accepted, 2026-08-30
**Implemented by:** `Decoder::sniffFormat()` in `src/decoder.cpp`

## Context

3 of 294 images in the development corpus are AVIF files carrying a `.png`
extension, and no AVIF decoder is installed (`/usr/lib/qt6/plugins/imageformats/`
has no `libqavif.so`, though `libavif` itself is present).

`QImageReader::imageFormat()` only reports formats it can actually **decode**, so
with the plugin missing it returns an empty string. The user gets:

```
Unrecognised image format
```

for a perfectly ordinary AVIF — a dead end that blames the file.

## Decision

When `imageFormat()` comes back empty, sniff the magic bytes for the modern
formats that `extra/kimageformats` supplies (AVIF, HEIF, JXL) and name both the
format and the package:

```
AVIF needs a decoder — install kimageformats
```

## Rationale

The sniff is 20 lines and reads 32 bytes: an ISO-BMFF `ftyp` box at offset 4
with the brand at offset 8 covers AVIF and HEIF, and JPEG XL has both a raw
codestream signature and a BMFF container.

This is deliberately *not* an attempt at general format detection — Qt already
does that for everything it can decode. It only fills the gap where Qt's answer
is "nothing", which is precisely where the user needs the most help.

## Consequences

`kimageformats` is an optional dependency (Phase 6, P6-1). Installing it makes
these files simply work, and the sniff path stops being reached for them.
