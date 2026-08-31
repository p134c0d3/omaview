# ADR-005 — Round-tripping absolute paths through an image provider URL

**Status:** accepted, 2026-08-30
**Implemented by:** `OmaView::imageSource()`, `pathFromProviderId()` in `src/imageprovider.cpp`

## Context

The provider is addressed as `image://omaview/<path>`. Two things happen to the
path on the way in, neither obvious:

1. `QQuickPixmap` hands the provider everything after `image://omaview/` — the
   **leading slash is already gone**, so `/home/x.jpg` arrives as `home/x.jpg`
   and every absolute path silently becomes relative.
2. The URL is percent-encoded. The corpus this was developed against contains
   directories with spaces in their names, so this is not hypothetical.

Observed directly, with `QT_LOGGING_RULES='omaview.debug=true'`:

```
DEBUG omaview: decode request "home/user/Pictures/holiday photo.jpg"
                           -> "/home/user/Pictures/holiday photo.jpg"
```

## Decision

- Build the URL with `QUrl::toPercentEncoding(path, "/")` — encode everything
  except the separators.
- In the provider, `QUrl::fromPercentEncoding()` and prepend `/` when the id
  does not already start with one.

## Consequences

The debug line above is kept (`QT_LOGGING_RULES='omaview.debug=true'`) because
this failure mode is invisible otherwise: the `Image` just never leaves
`Loading`, with no error and no log.

A relative path can never be passed to the provider. `DirectoryModel` stores
`absoluteFilePath()` throughout, so this holds by construction.
