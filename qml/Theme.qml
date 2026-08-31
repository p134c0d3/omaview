pragma Singleton

import QtQuick

// Placeholder palette. Phase 3 replaces this with a FileView on
// ~/.local/state/omarchy/current/theme/colors.toml so `omarchy theme set`
// recolours an open window live. Everything else already binds to these names,
// so that change touches only this file.
QtObject {
    readonly property color background: "#15191d"
    readonly property color surface: "#1f262c"
    readonly property color foreground: "#c6d0d8"
    readonly property color muted: "#6b7b87"
    readonly property color accent: "#d98e2b"
    readonly property color urgent: "#c9604c"
}
