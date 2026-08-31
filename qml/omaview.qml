import QtQuick
import Quickshell
import Quickshell.Io
import OmaView
import "."

// OmaView entry point.
//
// The process is a plain `quickshell -p omaview.qml`. All pixel work happens in
// the C++ QML module (libomaview.so) loaded off QML_IMPORT_PATH; Quickshell
// ships nothing linkable, so this is the only way to combine the two.
// docs/omaview-spec.md section 2.2, docs/adr/003-hand-written-plugin-class.md.
ShellRoot {
    id: shell

    // The wrapper script passes either a single path or, for a piped file list,
    // the name of a file holding one path per line. Quickshell gives QML no
    // access to argv, so the environment is the only channel.
    Component.onCompleted: {
        const listFile = Quickshell.env("OMAVIEW_LIST_FILE");
        if (listFile) {
            listReader.path = listFile;
            return;
        }
        const path = Quickshell.env("OMAVIEW_PATH");
        if (path)
            OmaView.open(path);
        else
            console.warn("neither OMAVIEW_PATH nor OMAVIEW_LIST_FILE is set");
    }

    FileView {
        id: listReader
        onLoaded: {
            const paths = text().split("\n").filter(line => line.trim().length > 0);
            if (!OmaView.openList(paths))
                console.warn("file list produced nothing openable");
        }
        onLoadFailed: console.warn("cannot read file list", path)
    }

    FloatingWindow {
        id: window

        // FloatingWindow exposes no x/y/screen: under Wayland the compositor
        // places windows. Size is all we control here; placement belongs in a
        // Hyprland window rule. docs/environment.md E6.
        implicitWidth: 1200
        implicitHeight: 800
        minimumSize: Qt.size(320, 240)
        visible: true
        color: Theme.background
        title: OmaView.windowTitle

        Viewer {
            id: viewer
            anchors.fill: parent
            visible: !OmaView.hasError
        }

        ErrorState {
            anchors.fill: parent
            visible: OmaView.hasError
            fileName: OmaView.currentName || Qt.application.name
            message: OmaView.errorString
        }

        // Status line: index and dimensions, always visible in Phase 1. The
        // Phase 4 toolbar replaces it.
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 26
            color: Theme.surface
            opacity: 0.92

            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 10
                elide: Text.ElideMiddle
                color: Theme.muted
                font.pixelSize: 12
                text: {
                    if (OmaView.count <= 0)
                        return "no images";
                    const s = OmaView.cacheStats;
                    const modes = ["off", "adjacent", "extended"];
                    return `${OmaView.currentIndex + 1}/${OmaView.count}   ${OmaView.currentName}   `
                         + `${OmaView.sourceSize.width}×${OmaView.sourceSize.height}   `
                         + `cache ${(s.hitRate * 100).toFixed(0)}% `
                         + `${(s.residentBytes / 1048576).toFixed(0)}MB/${s.entries}   `
                         + `preload ${modes[OmaView.preloadMode]}`;
                }
            }
        }

        Item {
            anchors.fill: parent
            focus: true

            Keys.onPressed: event => {
                switch (event.key) {
                case Qt.Key_Right:
                case Qt.Key_Space:
                case Qt.Key_PageDown:
                    OmaView.next();
                    break;
                case Qt.Key_Left:
                case Qt.Key_Backspace:
                case Qt.Key_PageUp:
                    OmaView.previous();
                    break;
                case Qt.Key_Home:
                    OmaView.first();
                    break;
                case Qt.Key_End:
                    OmaView.last();
                    break;
                case Qt.Key_F:
                    viewer.fitMode = Viewer.FitMode.Window;
                    break;
                case Qt.Key_W:
                    viewer.fitMode = Viewer.FitMode.Width;
                    break;
                case Qt.Key_1:
                    viewer.fitMode = Viewer.FitMode.Actual;
                    break;
                case Qt.Key_P:
                    // Cycle the prefetch policy: off -> adjacent -> extended.
                    OmaView.preloadMode = OmaView.preloadMode === OmaView.Extended
                        ? OmaView.Off
                        : OmaView.preloadMode + 1;
                    break;
                case Qt.Key_F11:
                    window.fullscreen = !window.fullscreen;
                    break;
                case Qt.Key_Escape:
                case Qt.Key_Q:
                    Qt.quit();
                    break;
                default:
                    return;
                }
                event.accepted = true;
            }
        }
    }
}
