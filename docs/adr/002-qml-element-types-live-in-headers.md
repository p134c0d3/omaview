# ADR-002 — Types with QML_ELEMENT must be declared in a header

**Status:** accepted, 2026-08-30
**Implemented by:** `src/omaview.h`, `target_include_directories` in `CMakeLists.txt`

## Context

`OmaView` is exposed to QML with `QML_ELEMENT` + `QML_SINGLETON`. Defining it in
`src/omaview.cpp` alone fails to build:

```
error: 'OmaView' was not declared in this scope
  build/omaview_qmltyperegistrations.cpp
```

## Decision

Every type carrying `QML_ELEMENT` is declared in a header named after its
source file, and `src/` is on the target's include path.

## Rationale

`qt_add_qml_module` generates `<target>_qmltyperegistrations.cpp`, which reaches
the registered types through:

```cpp
#if __has_include(<omaview.h>)
#  include <omaview.h>
#endif
```

The `__has_include` guard means a missing header is not an error at that point —
the include is silently skipped and the failure surfaces later as an undeclared
identifier, which points at the wrong place entirely. Two conditions must both
hold: the header must exist and be named after the source file, and its
directory must be on the include path.

Hence `target_include_directories(omaview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)`
is load-bearing, not tidiness.

## Consequences

Moving a `QML_ELEMENT` class into a `.cpp` will break the build with a message
that does not mention QML. Anyone touching the registered types should read this
first.
