# ADR-004 — QQuickAsyncImageProvider, not QQuickImageProvider

**Status:** accepted, 2026-08-30
**Implemented by:** `src/imageprovider.{h,cpp}`

## Context

The spike used the synchronous `QQuickImageProvider`. It works, and with
`Image { asynchronous: true }` Qt already runs `requestImage()` off the GUI
thread, so the simpler class is tempting.

## Decision

Use `QQuickAsyncImageProvider`, returning a `QQuickImageResponse` that is also a
`QRunnable` on an owned `QThreadPool`.

## Rationale

Only `QQuickImageResponse` has `cancel()`. Phase 2's preloader has to drop
decodes for images that fall out of the prefetch window as the user keeps
navigating; with the synchronous provider there is no way to reach an in-flight
decode, so a fast scroll through a directory would queue an unbounded pile of
decodes that nobody wants any more.

Choosing this now costs nothing. Retrofitting it later would mean rewriting the
provider, the cache lookup path, and the preloader together.

It also puts thread-pool sizing under our control:
`max(2, idealThreadCount() - 1)`, leaving a core for the GUI and render threads.

## Lifetime contract

`QQuickPixmapReader` deletes a response only after it emits `finished()`. So:

- `setAutoDelete(false)` — the pool must never free an object the engine owns.
- `run()` emits `finished()` on **every** path, cancellation included, or the
  response leaks and the `Image` element hangs in `Loading` forever.
- The `QThreadPool` is a member of the provider, which the engine owns, so its
  destructor waits for queued runnables before anything they touch goes away.
