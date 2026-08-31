import QtQuick
import OmaView

// The image surface: decode target selection, fit modes, pan and zoom.
//
// Invariant: nothing here reads Image.sourceSize. That property is BOTH the
// requested decode size and, after loading, the delivered size, so reading it
// while binding it feeds the layout back into the decode request. Native
// dimensions come from OmaView.sourceSize, which C++ probes from the file
// header and never changes as a side effect of layout.
Item {
    id: root

    enum FitMode {
        Window,
        Width,
        Actual
    }

    property int fitMode: Viewer.FitMode.Window
    property real zoom: 1.0

    readonly property int nativeWidth: OmaView.sourceSize.width
    readonly property int nativeHeight: OmaView.sourceSize.height
    readonly property bool hasImage: nativeWidth > 0 && nativeHeight > 0

    // Scale that satisfies the fit mode, before the user's zoom multiplier.
    readonly property real fitScale: {
        if (!hasImage || width <= 0 || height <= 0)
            return 1.0;
        switch (fitMode) {
        case Viewer.FitMode.Width:
            return width / nativeWidth;
        case Viewer.FitMode.Actual:
            return 1.0;
        default:
            return Math.min(width / nativeWidth, height / nativeHeight);
        }
    }

    readonly property real effectiveScale: fitScale * zoom
    readonly property real displayWidth: nativeWidth * effectiveScale
    readonly property real displayHeight: nativeHeight * effectiveScale

    // The decode target handed to the C++ provider, quantised to 256 px steps
    // so dragging a window edge does not trigger a decode per frame. Depends
    // only on the viewport, never on the loaded image.
    readonly property int decodeStep: 256
    readonly property size decodeTarget: Qt.size(
        Math.ceil(Math.max(width, 1) * Screen.devicePixelRatio / decodeStep) * decodeStep,
        Math.ceil(Math.max(height, 1) * Screen.devicePixelRatio / decodeStep) * decodeStep)

    // The viewport size changes several times while the compositor maps and
    // tiles the window, and each change would otherwise cost a full decode.
    // Debounce it -- but let the FIRST target through immediately, because the
    // cold-start budget is 200 ms and a debounce delay would eat most of it.
    property size settledTarget: Qt.size(0, 0)

    onDecodeTargetChanged: {
        if (settledTarget.width === 0)
            settledTarget = decodeTarget;
        else
            settleTimer.restart();
    }

    Timer {
        id: settleTimer
        interval: 150
        onTriggered: root.settledTarget = root.decodeTarget
    }

    // The preloader must warm the cache under the same key the provider will
    // look up, so the target it uses comes from here rather than being guessed
    // in C++. See ADR-008.
    onSettledTargetChanged: OmaView.decodeTarget = settledTarget

    function resetView() {
        zoom = 1.0;
        content.contentX = 0;
        content.contentY = 0;
    }

    onFitModeChanged: resetView()

    Connections {
        target: OmaView
        function onCurrentChanged() { root.resetView(); }
    }

    Flickable {
        id: content
        anchors.fill: parent
        // Sized from the image, never from holder, or contentWidth and
        // holder.width form a binding loop.
        contentWidth: holder.width
        contentHeight: holder.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Item {
            id: holder
            width: Math.max(content.width, root.displayWidth)
            height: Math.max(content.height, root.displayHeight)

            Image {
                id: image
                anchors.centerIn: parent

                source: OmaView.imageSource
                asynchronous: true
                cache: false
                fillMode: Image.PreserveAspectFit
                // Drives requestedSize in the C++ provider, which is what
                // Decoder::scaledDecodeSize() decides against.
                sourceSize: root.settledTarget
                smooth: true
                mipmap: root.effectiveScale < 1.0

                width: root.displayWidth
                height: root.displayHeight

                onStatusChanged: {
                    if (status === Image.Error)
                        console.warn("OMAVIEW_IMAGE_ERROR", OmaView.currentPath, source);
                }
            }
        }

        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: event => {
                const step = event.angleDelta.y > 0 ? 1.1 : 1 / 1.1;
                root.zoom = Math.max(0.05, Math.min(40, root.zoom * step));
            }
        }
    }

    Spinner {
        anchors.centerIn: parent
        visible: image.status === Image.Loading
    }

    // Minimal spinner rather than a QtQuick.Controls dependency, which would
    // pull a style plugin into the Quickshell process.
    component Spinner: Item {
        id: spinner
        implicitWidth: 28
        implicitHeight: 28

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: 3
            border.color: Theme.muted
            opacity: 0.35
        }

        // Rotating the container is what makes the dot orbit; rotating the dot
        // itself would only spin it in place.
        Item {
            anchors.fill: parent
            transformOrigin: Item.Center

            Rectangle {
                width: 8
                height: 8
                radius: 4
                color: Theme.accent
                x: parent.width / 2 - width / 2
                y: -1
            }

            RotationAnimator on rotation {
                running: spinner.visible
                loops: Animation.Infinite
                from: 0
                to: 360
                duration: 900
            }
        }
    }
}
