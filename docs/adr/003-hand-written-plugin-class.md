# ADR-003 — Hand-written QQmlEngineExtensionPlugin, not the generated one

**Status:** accepted, 2026-08-30
**Implemented by:** `src/plugin.cpp`, `CMakeLists.txt`

## Context

OmaView must install a `QQuickImageProvider` into the QML engine that loads it.
The only hook for that is `QQmlEngineExtensionPlugin::initializeEngine()`, which
means writing the plugin class ourselves.

By default `qt_add_qml_module` also generates a plugin class, and the two
collide at link time:

```
multiple definition of `OmaViewPlugin::qt_metacall(...)'
```

## Decision

```cmake
qt_add_qml_module(omaview
  PLUGIN_TARGET omaview
  CLASS_NAME OmaViewPlugin
  NO_GENERATE_PLUGIN_SOURCE
  ...
)
```

`NO_GENERATE_PLUGIN_SOURCE` suppresses Qt's version; `CLASS_NAME` must match the
hand-written class exactly, because it is written into the generated `qmldir` as
the `classname` entry and the QML engine looks the plugin up by that name.

## Consequences

Dropping either option breaks the build (duplicate symbol) or, worse, produces a
module that loads without ever calling `initializeEngine` — the image provider
silently never registers and every `image://omaview/...` URL fails with no
diagnostic. `scripts/check` runs the smoke test that catches this.
