import QtQuick
import OpenWave.Shell 1.0

// An application's window when phoc draws it. While the application is in front, this item is only a hole through which
// phoc's picture shows. phoc can't move or shrink that picture along with Ocean's transitions, so a still one takes its
// place whenever the window isn't simply in front.
Item {
    id: root

    property var phoc: null
    property var toplevel: null
    property var appController: null
    property real statusBarHeight: 0
    property real pixelScale: 1

    property string appId: ""
    readonly property string launchedAppId: ""
    property int captureGeneration: 0
    property bool firstPresentationPending: true

    readonly property bool outside: true
    readonly property bool androidWindow: toplevel !== null && toplevel.appId === "Waydroid"
    readonly property bool fullscreen: toplevel !== null && toplevel.fullscreen
    property bool belowStatusBar: true
    readonly property real topInset: belowStatusBar && !fullscreen ? statusBarHeight : 0
    readonly property int uiScale: 1
    // Whether phoc's own picture shows through.
    readonly property bool live: visible && still.empty
    readonly property var surface: QtObject {
        readonly property bool hasContent: true
        readonly property var client: QtObject { property int processId: 0 }
    }

    signal closed()
    signal identified()
    signal androidAppChanged()
    signal minimizeRequested()

    function identify(id) {
        appId = id
        surface.client.processId = appController ? appController.processId(id) : 0
        belowStatusBar = androidWindow || !appController || !appController.drawsUnderStatusBar(id)
    }
    function showFirstFrame() { identified() }
    function watchTextInput() {}
    function takeFocus() {}

    // Brings the window to the front and lets phoc's picture through again.
    function reveal() {
        still.clear()
        if (toplevel) toplevel.activate()
    }

    // Asks phoc for a picture of the window. `done` gets it, or an empty one.
    function takePicture(width, done) {
        if (!phoc || !toplevel || root.height <= 0) {
            done(undefined)
            return
        }
        phoc.takePicture(toplevel, Math.round(width), Math.round(width * root.height / root.width), done)
    }

    // Puts a still picture in the place of the live one, and then calls `done` with something that can be saved.
    function freeze(done) {
        const generation = captureGeneration
        takePicture(root.width * pixelScale, image => {
            // It came back to the front in the meantime.
            if (generation !== captureGeneration) return
            if (image) still.image = image
            done(still.empty ? null : still)
        })
    }
    onVisibleChanged: if (!visible) still.clear()

    WindowPicture {
        id: still
        y: root.topInset
        width: parent.width
        // While the keyboard is open, the window ends above it.
        readonly property real fitting: empty ? 0 : width * imageSize.height / imageSize.width
        height: empty || fitting > (parent.height - y) * 0.85 ? parent.height - y : fitting
    }

    Connections {
        target: root.toplevel
        function onAppIdChanged() { root.identified() }
        function onClosed() { root.closed() }
        function onStateChanged() { if (root.toplevel.minimized && root.live) root.minimizeRequested() }
    }
    Connections {
        target: root.appController
        function onRunningAppsChanged() {
            if (root.androidWindow) root.androidAppChanged()
            else if (root.appId) root.surface.client.processId = root.appController.processId(root.appId)
            else root.identified()
        }
        function onRegistryChanged() { if (root.appId) root.identify(root.appId) }
    }
}
