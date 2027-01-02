import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import OpenWave.Shell 1.0
import QtWayland.Compositor
import QtWayland.Compositor.XdgShell
import OpenWave.QuickMenu as Applets
import OpenWave.Contacts 1.0
import OpenWave.Controls 1.0
import OpenWave.Theme 1.0

ApplicationWindow {
    id: root

    readonly property real displayScale: typeof Wallpaper !== "undefined" && Wallpaper && Wallpaper.displayScale > 0
        ? Wallpaper.displayScale : 1
    readonly property real contentScale: Math.min(width / (lying ? 1366 : 768), height / (lying ? 768 : 1366)) * displayScale
    // Set when phoc draws the applications' windows. This window then lies over them and is transparent where an
    // application is in front.
    property var phoc: null
    readonly property bool outside: phoc !== null
    // Screen has only whole numbers for this, but phoc's scale can be 1.4.
    readonly property real windowScale: outside ? phoc.windowScale : Screen.devicePixelRatio
    // The application that shows through at the moment.
    readonly property var liveWindow: !outside ? null
        : applicationVisible && foregroundSurface && foregroundSurface.live ? foregroundSurface
        : exitingSurface && exitingSurface.live ? exitingSurface : null
    // Whatever is below something blurred.
    readonly property Item backdropItem: !applicationVisible ? wallpaperImage : outside ? appPicture : applicationLayer
    property int rotationAngle: 0
    readonly property bool landscape: rotationAngle !== 0
    // phoc turns the whole screen, and this window with it. Without phoc only what is in the window turns.
    readonly property bool lying: outside && landscape
    property bool rotating: false
    property real foldAmount: 1
    property int targetAngle: 0
    property var orientationSensor: null
    property bool sensorPending: false
    readonly property bool rotationBlocked: rotating || sessionLocked || transitionBusy || appLoading
        || promptModal || recentTransition.active || (outside && androidInFront)
    function rotate() {
        turnTo(landscape ? 0 : 90)
    }
    function turnTo(angle) {
        if (rotationBlocked || angle === rotationAngle)
            return
        if (outside) {
            turnOutside(angle)
            return
        }
        if (reduceMotion) {
            setRotation(angle)
            return
        }
        targetAngle = angle
        rotating = true
        rotateAnimation.start()
    }
    // phoc keeps the screen black until everything has its new size. This window gets its own shortly before or after
    // phoc's answer, and only then the layout may change.
    property bool wasWide: false
    function turnOutside(angle) {
        targetAngle = angle
        wasWide = width > height
        rotating = true
        turnTimeout.restart()
        phoc.turn(angle)
    }
    function watchTurn() {
        if (!rotating || phoc.angle !== targetAngle)
            return
        const changesShape = (targetAngle === 0) !== (rotationAngle === 0)
        if (!changesShape || (width > height) !== wasWide)
            finishTurn()
    }
    function finishTurn() {
        turnTimeout.stop()
        setRotation(phoc.angle)
        rotating = false
    }
    onWidthChanged: if (outside) watchTurn()
    onHeightChanged: if (outside) watchTurn()
    // phoc may have refused, and a square screen has only one shape.
    Timer {
        id: turnTimeout
        interval: 2000
        onTriggered: root.finishTurn()
    }
    // Android's window has one size, for the upright screen.
    onAndroidInFrontChanged: {
        if (!outside)
            return
        if (androidInFront) {
            resetRotation()
        } else {
            sensorPending = true
            Qt.callLater(followSensor)
        }
    }
    function followSensor() {
        if (!sensorPending || rotationBlocked || !orientationSensor)
            return
        sensorPending = false
        turnTo(orientationSensor.angle)
    }
    onRotationBlockedChanged: Qt.callLater(followSensor)
    onOrientationSensorChanged: {
        sensorPending = true
        Qt.callLater(followSensor)
    }
    Connections {
        target: root.orientationSensor
        ignoreUnknownSignals: true
        function onAngleChanged() {
            root.sensorPending = true
            root.followSensor()
        }
    }
    function setRotation(angle) {
        if (rotationAngle === angle)
            return
        quickMenu.dismiss()
        edgeNavigation.close()
        appMenu.close()
        movableAppId = ""
        rotationAngle = angle
        snapAnimation.stop()
        drawerSheet.y = drawerSheet.open ? drawerSheet.openY : drawerSheet.closedY
    }
    function resetRotation() {
        if (outside) {
            if (rotating || rotationAngle !== 0)
                turnOutside(0)
            return
        }
        rotateAnimation.stop()
        rotating = false
        foldAmount = 1
        setRotation(0)
    }
    readonly property var qaLaunchTargetIds: ["com.openwave.ocean", "com.openwave.photos"]
    readonly property int qaLaunchTargetCount: qaLaunchTargetIds.filter(
        appId => installedApps.indexOf(appId) >= 0).length
    readonly property bool qaDrawerReady: drawerSheet.open && drawerSheet.progress > 0.999
        && !drawerSheet.dragging && !snapAnimation.running && drawerSheet.enabled
        && !appGrid.moving && !loadingView.active && !root.transitionBusy
    property var dropletInput: null
    property var dropletBridge: null
    property real appPan: 0
    readonly property var dropletSurface: dropletInput && dropletInput.open && applicationVisible
        && foregroundSurface && dropletInput.field === foregroundSurface ? foregroundSurface : null
    onReduceMotionChanged: {
        publishKeyboardAccent()
        if (outside) phoc.setAnimations(!reduceMotion)
    }
    function publishKeyboardAccent() {
        const accent = Applets.Appearance.accent
        inputMethodServer.publishState(accent.hslHue, accent.hslSaturation, oceanScreen.width, oceanScreen.height,
            reduceMotion)
    }

    function updateAppPan() {
        let pan = 0
        const item = dropletSurface
        if (item) {
            const cursor = dropletInput.cursor
            if (cursor.height > 0) {
                const bottom = item.mapToItem(applicationLayer, cursor.x, cursor.y + cursor.height).y
                const limit = applicationLayer.height - dropletLayer.keyboardHeight
                pan = Math.max(0, Math.min(dropletLayer.keyboardHeight, bottom + 24 - limit))
            }
        }
        appPan = pan
    }
    onDropletSurfaceChanged: updateAppPan()
    onSessionLockedChanged: {
        if (soundsReady) playSound(sessionLocked ? "ui/lock" : "ui/unlock")
        if (sessionLocked) {
            dropletLayer.dismiss()
            resetRotation()
        } else {
            screenOff = false
            sensorPending = true
            Qt.callLater(followSensor)
        }
    }
    onApplicationVisibleChanged: if (!applicationVisible) dropletLayer.dismiss()
    Connections {
        target: root.dropletInput
        ignoreUnknownSignals: true
        function onCursorChanged() { root.updateAppPan() }
    }
    Connections {
        target: dropletLayer
        function onKeyboardHeightChanged() {
            root.updateAppPan()
            root.reportAndroidCover()
        }
    }

    property var appController: null
    property string waylandSocket: "wayland-0"
    onAppControllerChanged: if (appController) {
        appController.setDockSlots(appGrid.dockSlots)
        appController.setAppsOnScreen(appsOnScreen)
    }
    property var lockController: null
    property var callController: null
    property var powerController: null
    property var panelPermission: null
    property var closedPanels: ({})
    readonly property string frontAppId: applicationVisible && foregroundSurface
        ? foregroundSurface.appId || foregroundSurface.launchedAppId || "" : ""
    onFrontAppIdChanged: if (frontAppId !== "") delete closedPanels[frontAppId]
    // What the user sees or is about to see. All other applications sleep after a moment.
    readonly property var appsOnScreen: sessionLocked || screenOff ? []
        : [frontAppId, loadingView.active ? loadingView.appId : "", recentTransition.active ? recentTransition.appId : ""]
            .concat(layerShell.panels.map(panel => panel.owner))
    onAppsOnScreenChanged: {
        if (outside) phoc.keepClipboard()
        if (appController) appController.setAppsOnScreen(appsOnScreen)
    }
    property var phoneKeys: null
    property var screenshots: null
    property var playbackVolume: null
    property var systemSounds: null
    property var ringer: null
    property bool soundsReady: false
    // Holding the key after it quieted the ringing must not turn the volume down as well.
    property bool volumeKeySilenced: false
    property string soundedPrompt: ""
    property bool screenOff: false
    property var uninstallController: null
    property string movableAppId: ""
    property var quickMenuBackend: null
    readonly property string ethernetState: quickMenuBackend ? quickMenuBackend.ethernetState : ""
    readonly property bool ethernetShown: {
        if (ethernetState !== "Connected" && ethernetState !== "Connecting")
            return false
        const wifiUp = quickMenuBackend ? quickMenuBackend.wifiConnected : false
        const primary = quickMenuBackend ? quickMenuBackend.primaryConnection : ""
        return primary === "ethernet" || !wifiUp
    }
    readonly property bool mobileDataShown: !ethernetShown && !!quickMenuBackend
        && quickMenuBackend.primaryConnection === "cellular"
    property string pendingAppearanceName: ""
    property string queuedAppearanceId: ""
    property bool appearanceHasWallpaper: false
    property var portalBackend: null
    property var promptBackend: null
    property var portalFilesBackend: null
    property var timeBackend: null
    property list<string> installedApps: appController ? appController.installedApps : []
    readonly property var favoriteApps: appController ? appController.favoriteApps : []
    readonly property var unpinnedApps: appController ? appController.unpinnedApps : []
    readonly property var drawerApps: {
        const list = []
        for (let index = 0; index < favoriteApps.length; ++index)
            list.push(favoriteApps[index])
        for (let index = 0; index < unpinnedApps.length; ++index)
            list.push(unpinnedApps[index])
        return list
    }
    property bool resumeDrawer: false
    property string startupError: ""
    property string currentTime: Qt.formatTime(new Date(), "h:mm AP")
    property string currentWeekday: Qt.formatDate(new Date(), "dddd")
    property string currentLongDate: Qt.formatDate(new Date(), "MMMM d, yyyy")
    property var foregroundSurface: null
    property var launchSourceSurface: null
    property var appSurfaces: ({})
    property var appCovers: ({})
    property bool applicationVisible: false
    property bool transitionBusy: false
    property var exitingSurface: null
    property string exitingAppId: ""
    property real exitProgress: 0
    property rect exitTarget: Qt.rect(0, 0, 0, 0)
    property bool exitCardRevealed: false
    readonly property real exitFadeStart: reduceMotion ? 0 : 0.55
    readonly property real exitOpacity: 1 - Math.max(0, Math.min(1, (exitProgress - exitFadeStart) / (1 - exitFadeStart)))
    property real dismissalGlow: 0
    property var androidItem: null
    property string androidSwitchPending: ""
    property var androidRevealItem: null
    property var androidRevealAfter: null
    property bool androidRevealBypass: false
    property var leavingCards: ({})
    property var earlyWindow: null
    property string pendingVisualLaunch: ""
    property string deferredLockedAppId: ""
    readonly property bool sessionLocked: lockController ? lockController.locked : false
    readonly property var appArtwork: appController ? appController.appArtwork : ({})
    readonly property bool reduceMotion: appController ? appController.reduceMotion : false
    readonly property bool appLoading: loadingView.active
    readonly property bool promptModal: systemPrompt.visible || powerMenu.open
        || powerPrompt.visible || (powerController && powerController.request.id !== undefined)
        || uninstallPrompt.visible || (uninstallController && uninstallController.request.id !== undefined)
        || (promptBackend && promptBackend.request.id !== undefined)
    readonly property var displayedPromptRequest: systemPrompt.shownRequest.id
        ? systemPrompt.shownRequest : promptBackend ? promptBackend.request : ({})
    readonly property var promptOwnerSurface: {
        const request = displayedPromptRequest
        const item = appSurfaces[request.applicationId]
        return item && item.surface && item.surface.client.processId === request.ownerPid ? item : null
    }
    function presentPromptOwner() {
        const request = promptBackend ? promptBackend.request : ({})
        if (!request.id || !request.applicationId) return
        if (systemPrompt.visible && systemPrompt.shownRequest.id !== request.id) return
        const item = appSurfaces[request.applicationId]
        if (item && item.surface && item.surface.hasContent && item.surface.client.processId === request.ownerPid
            && (!applicationVisible || foregroundSurface !== item) && !transitionBusy && !appLoading)
            presentApplication(item)
    }
    onAppSurfacesChanged: presentPromptOwner()
    onTransitionBusyChanged: { presentPromptOwner(); Qt.callLater(root.presentPendingLaunch) }
    onAppLoadingChanged: { presentPromptOwner(); Qt.callLater(root.presentPendingLaunch) }
    function presentPendingLaunch() {
        if (!pendingVisualLaunch || sessionLocked || appLoading || transitionBusy) return
        const appId = pendingVisualLaunch
        pendingVisualLaunch = ""
        if (appController && appController.isWindowless(appId)) {
            console.info("Ocean launching windowless " + appId)
            appController.launchWindowless(appId)
            return
        }
        const artwork = appArtwork[appId]
        noticeTimer.stop()
        appNotice.visible = false
        if (quickMenu.progress > 0) quickMenu.settle(false)
        launchSourceSurface = foregroundSurface
        console.info("Ocean crossfading to the loading screen for " + appId)
        loadingView.startCrossfade(appId, artwork ? artwork[0] : appId, artwork ? artwork[1] : "")
        if (appController) appController.launchExternalApp(appId)
    }
    Connections {
        target: root.promptBackend
        function onChanged() {
            const request = root.promptBackend.request
            if (!request.id) return
            if (quickMenu.progress > 0) quickMenu.settle(false)
            // A question from the app in front was asked for. Any other needs to be noticed.
            if (request.id !== root.soundedPrompt) {
                root.soundedPrompt = request.id
                if (!root.applicationVisible || !root.promptOwnerSurface
                        || root.promptOwnerSurface !== root.foregroundSurface)
                    root.playSound("notification/Default")
            }
            root.presentPromptOwner()
        }
    }
    function playSound(sound) {
        if (systemSounds)
            systemSounds.play(sound)
    }
    // The volume is set a moment after the key press. The tick has to be at the new volume.
    Timer {
        id: volumeTick
        interval: 150
        onTriggered: root.playSound("ui/volume")
    }
    readonly property bool androidInFront: applicationVisible && !sessionLocked && foregroundSurface !== null
        && foregroundSurface.androidWindow === true
    // The keyboard writes through phoc, except into Android's window: Android has its own way in.
    readonly property bool phocTypes: outside && !androidInFront

    function applyAndroidKeyboard(shown, numeric, secret) {
        if (!dropletInput || !dropletInput.setRemoteField)
            return
        dropletInput.setRemoteField(shown && androidInFront && !promptModal, numeric, secret)
        reportAndroidCover()
    }

    function reportAndroidCover() {
        const item = foregroundSurface
        if (!appController || !dropletInput || !dropletInput.remote || !androidInFront)
            return
        const height = item.height * item.uiScale
        if (height <= 0 || dropletLayer.keyboardHeight <= 0)
            return
        const permille = Math.round(1000 * dropletLayer.keyboardHeight / height)
        appController.sendAndroidInput("cover", String(Math.max(1, Math.min(999, permille))))
    }

    function androidKeyName(key) {
        const names = {}
        names[Qt.Key_Return] = "enter"
        names[Qt.Key_Enter] = "enter"
        names[Qt.Key_Backspace] = "backspace"
        names[Qt.Key_Delete] = "delete"
        names[Qt.Key_Tab] = "tab"
        names[Qt.Key_Escape] = "escape"
        names[Qt.Key_Left] = "left"
        names[Qt.Key_Right] = "right"
        names[Qt.Key_Up] = "up"
        names[Qt.Key_Down] = "down"
        names[Qt.Key_Home] = "home"
        names[Qt.Key_End] = "end"
        return names[key] || ""
    }

    Connections {
        target: root.appController
        ignoreUnknownSignals: true
        function onAndroidInputChanged(shown, numeric, secret) { root.applyAndroidKeyboard(shown, numeric, secret) }
        function onAndroidBackHome() {
            if (root.androidInFront)
                root.appController.Back_Home()
        }
        function onBackHomeRequested() {
            if (root.applicationVisible)
                root.goHome()
        }
    }

    Connections {
        target: root.dropletInput
        ignoreUnknownSignals: true
        function onRemoteCommit(text) {
            if (root.phocTypes) root.phoc.commitText(text)
            else root.appController.sendAndroidInput("commit", text)
        }
        function onRemotePreedit(text) {
            if (root.phocTypes) root.phoc.preeditText(text)
            else root.appController.sendAndroidInput("preedit", text)
        }
        function onRemoteDelete(before, after) {
            if (root.phocTypes) root.phoc.deleteText(before, after)
            else root.appController.sendAndroidInput("delete", before + "," + after)
        }
        function onRemoteKey(key) {
            if (root.phocTypes) {
                root.phoc.pressKey(key)
                return
            }
            const name = root.androidKeyName(key)
            if (name)
                root.appController.sendAndroidInput("key", name)
        }
        function onRemoteDismissed() { if (!root.phocTypes) root.appController.sendAndroidInput("hide", "") }
    }

    Connections {
        target: root.phoc
        function onWindowOpened(toplevel) { root.attachOutside(toplevel) }
        function onAngleChanged() {
            if (root.rotating) root.watchTurn()
            else root.setRotation(root.phoc.angle)
        }
        function onTextFieldChanged(active, numeric, secret, phone) {
            if (root.dropletInput && root.phocTypes)
                root.dropletInput.setRemoteField(active && root.liveWindow !== null && !root.promptModal, numeric, secret, phone)
        }
    }

    // Ocean has the whole screen, and not only its handles over an application.
    readonly property bool covering: !liveWindow || sessionLocked || screenOff || promptModal || transitionBusy
        || appLoading || recentTransition.active || quickMenu.progress > 0 || edgeNavigation.open
        || edgeNavigation.progress > 0 || portalFileChooser.phase !== "hidden" || callLayer.covering || appMenu.visible
    // The quick menu and the back menu leave the application its keys, and with them its on-screen keyboard.
    readonly property bool wantsKeys: !liveWindow || sessionLocked || promptModal || appLoading
        || portalFileChooser.phase !== "hidden" || callLayer.covering
    readonly property var touchAreas: {
        if (!outside || covering || contentScale <= 0)
            return []
        const list = [Qt.rect(oceanScreen.width - edgeNavigation.edgeWidth, 0, edgeNavigation.edgeWidth, oceanScreen.height)]
        const handle = quickMenuHandleLayer.children.length > 0 ? quickMenuHandleLayer.children[0] : null
        if (handle && handle.visible)
            list.push(Qt.rect(handle.x, handle.y, handle.width, handle.height))
        if (dropletLayer.coverage > 0)
            list.push(Qt.rect(0, oceanScreen.height - dropletLayer.coverage, oceanScreen.width, dropletLayer.coverage))
        if (callLayer.present && callLayer.minimised)
            list.push(callLayer.miniItem.mapToItem(oceanScreen, 0, 0, callLayer.miniItem.width, callLayer.miniItem.height))
        return list
    }
    function reach() {
        if (!outside) return
        phoc.setTouchAreas(covering, touchAreas.map(area => oceanScreen.mapToItem(null, area)))
        phoc.setKeyboardFocus(wantsKeys)
    }
    onCoveringChanged: if (outside) Qt.callLater(reach)
    onWantsKeysChanged: if (outside) Qt.callLater(reach)
    onTouchAreasChanged: if (outside) Qt.callLater(reach)

    // Room for the status bar and the keyboard.
    property int reservedTop: 0
    readonly property int reservedBottom: phocTypes && liveWindow && dropletInput && dropletInput.remote && dropletLayer.wanted
        ? Math.round(dropletLayer.keyboardHeight * contentScale) : 0
    onReservedTopChanged: reserveRoom()
    onReservedBottomChanged: reserveRoom()
    function reserveRoom() {
        if (outside && !roomHold.running)
            phoc.reserve(reservedTop, reservedBottom)
    }
    // The window keeps its size until its picture has been taken, even though the keyboard is going already.
    Timer {
        id: roomHold
        interval: 300
        onRunningChanged: root.reserveRoom()
    }

    readonly property bool backdropWanted: outside && liveWindow !== null && (quickMenu.progress > 0
        || edgeNavigation.progress > 0 || promptModal || portalFileChooser.phase !== "hidden" || callLayer.covering)
    onBackdropWantedChanged: {
        const item = liveWindow
        if (!backdropWanted) return
        appPictureStill.y = item.topInset
        // It is only seen blurred.
        item.takePicture(width / 2, image => { appPictureStill.image = image })
    }

    onForegroundSurfaceChanged: {
        edgeNavigation.close()
        dropletLayer.dismiss()
        if (foregroundSurface && foregroundSurface.watchTextInput) foregroundSurface.watchTextInput()
        const request = promptBackend ? promptBackend.request : ({})
        if (systemPrompt.visible && request.id === systemPrompt.shownRequest.id && request.ownerPid
            && foregroundSurface && foregroundSurface.surface
            && foregroundSurface.surface.client.processId !== request.ownerPid)
            promptBackend.respond(request.id, "cancelled", "")
    }
    signal appLaunchRequested(string appId)
    signal appLaunchCancelled(string appId)
    onAppLaunchRequested: appId => {
        if (root.sessionLocked) {
            root.pendingVisualLaunch = appId
            return
        }
        if (appController) appController.launch(appId)
    }
    onAppLaunchCancelled: appId => {
        if (appController) appController.cancelExternalLaunch(appId)
    }
    Connections {
        target: root.appController
        function onExternalLaunchRequested(appId) {
            root.pendingVisualLaunch = appId
            root.presentPendingLaunch()
        }
        function onLaunchFinished(appId, errorMessage) {
            if (root.androidSwitchPending === appId) root.androidSwitchPending = ""
            if (errorMessage && root.appController.isWindowless(appId)) {
                appNotice.message = errorMessage
                appNotice.visible = true
                noticeTimer.restart()
            }
            if (errorMessage && root.pendingVisualLaunch === appId) {
                root.pendingVisualLaunch = ""
                root.appController.cancelExternalLaunch(appId)
            }
            root.finishAppLaunch(appId, errorMessage)
        }
        function onAndroidAppStopped(appId) {
            root.retireAndroidWindow(appId)
        }
        function onRunningAppsChanged() {
            Qt.callLater(root.syncAndroidCards)
        }
        function onAppProcessExited(appId) {
            console.info("Ocean sees that " + appId + " has ended")
        }
        function onTerminationFailed(appId, message) {
            delete root.leavingCards[appId]
            root.dismissalGlow = 0
            if (root.recentIndex(appId) < 0 && root.appSurfaces[appId])
                root.addRecentCard(appId, "", true)
            appNotice.message = message
            appNotice.visible = true
            noticeTimer.restart()
        }
        function onShowExistingApp(appId) {
            if (root.sessionLocked) {
                root.deferredLockedAppId = appId
                return
            }
            const item = root.appSurfaces[appId]
            if (item) {
                console.info("Ocean resuming the existing " + appId + " surface")
                if (loadingView.crossfade && loadingView.appId === appId) {
                    root.presentApplication(item)
                } else if (root.recentIndex(appId) >= 0) {
                    loadingView.reset()
                    root.startRecentEntry(appId, null)
                } else if (!(loadingView.popping && loadingView.appId === appId)) {
                    root.presentOrPop(appId, item)
                }
            }
        }
        function onApplicationDetailsReady() {
            root.openSettingsForDetails()
        }
    }
    Timer {
        id: appearanceNoticeTimer
        interval: 380
        onTriggered: root.showAppearanceNotice()
    }
    Connections {
        target: AppearanceApplier
        function onBusyChanged() { root.flushQueuedAppearance() }
        function onApplied(id) {
            console.info("Ocean appearance wallpaper saved id=" + id)
            Wallpaper.refresh()
            if (root.pendingAppearanceName !== "" && root.appearanceHasWallpaper) {
                appearanceNoticeTimer.interval = 900
                appearanceNoticeTimer.restart()
            }
        }
        function onFailed(id, message) {
            console.warn("Ocean appearance wallpaper failed id=" + id + ": " + message)
            if (root.pendingAppearanceName !== "") {
                appearanceNoticeTimer.interval = 380
                appearanceNoticeTimer.restart()
            }
        }
    }
    Timer {
        id: androidSwitchTimer
        interval: 10000
        onTriggered: root.androidSwitchPending = ""
    }
    Timer {
        id: androidCoverTimer
        interval: 3000
        repeat: true
        running: root.androidItem !== null && root.foregroundSurface === root.androidItem
                 && root.applicationVisible && !root.transitionBusy
        onTriggered: root.captureAndroidCover()
    }
    Timer {
        id: androidRevealTimer
        interval: 5000
        onTriggered: {
            if (!root.androidRevealItem) return
            console.info("Ocean revealing " + root.androidRevealItem.appId + " without Android's confirmation")
            root.revealAndroidWindow(true)
        }
    }
    Connections {
        target: root.appController
        function onAndroidForegroundChanged() {
            if (root.androidRevealItem && root.appController.androidForeground === root.androidRevealItem.appId) {
                console.info("Ocean revealing " + root.androidRevealItem.appId + " now that Android shows it")
                root.revealAndroidWindow(false)
            }
            root.followAndroidForeground()
        }
    }
    Connections {
        target: root.quickMenuBackend
        function onOperationFailed(message) {
            appNotice.message = message
            appNotice.visible = true
            noticeTimer.restart()
        }
    }
    Connections {
        target: root.powerController
        function onErrorOccurred(message) {
            powerMenu.reset()
            root.restoreInputFocus()
            appNotice.message = message
            appNotice.visible = true
            noticeTimer.restart()
        }
    }
    Connections {
        target: root.uninstallController
        function onErrorOccurred(message) {
            appNotice.message = message
            appNotice.visible = true
            noticeTimer.restart()
        }
    }
    Timer { id: movableTimer; interval: 12000; onTriggered: root.movableAppId = "" }
    onMovableAppIdChanged: if (movableAppId) movableTimer.restart(); else movableTimer.stop()
    function showAppMenu(icon) {
        if (!appController || sessionLocked || promptModal) return
        const topLeft = icon.mapToItem(appMenu, 0, 0)
        appMenu.show(icon.appId, appController.canUninstall(icon.appId),
                     Qt.rect(topLeft.x, topLeft.y, icon.width, icon.height))
    }
    function requestUninstall(appId) {
        if (!uninstallController || !appController) return
        const art = appArtwork[appId]
        uninstallController.ask(appId, art ? art[0] : appId)
    }
    function showAppDetails(appId) {
        if (appController) appController.showApplicationDetails(appId)
    }
    function startMovingApp(appId) {
        if (!drawerSheet.open) drawerSheet.openDrawer()
        movableAppId = appId
    }
    function showNotice(message) {
        appNotice.message = message
        appNotice.visible = true
        noticeTimer.restart()
    }
    function requestPanel(panel, processId) {
        const appId = appController ? appController.appIdForProcess(processId) : ""
        if (!appId || (closedPanels[appId] && appId !== frontAppId)) {
            panel.refuse()
            return
        }
        delete closedPanels[appId]
        panelPermission.check(appId, panel, appController.uiScale(appId))
    }

    function makeRoomForCall() {
        dropletLayer.dismiss()
        appMenu.close()
        edgeNavigation.close()
        if (quickMenu.progress > 0)
            quickMenu.settle(false)
    }
    function restoreInputFocus() {
        if (callLayer.covering)
            callLayer.forceActiveFocus()
        else if (sessionLocked)
            lockScreen.forceActiveFocus()
        else if (applicationVisible && foregroundSurface)
            foregroundSurface.forceActiveFocus()
    }
    // The first press of a side button quiets a ringing phone and does nothing else.
    function silenceRinger() {
        if (!ringer || !ringer.ringing)
            return false
        ringer.silence()
        return true
    }
    function pressPowerKey() {
        if (powerMenu.committed || silenceRinger())
            return
        if (powerMenu.open) {
            powerMenu.close()
            return
        }
        if (screenOff) {
            screenOff = false
            lockScreen.forceActiveFocus()
            return
        }
        volumePanel.hide()
        lockSession()
        screenOff = sessionLocked
    }
    function holdPowerKey() {
        if (powerMenu.open)
            return
        screenOff = false
        volumePanel.hide()
        dropletLayer.dismiss()
        appMenu.close()
        edgeNavigation.close()
        if (quickMenu.progress > 0)
            quickMenu.settle(false)
        powerMenu.show()
    }
    function pressVolumeKey(direction, repeated) {
        if (!repeated)
            volumeKeySilenced = silenceRinger()
        if (volumeKeySilenced)
            return
        if (powerMenu.open) {
            if (!repeated)
                powerMenu.step(direction < 0 ? 1 : -1)
            return
        }
        if (screenOff) {
            if (playbackVolume)
                playbackVolume.adjust(direction * 10)
            return
        }
        if (!quickMenuBackend)
            return
        quickMenuBackend.setVolume(quickMenuBackend.volume + direction * 10)
        volumePanel.show()
        volumeTick.restart()
    }
    function takeScreenshot() {
        if (screenOff || !screenshots)
            return
        volumePanel.hide()
        if (outside) phoc.takeScreenshot(image => screenshots.save(image))
        else screenshots.capture(root, rotationAngle)
        playSound("ui/screenshot")
    }
    function choosePowerAction(action) {
        if (action === "lock") {
            powerMenu.reset()
            lockSession()
            restoreInputFocus()
        } else if (powerController && !powerController.busy) {
            powerController.perform(action)
        } else {
            powerMenu.reset()
            restoreInputFocus()
        }
    }
    Connections {
        target: root.phoneKeys
        function onPowerShortPressed() { root.pressPowerKey() }
        function onPowerLongPressed() { root.holdPowerKey() }
        function onVolumePressed(direction, repeated) { root.pressVolumeKey(direction, repeated) }
        function onScreenshotRequested() { root.takeScreenshot() }
    }
    Connections {
        target: root.screenshots
        function onSaved() { root.showNotice(qsTr("Screenshot saved")) }
        function onFailed() { root.showNotice(qsTr("Could not save the screenshot")) }
    }
    Timer {
        interval: 10000
        running: root.sessionLocked
        repeat: true
        triggeredOnStart: true
        onTriggered: Applets.System.refreshBattery()
    }
    function requestPower(action) {
        if (!powerController || sessionLocked || promptModal || powerController.busy) return
        quickMenu.settle(false)
        edgeNavigation.close()
        powerController.ask(action)
    }
    Component.onCompleted: {
        soundsReady = true
        if (outside) {
            rotationAngle = phoc.angle
            phoc.setAnimations(!reduceMotion)
            for (const toplevel of phoc.windows())
                attachOutside(toplevel)
        }
        if (qaGraphicsDiagnostics)
            console.info("OCEAN_QA root-created size=" + width + "x" + height
                         + " scale=" + contentScale + " visible=" + visible
                         + " apps=" + installedApps.length
                         + " favorites=" + favoriteApps.length
                         + " unpinned=" + unpinnedApps.length
                         + " wallpaper=" + Wallpaper.source)
        if (resumeDrawer) {
            drawerSheet.open = true
            drawerSheet.y = drawerSheet.openY
        }
        if (startupError) {
            appNotice.message = startupError
            appNotice.visible = true
            noticeTimer.restart()
        }
    }
    onInstalledAppsChanged: if (qaGraphicsDiagnostics)
        console.info("OCEAN_QA qml-apps=" + installedApps.length)
    onFavoriteAppsChanged: if (qaGraphicsDiagnostics)
        console.info("OCEAN_QA qml-favorites=" + favoriteApps.length)
    onUnpinnedAppsChanged: if (qaGraphicsDiagnostics)
        console.info("OCEAN_QA qml-unpinned=" + unpinnedApps.length)

    width: 768
    height: 1366
    title: "Ocean Launcher"
    font.family: regularFont.name

    FontLoader {
        id: regularFont
        source: "assets/fonts/Inter-Regular.otf"
    }

    FontLoader {
        id: lightFont
        source: "assets/fonts/Inter-Light.otf"
    }

    // phoc has to know this window's place before it is shown.
    visible: !outside
    color: outside ? "transparent" : "black"

    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: {
            const now = new Date()
            root.currentTime = Qt.formatTime(now, "h:mm AP")
            root.currentWeekday = Qt.formatDate(now, "dddd")
            root.currentLongDate = Qt.formatDate(now, "MMMM d, yyyy")
        }
    }
    Connections {
        target: root.timeBackend
        function onChanged() {
            const now = new Date()
            root.currentTime = Qt.formatTime(now, "h:mm AP")
            root.currentWeekday = Qt.formatDate(now, "dddd")
            root.currentLongDate = Qt.formatDate(now, "MMMM d, yyyy")
        }
    }

    function lockSession() {
        appMenu.close()
        movableAppId = ""
        if (uninstallController && uninstallController.request.id)
            uninstallController.respond(uninstallController.request.id, "cancelled", "")
        if (powerController && powerController.request.id)
            powerController.respond(powerController.request.id, "cancelled", "")
        if (portalFileChooser.phase !== "hidden" && portalBackend)
            portalBackend.cancel()
        if (systemPrompt.visible)
            systemPrompt.respond("cancelled")
        else if (promptBackend && promptBackend.request.id)
            promptBackend.respond(promptBackend.request.id, "cancelled", "")
        if (!lockController || !lockController.requestLock())
            return
        if (quickMenu.progress > 0) quickMenu.settle(false)
        edgeNavigation.close()
        drawerSheet.closeDrawer()
        lockScreen.forceActiveFocus()
    }

    Connections {
        target: root.lockController
        function onStateChanged() {
            if (root.sessionLocked) {
                quickMenu.settle(false)
                edgeNavigation.close()
                drawerSheet.closeDrawer()
                lockScreen.forceActiveFocus()
            } else if (root.deferredLockedAppId) {
                const appId = root.deferredLockedAppId
                root.deferredLockedAppId = ""
                const item = root.appSurfaces[appId]
                if (item) root.presentApplication(item)
            } else if (root.applicationVisible && root.foregroundSurface) {
                root.foregroundSurface.forceActiveFocus()
            }
            if (!root.sessionLocked)
                Qt.callLater(root.presentPendingLaunch)
        }
        function onPersistenceError(message) { root.showNotice(message) }
    }

    function goHome() {
        if (androidRevealItem && !sessionLocked && !promptModal) {
            const after = androidRevealAfter
            clearAndroidReveal()
            if (after) after()
        }
        if (!sessionLocked)
            callLayer.minimise()
        if (sessionLocked || transitionBusy || promptModal)
            return
        dropletLayer.dismiss()
        if (quickMenu.open) {
            quickMenu.settle(false)
            return
        }
        console.info("Ocean showing Home")
        const item = applicationVisible ? foregroundSurface : null
        if (loadingView.handingOff) {
            const appId = loadingView.appId
            loadingView.reset()
            appLaunchCancelled(appId)
        } else {
            cancelAppLaunch()
        }
        if (item) {
            transitionBusy = true
            backgroundApplication(item, true)
        } else {
            applicationVisible = false
        }
        noticeTimer.stop()
        appNotice.visible = false
        drawerSheet.closeDrawer()
    }

    function navigateBack() {
        if (!sessionLocked && callLayer.covering) {
            callLayer.minimise()
            return
        }
        if (!sessionLocked && dropletLayer.dismiss()) return
        if (sessionLocked || transitionBusy || appLoading || promptModal || portalFileChooser.phase !== "hidden") return
        if (applicationVisible && foregroundSurface && foregroundSurface.surface
            && foregroundSurface.surface.hasContent) {
            if (outside) {
                phoc.pressKey(Qt.Key_Back)
                return
            }
            foregroundSurface.takeFocus(compositor.defaultSeat)
            compositor.defaultSeat.sendKeyEvent(Qt.Key_Back, true)
            compositor.defaultSeat.sendKeyEvent(Qt.Key_Back, false)
        } else if (drawerSheet.open) {
            drawerSheet.closeDrawer()
        }
    }

    function requestAppLaunch(app) {
        if (qaGraphicsDiagnostics) {
            console.info("OCEAN_QA launch-activation appId=" + app.appId
                + " drawerOpen=" + drawerSheet.open
                + " view=" + (drawerSheet.open ? "drawer" : "home")
                + " catalogCount=" + installedApps.length)
        }
        if (sessionLocked || loadingView.active || transitionBusy || quickMenu.progress > 0)
            return
        if (installedApps.indexOf(app.appId) < 0) {
            showAppNotice(app.title)
            return
        }
        noticeTimer.stop()
        appNotice.visible = false
        snapAnimation.stop()
        if (appController && appController.isWindowless(app.appId)) {
            console.info("Ocean launching windowless " + app.appId)
            appController.launchWindowless(app.appId)
            return
        }
        const target = appController ? appController.launchTarget(app.appId) : ""
        if (target !== "") {
            if (installedApps.indexOf(target) < 0) {
                showAppNotice(app.title)
                return
            }
            appController.prepareLaunchAlias(target, app.appId)
            if (appSurfaces[target] && recentIndex(target) >= 0) {
                appController.launch(target)
                startRecentEntry(target, app.imageItem)
                return
            }
            loadingView.start(app, drawerChevron)
            loadingView.appId = target
            appLaunchRequested(target)
            return
        }
        if (appSurfaces[app.appId] && recentIndex(app.appId) >= 0) {
            startRecentEntry(app.appId, app.imageItem)
            return
        }
        // The app starts while its icon still moves into place.
        loadingView.start(app, drawerChevron)
        appLaunchRequested(app.appId)
    }

    function cancelAppLaunch() {
        if (!loadingView.active)
            return
        if (loadingView.handingOff && foregroundSurface) {
            foregroundSurface.visible = false
            applicationVisible = false
        }
        const appId = loadingView.appId
        const early = earlyWindow
        loadingView.reset()
        appLaunchCancelled(appId)
        if (early && recentIndex(appId) < 0)
            addRecentCard(appId, "", true)
        restoreLaunchSource()
    }

    function restoreLaunchSource() {
        const source = launchSourceSurface
        launchSourceSurface = null
        if (source && appSurfaces[source.appId] === source && foregroundSurface !== source)
            presentApplication(source)
    }

    function finishAppLaunch(appId, errorMessage) {
        if (!loadingView.active || loadingView.appId !== appId)
            return
        loadingView.reset()
        if (appController) appController.cancelExternalLaunch(appId)
        restoreLaunchSource()
        if (errorMessage) {
            appNotice.message = errorMessage
            appNotice.visible = true
            noticeTimer.restart()
        }
    }

    function showAppNotice(title) {
        appNotice.message = title + " is not installed yet"
        appNotice.visible = true
        noticeTimer.restart()
    }

    function clearAndroidReveal() {
        androidRevealItem = null
        androidRevealAfter = null
        androidRevealTimer.stop()
    }

    function revealAndroidWindow(bypass) {
        const item = androidRevealItem
        const after = androidRevealAfter
        clearAndroidReveal()
        if (!item || !item.surface) return
        androidRevealBypass = bypass
        presentApplication(item)
        androidRevealBypass = false
        if (after) after()
    }

    function presentApplication(item) {
        if (sessionLocked) {
            deferredLockedAppId = item.appId
            item.visible = false
            return false
        }
        // The window can be there before the loading screen covers everything. It waits for that moment.
        if (loadingView.opening && loadingView.appId === item.appId) {
            earlyWindow = item
            return true
        }
        if (item.androidWindow && !androidRevealBypass && appController && appController.androidForegroundKnown
                && item.appId && appController.androidForeground !== item.appId) {
            if (androidRevealItem !== item)
                console.info("Ocean waiting for Android to show " + item.appId)
            androidRevealItem = item
            androidRevealTimer.restart()
            return false
        }
        if (androidRevealItem === item) clearAndroidReveal()
        if (quickMenu.progress > 0)
            quickMenu.settle(false)
        if (foregroundSurface && foregroundSurface !== item)
            backgroundApplication(foregroundSurface, false)
        item.captureGeneration++
        removeRecentCard(item.appId)
        foregroundSurface = item
        item.y = 0
        item.visible = true
        applicationVisible = true
        if (outside) {
            reservedTop = Math.round(item.topInset * contentScale)
            item.reveal()
        }
        item.forceActiveFocus()
        if (qaGraphicsDiagnostics)
            console.info("OCEAN_QA surface-present appId=" + item.appId
                + " pid=" + (item.surface && item.surface.client ? item.surface.client.processId : 0)
                + " activeFocus=" + item.activeFocus)
        launchSourceSurface = null
        if (loadingView.crossfade)
            console.info("Ocean crossfading from loading to " + item.appId)
        loadingView.beginHandoff()
        return true
    }

    function launchIconFor(appId) {
        const index = appGrid.apps.indexOf(appId)
        const icon = index >= 0 ? appGrid.itemAt(index) : null
        return !applicationVisible && icon && icon.visible && icon.reveal > 0.5 && icon.width > 0 ? icon : null
    }

    function popApplication(appId, launchOnReady) {
        if (sessionLocked || loadingView.active || transitionBusy
            || quickMenu.progress > 0 || promptModal || !appId)
            return false
        const artwork = appArtwork[appId]
        const icon = launchIconFor(appId)
        noticeTimer.stop()
        appNotice.visible = false
        snapAnimation.stop()
        launchSourceSurface = foregroundSurface
        loadingView.launchOnReady = launchOnReady
        console.info("Ocean popping " + appId + (launchOnReady ? " and launching it" : " for a background launch")
            + (icon ? " from its icon" : " from the centre"))
        if (icon) loadingView.start(icon, drawerChevron)
        else loadingView.startPop(appId, artwork ? artwork[0] : appId, artwork ? artwork[1] : "")
        if (launchOnReady) appLaunchRequested(appId)
        else popGuard.restart()
        return true
    }

    function presentPoppedApplication(appId) {
        const item = appSurfaces[appId]
        if (item && item.surface && item.surface.hasContent)
            presentApplication(item)
    }

    function presentOrPop(appId, item) {
        if (applicationVisible && foregroundSurface === item) {
            presentApplication(item)
            return
        }
        if (!popApplication(appId, false))
            presentApplication(item)
    }

    function presentFirstFrame(item) {
        if (!item.appId || !popApplication(item.appId, false))
            presentApplication(item)
    }

    function showAppearanceNotice() {
        if (pendingAppearanceName === "")
            return
        const name = pendingAppearanceName
        pendingAppearanceName = ""
        appearanceNoticeTimer.stop()
        console.info("Ocean appearance notice shown name=" + name)
        appearanceNotice.show(name)
    }

    function wallpaperCrossfadeStarted() {
        console.info("Ocean wallpaper crossfade started")
        showAppearanceNotice()
    }

    function flushQueuedAppearance() {
        if (queuedAppearanceId === "" || AppearanceApplier.busy)
            return
        const id = queuedAppearanceId
        queuedAppearanceId = ""
        AppearanceApplier.apply(id)
    }

    function appearanceApplied(id, name, wallpaper) {
        console.info("Ocean appearance applied id=" + id + " wallpaper=" + wallpaper)
        pendingAppearanceName = name
        appearanceHasWallpaper = wallpaper.toString() !== ""
        appearanceNoticeTimer.interval = appearanceHasWallpaper ? 3000 : 380
        appearanceNoticeTimer.restart()
        queuedAppearanceId = id
        flushQueuedAppearance()
    }

    function openSettingsForDetails() {
        const appId = "com.openwave.settings"
        if (!appController) return
        if (appSurfaces[appId] && recentIndex(appId) >= 0) {
            appController.launch(appId)
            return
        }
        if (!popApplication(appId, true))
            appController.launch(appId)
    }

    Timer {
        id: popGuard
        interval: 8000
        onTriggered: {
            if (!loadingView.active || !loadingView.popping || loadingView.handingOff)
                return
            const item = root.appSurfaces[loadingView.appId]
            if (item && item.surface && item.surface.hasContent)
                root.presentApplication(item)
            else
                root.cancelAppLaunch()
        }
    }

    function normalizedAppId(value) {
        if (value && value.startsWith("ocean-"))
            return value.slice(6)
        return value || ""
    }

    function attachOutside(toplevel) {
        console.info("Ocean sees a new window on phoc: " + toplevel.appId)
        const item = phocWindowComponent.createObject(applicationLayer, { "toplevel": toplevel, "visible": false })
        if (item) showOutside(item)
    }

    function showOutside(item) {
        if (!item.firstPresentationPending || !registerApplication(item))
            return
        item.firstPresentationPending = false
        console.info("Ocean presenting " + item.appId + " on phoc")
        presentFirstFrame(item)
    }

    // An application may have several windows, but has one card. The last one that is left takes over.
    function nextOutside(item) {
        for (const other of applicationLayer.children)
            if (other !== item && other.outside === true && other.appId === item.appId)
                return other
        return null
    }

    function registerApplication(item) {
        if (item.outside) {
            const id = appController ? appController.appIdForWindow(item.toplevel.appId, Object.keys(appSurfaces)) : ""
            if (!id) return false
            if (item.appId !== id) {
                if (item.androidWindow && appSurfaces[item.appId] === item)
                    delete appSurfaces[item.appId]
                item.identify(id)
                appSurfaces[id] = item
            }
            return true
        }
        if (!appController || !item.surface || !item.surface.client) return false
        let appId = appController.appIdForProcess(item.surface.client.processId)
        if (!appId && item.toplevel)
            appId = appController.androidAppIdForSurface(item.surface.client, item.toplevel.appId)
        if (!appId) {
            if (qaGraphicsDiagnostics)
                console.info("OCEAN_QA surface-unassociated pid=" + item.surface.client.processId
                    + " appIdHint=" + (item.toplevel ? item.toplevel.appId : "")
                    + " title=" + (item.toplevel ? item.toplevel.title : "")
                    + " hasContent=" + item.surface.hasContent)
            return false
        }
        if (item.appId === appId) return true
        if (item.appId && appSurfaces[item.appId] === item)
            delete appSurfaces[item.appId]
        item.appId = appId
        appSurfaces[appId] = item
        setCover(appId, coverServer.cover(item.surface))
        if (qaGraphicsDiagnostics)
            console.info("OCEAN_QA surface-associated appId=" + appId
                + " pid=" + item.surface.client.processId)
        return true
    }

    function setCover(appId, content) {
        const next = Object.assign({}, appCovers)
        if (content && Object.keys(content).length)
            next[appId] = content
        else
            delete next[appId]
        appCovers = next
    }

    function updateCover(surface) {
        for (const appId in appSurfaces) {
            if (appSurfaces[appId] && appSurfaces[appId].surface === surface)
                setCover(appId, coverServer.cover(surface))
        }
    }

    function adoptAndroidWindow(item) {
        androidItem = item
        const previous = item.appId
        if (!item.surface || !item.surface.hasContent || !registerApplication(item)) return
        if (item.firstPresentationPending) { item.showFirstFrame(); return }
        if (item.appId === previous) return
        console.info("Ocean's Android window now belongs to " + item.appId)
        if (foregroundSurface === item)
            removeRecentCard(item.appId)
        Qt.callLater(syncAndroidCards)
    }

    function followAndroidForeground() {
        if (!appController || !androidItem || !androidItem.appId)
            return
        const owner = appController.androidWindowOwner()
        if (!owner || owner === androidItem.appId)
            return
        console.info("Ocean's Android window follows Android from " + androidItem.appId + " to " + owner)
        adoptAndroidWindow(androidItem)
    }

    function captureAndroidCover() {
        const item = androidItem
        if (outside || !item || !item.appId || !item.surface || !item.surface.hasContent || !appController
                || foregroundSurface !== item || item.firstPresentationPending)
            return
        const appId = item.appId
        const path = appController.snapshotPath(appId)
        if (!path)
            return
        item.grabToImage(result => {
            if (!result || appSurfaces[appId] !== item || item.appId !== appId)
                return
            result.saveToFile(path)
        }, Qt.size(384, 683))
    }

    function syncAndroidCards() {
        if (!appController)
            return
        const running = appController.runningAndroidApps()
        for (let index = recentApps.count - 1; index >= 0; --index) {
            const id = recentApps.get(index).appId
            if (appController.isAndroidApp(id) && running.indexOf(id) < 0
                    && !leavingCards[id] && id !== exitingAppId)
                recentApps.remove(index)
        }
        if (!androidItem)
            return
        for (const id of running) {
            if (recentIndex(id) >= 0 || installedApps.indexOf(id) < 0)
                continue
            if (androidItem.appId === id && (foregroundSurface === androidItem || exitingSurface === androidItem))
                continue
            const artwork = appArtwork[id]
            recentApps.append({
                "appId": id,
                "title": artwork ? artwork[0] : id,
                "iconSource": artwork ? artwork[1] : "",
                "previewUrl": appController.snapshotUrl(id),
                "revealed": true
            })
        }
    }

    function recentIndex(appId) {
        for (let index = 0; index < recentApps.count; ++index) {
            if (recentApps.get(index).appId === appId)
                return index
        }
        return -1
    }

    function retireAndroidWindow(appId) {
        const item = appSurfaces[appId]
        if (item && androidRevealItem === item && androidRevealItem.appId === appId) clearAndroidReveal()
        removeRecentCard(appId)
        if (!item)
            return
        const others = appController ? appController.runningAndroidApps().filter(id => id !== appId) : []
        if (others.length > 0) {
            console.info("Ocean's Android window passes from stopped app " + appId + " to " + others[0])
            delete appSurfaces[appId]
            item.appId = others[0]
            appSurfaces[others[0]] = item
            if (foregroundSurface === item)
                removeRecentCard(others[0])
            Qt.callLater(syncAndroidCards)
            return
        }
        console.info("Ocean retiring the Android window of stopped app " + appId)
        if (loadingView.appId === appId)
            loadingView.reset()
        item.visible = false
        if (foregroundSurface === item) {
            foregroundSurface = null
            applicationVisible = false
            console.info("Ocean showing Home")
        }
        delete appSurfaces[appId]
        item.appId = ""
        item.firstPresentationPending = true
        removeRecentCard(appId)
    }

    function removeRecentCard(appId) {
        const index = recentIndex(appId)
        if (index >= 0)
            recentApps.remove(index)
    }

    function addRecentCard(appId, title, revealed) {
        const artwork = appArtwork[appId]
        recentApps.insert(0, {
            "appId": appId,
            "title": artwork ? artwork[0] : (title || appId),
            "iconSource": artwork ? artwork[1] : "",
            "previewUrl": "",
            "revealed": revealed
        })
    }

    function revealRecentCard(appId) {
        const index = recentIndex(appId)
        if (index >= 0)
            recentApps.setProperty(index, "revealed", true)
    }

    function backgroundApplication(item, slideOut) {
        if (item.outside)
            roomHold.restart()
        if (foregroundSurface === item)
            foregroundSurface = null
        applicationVisible = false
        if (!item.appId || installedApps.indexOf(item.appId) < 0) {
            item.visible = false
            transitionBusy = false
            return
        }

        if (!item.outside)
            coverServer.refresh(item.surface)

        if (slideOut) {
            exitingSurface = item
            exitingAppId = item.appId
            exitProgress = 0
        }

        removeRecentCard(item.appId)
        const artwork = appArtwork[item.appId]
        recentApps.insert(0, {
            "appId": item.appId,
            "title": artwork ? artwork[0] : (item.toplevel.title || item.appId),
            "iconSource": artwork ? artwork[1] : "",
            "previewUrl": "",
            "revealed": false
        })

        if (item.androidWindow)
            Qt.callLater(syncAndroidCards)
        const appId = item.appId
        const captureGeneration = ++item.captureGeneration
        const path = appController ? appController.snapshotPath(appId) : ""
        const completeCapture = result => {
            roomHold.stop()
            if (appSurfaces[appId] !== item || item.captureGeneration !== captureGeneration)
                return
            if (!appController || appController.snapshotPath(appId) !== path)
                return
            if (path && result && result.saveToFile(path)) {
                const index = recentIndex(appId)
                if (index >= 0)
                    recentApps.setProperty(index, "previewUrl",
                                           "file://" + path + "?v=" + Date.now())
                console.info("Ocean saved recent-app snapshot to " + path)
            } else {
                console.warn("Ocean could not save the recent-app snapshot for " + appId)
            }
            if (slideOut) {
                exitTarget = exitTargetRect()
                exitCardRevealed = false
                exitAnimation.start()
            } else if (foregroundSurface !== item) {
                item.visible = false
                revealRecentCard(appId)
            }
        }
        if (item.outside)
            item.freeze(completeCapture)
        else if (!item.grabToImage(completeCapture, Qt.size(768, item.width > 0
                ? Math.max(1, Math.round(768 * item.height / item.width)) : 1366)))
            completeCapture(null)
    }

    function exitTargetRect() {
        const fallback = Qt.rect(0, 0, oceanScreen.width, oceanScreen.height)
        if (reduceMotion || landscape)
            return fallback
        const rect = recentGrid.cardRect(0, oceanScreen)
        if (rect.width > 0)
            return rect
        return Qt.rect((oceanScreen.width - 265) / 2, 147, 265, 445)
    }

    function applyExitTransform() {
        const item = exitingSurface
        if (!item)
            return
        const progress = exitProgress
        const rect = exitTarget
        const targetScale = rect.width / Math.max(1, applicationLayer.width)
        item.transformOrigin = Item.TopLeft
        item.scale = 1 + (targetScale - 1) * progress
        item.x = rect.x * progress
        item.y = (rect.y + (rect.height - applicationLayer.height * targetScale) / 2) * progress
        if (!exitCardRevealed && progress > exitFadeStart) {
            exitCardRevealed = true
            revealRecentCard(exitingAppId)
        }
    }

    onExitProgressChanged: applyExitTransform()

    function finishExit() {
        const item = exitingSurface
        const appId = exitingAppId
        if (item && appSurfaces[appId] === item) {
            item.visible = false
            item.x = 0
            item.y = 0
            item.scale = 1
            revealRecentCard(appId)
        }
        exitingSurface = null
        exitingAppId = ""
        exitProgress = 0
        transitionBusy = false
    }

    function startRecentEntry(appId, sourceItem) {
        if (transitionBusy)
            return
        if (appController && appController.isAndroidApp(appId)) {
            if (androidSwitchPending !== appId) {
                if (recentIndex(appId) < 0)
                    return
                androidSwitchPending = appId
                androidSwitchTimer.restart()
                console.info("Ocean switching Android to " + appId)
                appController.launch(appId)
                return
            }
            androidSwitchPending = ""
            androidSwitchTimer.stop()
        }
        const item = appSurfaces[appId]
        const index = recentIndex(appId)
        if (!item || index < 0) {
            removeRecentCard(appId)
            return
        }

        const point = sourceItem ? sourceItem.mapToItem(oceanScreen, 0, 0)
                                 : Qt.point((oceanScreen.width - 265) / 2, 147)
        const rect = sourceItem
            ? Qt.rect(point.x, point.y, sourceItem.width, sourceItem.height)
            : Qt.rect(point.x, point.y, 265, 445)
        const previewUrl = recentApps.get(index).previewUrl
        transitionBusy = true
        if (drawerSheet.open)
            snapAnimation.stop()
        recentTransition.start(appId, previewUrl, rect)
    }

    function finishRecentExpansion() {
        const item = appSurfaces[recentTransition.appId]
        if (!item) {
            recentTransition.reset()
            transitionBusy = false
            return
        }
        if (drawerSheet.open) {
            drawerSheet.open = false
            drawerSheet.y = drawerSheet.closedY
        }
        if (!presentApplication(item) && androidRevealItem === item)
            androidRevealAfter = () => recentTransition.beginHandoff()
        else
            recentTransition.beginHandoff()
    }

    function finishRecentHandoff() {
        recentTransition.reset()
        transitionBusy = false
    }

    // The card is already on its way out. The app ends in the background, and nothing waits for it.
    function killBackgroundApp(appId) {
        const android = appController && appController.isAndroidApp(appId)
        if (transitionBusy || !appController || recentIndex(appId) < 0 || leavingCards[appId]
            || (!android && !appSurfaces[appId]) || !appController.killApp(appId))
            return false
        leavingCards[appId] = true
        dismissalGlow = 1
        console.info("Ocean requested termination of background app " + appId)
        const item = android ? appSurfaces[appId] : null
        if (item) {
            item.visible = false
            if (foregroundSurface === item) { foregroundSurface = null; applicationVisible = false }
            delete appSurfaces[appId]
            item.appId = ""
            item.firstPresentationPending = true
        }
        return true
    }

    function finishDismissal(appId) {
        delete leavingCards[appId]
        removeRecentCard(appId)
        dismissalGlow = 0
    }

    function attachApplication(xdgSurface, toplevel) {
        if (qaGraphicsDiagnostics)
            console.info("OCEAN_QA surface-created pid=" + xdgSurface.surface.client.processId
                + " title=" + toplevel.title + " appIdHint=" + toplevel.appId)
        else
            console.info("Ocean received a Wayland application surface")
        const item = clientSurfaceComponent.createObject(applicationLayer,
            { "shellSurface": xdgSurface, "output": compositorOutput,
              "toplevel": toplevel, "visible": false,
              "launchedAppId": appController ? appController.appIdForProcess(xdgSurface.surface.client.processId) : "" })
        if (!item) {
            finishAppLaunch("com.openwave.settings", "The application surface could not be displayed.")
            return
        }
        item.configureSize()
        if (item.surface && item.surface.hasContent)
            item.showFirstFrame()
    }

    function detachApplication(item) {
        console.info("Ocean removed a Wayland application surface")
        if (earlyWindow === item)
            earlyWindow = null
        if (androidRevealItem === item)
            clearAndroidReveal()
        if (androidItem === item)
            androidItem = null
        item.captureGeneration++
        if (exitingSurface === item) {
            exitAnimation.stop()
            exitingSurface = null
            exitingAppId = ""
            exitProgress = 0
            transitionBusy = false
        }
        if (recentTransition.active && recentTransition.appId === item.appId) {
            recentTransition.reset()
            transitionBusy = false
        }
        const successor = item.outside && item.appId ? nextOutside(item) : null
        if (successor && appSurfaces[item.appId] === item) {
            appSurfaces[item.appId] = successor
            if (foregroundSurface === item) {
                foregroundSurface = null
                presentApplication(successor)
            }
        } else if (item.appId && !successor) {
            if (appSurfaces[item.appId] === item)
                delete appSurfaces[item.appId]
            if (!leavingCards[item.appId])
                removeRecentCard(item.appId)
            if (appController)
                appController.removeSnapshot(item.appId)
        }
        if (foregroundSurface === item) {
            foregroundSurface = null
            applicationVisible = false
        }
        item.destroy()
    }

    ListModel { id: recentApps }

    SequentialAnimation {
        id: rotateAnimation
        WRMove { target: root; property: "foldAmount"; to: 0.02; quick: true; leaving: true }
        ScriptAction { script: root.setRotation(root.targetAngle) }
        WRMove { target: root; property: "foldAmount"; to: 1 }
        ScriptAction { script: root.rotating = false }
    }

    NumberAnimation {
        id: exitAnimation
        target: root
        property: "exitProgress"
        from: 0
        to: 1
        duration: WRMotion.duration(WRMotion.base, root.reduceMotion)
        easing.type: Easing.OutCubic
        onFinished: root.finishExit()
    }

    WaylandCompositor {
        id: compositor
        socketName: root.waylandSocket
        // Somebody who sleeps or has ended can't give away any more what was copied.
        retainedSelection: true
        onCreatedChanged: if (root.appController) root.appController.setSessionReady(created)
        Component.onCompleted: if (root.appController) root.appController.setSessionReady(created)
        WaylandOutput {
            id: compositorOutput
            window: root
            sizeFollowsWindow: true
        }
        Viewporter {}
        FractionalScaleManager { id: fractionalScale }
        CoverServer {
            id: coverServer
            onCoverChanged: surface => root.updateCover(surface)
        }
        TextInputManager {}
        TextInputManagerV3 {}
        InputMethodServer { id: inputMethodServer }
        LayerShellServer {
            id: layerShell
            outputSize: Qt.size(Math.round(oceanScreen.width), Math.round(oceanScreen.height))
            acceptsPanels: root.panelPermission !== null
            panelArea: Qt.rect(12, statusBar.height + 8, Math.round(oceanScreen.width) - 24,
                               Math.round(oceanScreen.height) - statusBar.height - 64)
            onPanelRequested: (panel, processId) => root.requestPanel(panel, processId)
        }
        XdgShell {
            onToplevelCreated: (toplevel, xdgSurface) =>
                root.attachApplication(xdgSurface, toplevel)
        }
    }

    Shortcut {
        sequences: ["Home"]
        enabled: !root.sessionLocked && !root.promptModal
        onActivated: root.goHome()
    }
    Shortcut {
        sequences: ["Escape", "Back"]
        enabled: !root.sessionLocked && (dropletLayer.wanted
            || (!root.applicationVisible && portalFileChooser.phase === "hidden" && !root.promptModal))
        onActivated: if (!dropletLayer.dismiss()) root.goHome()
    }

    Item {
        id: oceanScreen
        objectName: "oceanScreen"

        width: root.contentScale > 0
               ? (root.landscape && !root.outside ? root.height : root.width) / root.contentScale
               : (root.landscape ? 1366 : 768)
        height: root.contentScale > 0
                ? (root.landscape && !root.outside ? root.width : root.height) / root.contentScale
                : (root.landscape ? 768 : 1366)

        x: (root.width - width) / 2
        y: (root.height - height) / 2
        scale: root.contentScale
        rotation: root.outside ? 0 : root.rotationAngle
        transformOrigin: Item.Center
        transform: Scale {
            origin.x: oceanScreen.width / 2
            origin.y: oceanScreen.height / 2
            xScale: root.landscape ? root.foldAmount : 1
            yScale: root.landscape ? 1 : root.foldAmount
        }

        clip: true

        Rectangle { anchors.fill: parent; color: "black"; visible: !root.liveWindow }
        CrossfadeWallpaper {
            id: wallpaperImage
            objectName: "homeWallpaperImage"
            visible: !root.liveWindow

            anchors.fill: parent
            source: qaGraphicsDiagnostics && qaWallpaperImageOverride.length > 0
                ? (qaWallpaperImageOverride === "bundled-svg"
                    ? Qt.resolvedUrl("assets/status/wifi.svg") : qaWallpaperImageOverride)
                : Wallpaper.source
            reduceMotion: root.reduceMotion
            onCrossfadeStarted: root.wallpaperCrossfadeStarted()

            function statusName(value) {
                if (value === Image.Null) return "Null"
                if (value === Image.Loading) return "Loading"
                if (value === Image.Ready) return "Ready"
                if (value === Image.Error) return "Error"
                return "Unknown(" + value + ")"
            }

            function reportQaState(reason) {
                if (!qaGraphicsDiagnostics)
                    return
                console.info("OCEAN_QA wallpaper-qml reason=" + reason
                    + " wallpaperSource=" + Wallpaper.source
                    + " source=" + source
                    + " status=" + statusName(status)
                    + " progress=" + progress
                    + " sourceSize=" + sourceSize.width + "x" + sourceSize.height
                    + " geometry=" + x + "," + y + "," + width + "x" + height
                    + " visible=" + visible + " opacity=" + opacity
                    + " fillMode=" + fillMode + " z=" + z
                    + " parentVisible=" + (parent ? parent.visible : false)
                    + " parentGeometry=" + (parent ? parent.width + "x" + parent.height : "none")
                    + " parentClip=" + (parent ? parent.clip : false)
                    + " oceanApplicationVisible=" + root.applicationVisible
                    + " topShadeVisible=" + topShade.visible
                    + " dismissalScrimVisible=" + dismissalScrim.visible
                    + " dismissalScrimOpacity=" + dismissalScrim.opacity
                    + " recentGridVisible=" + recentGrid.visible
                    + " appLoadingVisible=" + loadingView.visible
                    + " quickMenuVisible=" + quickMenu.visible
                    + " statusBarVisible=" + statusBar.visible
                    + " edgeNavigationVisible=" + edgeNavigation.visible
                    + " drawerOpen=" + drawerSheet.open
                    + " portalVisible=" + portalFileChooser.visible
                    + " promptVisible=" + systemPrompt.visible
                    + " lockVisible=" + lockScreen.visible)
            }

            onStatusChanged: {
                reportQaState("status-changed")
                if (status === Image.Error)
                    console.warn("Ocean wallpaper image load failed:", front.errorString)
            }
            onSourceChanged: reportQaState("source-changed")
            onProgressChanged: if (qaGraphicsDiagnostics && progress > 0 && progress < 1)
                                   reportQaState("progress-changed")
            onWidthChanged: reportQaState("width-changed")
            onHeightChanged: reportQaState("height-changed")
            onVisibleChanged: reportQaState("visibility-changed")
            onOpacityChanged: reportQaState("opacity-changed")
            Component.onCompleted: reportQaState("completed")
        }

        Rectangle {
            id: topShade
            visible: !root.applicationVisible && !root.liveWindow

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right

            height: 110

            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: "#80000000"
                }

                GradientStop {
                    position: 1.0
                    color: "#00000000"
                }
            }
        }

        Rectangle {
            id: dismissalScrim
            objectName: "dismissalScrim"
            anchors.fill: parent
            z: 25
            color: "black"
            opacity: root.dismissalGlow * 0.54
            visible: opacity > 0
            Behavior on opacity {
                WRFade { quick: true; reduceMotion: root.reduceMotion }
            }
        }

        RecentAppGrid {
            id: recentGrid
            objectName: "recentApps"
            readonly property real depth: Math.max(recentTransition.active ? recentTransition.expansion : 0,
                                                   root.exitingSurface ? 1 - root.exitProgress : 0)
            visible: recentApps.count > 0 && !root.applicationVisible && !root.liveWindow
                     && !loadingView.active && !drawerSheet.open
            enabled: visible && !recentTransition.active
            scale: root.reduceMotion ? 1 : 1 - WRMotion.depthScale * depth
            opacity: 1 - WRMotion.depthDim * depth
            transformOrigin: Item.Center
            x: 32 + (root.rotationAngle < 0 ? 203 : 0)
            y: root.landscape ? 100 : 147
            width: parent.width - 64 - (root.landscape ? 203 : 0)
            height: Math.max(0, parent.height - y - (root.landscape ? 32 : 283))
            columns: root.landscape ? 4 : 2
            model: recentApps
            covers: root.appCovers
            accentSource: coverServer
            viewportItem: oceanScreen
            appController: root.appController
            renderScale: root.contentScale
            fontFamily: root.font.family
            reduceMotion: root.reduceMotion
            interactionEnabled: !root.sessionLocked && !root.transitionBusy
            z: root.dismissalGlow > 0 ? 30 : 10

            onActivated: (appId, cardItem) => root.startRecentEntry(appId, cardItem)
            onEdgeProximity: strength => root.dismissalGlow = strength
            onDismissed: appId => root.finishDismissal(appId)
            onTerminationRequested: (appId, cardItem) => {
                if (!root.killBackgroundApp(appId))
                    cardItem.cancelDismissal()
            }
        }

        Item {
            id: statusBar

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right

            height: 70
            z: 70
            // A fullscreen application gets the whole screen. Only the Quick Menu's handle stays on top of it.
            readonly property bool covered: root.applicationVisible && !root.sessionLocked
                && root.foregroundSurface !== null && root.foregroundSurface.fullscreen === true
            opacity: covered ? 0 : 1
            enabled: !covered

            Rectangle {
                anchors.fill: parent
                visible: pageEdge.enabled
                color: pageEdge.color
            }
            Item {
                anchors.fill: parent
                layer.enabled: pageEdge.enabled
                layer.effect: MultiEffect {
                    colorization: 1
                    colorizationColor: pageEdge.darkForeground ? "#202124" : "white"
                }

                IconImage {
                    id: battery
                    renderScale: root.contentScale

                    source: "assets/status/battery.svg"

                    width: 54
                    height: 30

                    anchors.left: parent.left
                    anchors.leftMargin: 22 + (root.rotationAngle < 0 && !root.applicationVisible
                                              ? 203 * (1 - drawerSheet.progress) : 0)
                    anchors.verticalCenter: parent.verticalCenter

                    fillMode: Image.PreserveAspectFit
                }

                Text {
                    id: clock

                    text: root.currentTime
                    color: "white"

                    font.pixelSize: 34
                    font.family: root.font.family
                    font.weight: Font.Light

                    property real centeredX:
                        (statusBar.width - width) / 2

                    property real besideBatteryX:
                        battery.x + battery.width + 18

                    property real morphProgress:
                        Math.max(drawerSheet.statusBarMorphProgress, loadingView.progress,
                                 recentTransition.expansion, quickMenu.progress,
                                 root.exitingSurface ? 1 - root.exitProgress : 0,
                                 root.applicationVisible ? 1 : 0)

                    x: centeredX +
                       (besideBatteryX - centeredX) * morphProgress

                    anchors.verticalCenter: parent.verticalCenter
                }

                SignalIcon {
                    id: networkIndicators

                    kind: "cellular"
                    connected: root.quickMenuBackend
                               ? root.quickMenuBackend.cellularAvailable : false
                    strength: root.quickMenuBackend
                              ? root.quickMenuBackend.cellularStrength : 0
                    renderScale: root.contentScale
                    width: 82
                    height: 20

                    anchors.right: wifi.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                }

                SignalIcon {
                    id: ethernet
                    objectName: "statusEthernet"
                    kind: "ethernet"
                    visible: root.ethernetShown
                    connected: root.ethernetState === "Connected"
                    renderScale: root.contentScale

                    width: 45
                    height: 34

                    anchors.right: parent.right
                    anchors.rightMargin: wifi.anchors.rightMargin
                    anchors.verticalCenter: parent.verticalCenter

                    fillMode: Image.PreserveAspectFit
                }

                SignalIcon {
                    objectName: "statusMobileData"
                    kind: "mobiledata"
                    visible: root.mobileDataShown
                    renderScale: root.contentScale

                    width: 45
                    height: 34

                    anchors.right: parent.right
                    anchors.rightMargin: wifi.anchors.rightMargin
                    anchors.verticalCenter: parent.verticalCenter

                    fillMode: Image.PreserveAspectFit
                }

                SignalIcon {
                    id: wifi
                    objectName: "statusWifi"
                    visible: !root.ethernetShown && !root.mobileDataShown
                    kind: "wifi"
                    connected: root.quickMenuBackend
                               ? root.quickMenuBackend.wifiConnected : false
                    strength: root.quickMenuBackend
                              ? root.quickMenuBackend.wifiStrength : 0
                    renderScale: root.contentScale

                    width: 45
                    height: 34

                    anchors.right: parent.right
                    anchors.rightMargin: 18 + (root.rotationAngle > 0 && !root.applicationVisible
                                               ? 203 * (1 - drawerSheet.progress) : 0)
                    anchors.verticalCenter: parent.verticalCenter

                    fillMode: Image.PreserveAspectFit
                }

            }
        }

        PageEdgeColor {
            id: pageEdge
            source: root.outside ? null : root.foregroundSurface
            enabled: root.visible && root.applicationVisible && !root.transitionBusy && !loadingView.active
                && quickMenu.progress === 0 && root.foregroundSurface !== null
                && root.foregroundSurface.topInset > 0
        }
        Timer {
            interval: 1000
            repeat: true
            triggeredOnStart: true
            running: root.outside && pageEdge.enabled && root.liveWindow !== null && !root.covering
            onTriggered: root.liveWindow.takePicture(64, image => { if (image) pageEdge.useImage(image) })
        }

        Item {
            id: drawerFrame
            objectName: "drawerFrame"
            visible: !root.liveWindow
            width: root.landscape ? oceanScreen.height : oceanScreen.width
            height: root.landscape ? oceanScreen.width : oceanScreen.height
            x: (oceanScreen.width - width) / 2
            y: (oceanScreen.height - height) / 2
            rotation: -root.rotationAngle
            opacity: root.landscape ? 1 - quickMenu.progress : 1
            z: 20

            Item {
                id: drawerSheet
                objectName: "drawerSheet"

                property real closedY: drawerFrame.height - 203
                property real openY: root.landscape ? 0 : statusBar.height

                readonly property real chevronArrival:
                    Math.max(0, Math.min(1, 1 - (y - openY) / 96))
                readonly property real chevronBlend:
                    chevronArrival * chevronArrival * (3 - 2 * chevronArrival)
                readonly property real chevronTarget: root.landscape
                    ? edgeNavigation.edgeWidth + 28 : statusBar.height / 2 - openY

                property bool open: false
                enabled: !root.applicationVisible && !root.transitionBusy
                         && quickMenu.progress === 0 && !root.promptModal && !root.sessionLocked

                property color drawerColor: "#D9454E53"

                property real progress: {
                    var travel = closedY - openY

                    if (travel <= 0)
                        return 0

                    return Math.max(
                        0,
                        Math.min(
                            1,
                            (closedY - y) / travel
                        )
                    )
                }

                property real statusBarMorphProgress:
                    Math.max(
                        0,
                        Math.min(
                            1,
                            (progress - 0.25) / 0.20
                        )
                    )

                property bool dragging: handleDrag.active

                onClosedYChanged: Qt.callLater(function() {
                    if (!drawerSheet.dragging)
                        drawerSheet.animateTo(drawerSheet.open ? drawerSheet.openY : drawerSheet.closedY)
                })

                width: drawerFrame.width
                height: drawerFrame.height - openY

                x: 0
                y: closedY

                property string draggedAppId: ""
                property real dragPointerX: 0
                property real dragPointerY: 0
                property int dragInsertionIndex: 0

                function updateGridInsertion() {
                    if (!draggedAppId) return
                    const point = appGrid.mapFromItem(drawerContent, dragPointerX, dragPointerY)
                    dragInsertionIndex = appGrid.insertionIndex(point.x, point.y)
                }

                function updateAppDrag(app, x, y) {
                    if (draggedAppId !== app.appId) return
                    const point = app.mapToItem(drawerContent, x, y)
                    dragPointerX = point.x
                    dragPointerY = point.y
                    updateGridInsertion()
                }

                function beginAppDrag(app, x, y) {
                    if (!open || progress < 0.95 || !root.appController) return
                    draggedAppId = app.appId
                    updateAppDrag(app, x, y)
                }

                function finishAppDrag(app, x, y) {
                    if (draggedAppId !== app.appId) return
                    updateAppDrag(app, x, y)
                    const validDrop = dragPointerX >= 0 && dragPointerX <= drawerContent.width
                        && dragPointerY >= 0 && dragPointerY <= drawerContent.height
                    const target = appGrid.dropTarget(dragInsertionIndex, app.appId)
                    draggedAppId = ""
                    root.movableAppId = ""
                    if (validDrop && !root.appController.moveApp(app.appId, target.favorites, target.index)) {
                        appNotice.message = "Could not save app order."
                        appNotice.visible = true
                        noticeTimer.restart()
                    }
                }

                function animateTo(targetY, velocity) {
                    snapAnimation.stop()
                    if (root.reduceMotion) {
                        drawerSheet.y = targetY
                        return
                    }

                    snapAnimation.from = drawerSheet.y
                    snapAnimation.to = targetY

                    var fullDistance = drawerSheet.closedY - drawerSheet.openY
                    var remainingDistance = Math.abs(targetY - drawerSheet.y)
                    var fraction = remainingDistance / fullDistance

                    snapAnimation.duration = WRMotion.settleDuration(fraction, velocity || 0)

                    snapAnimation.start()
                }

                function openDrawer(velocity) {
                    open = true
                    animateTo(openY, velocity)
                }

                function closeDrawer(velocity) {
                    open = false
                    root.movableAppId = ""
                    appGrid.scrollToTop()
                    animateTo(closedY, velocity)
                }

                function toggleDrawer() {
                    if (open)
                        closeDrawer()
                    else
                        openDrawer()
                }

                function settle(releaseVelocityY) {
                    var travel = closedY - openY
                    var progress = (closedY - y) / travel
                    var openingVelocity = travel > 0 ? -(releaseVelocityY || 0) / travel : 0

                    if (WRMotion.projected(progress, openingVelocity) >= 0.5)
                        openDrawer(openingVelocity)
                    else
                        closeDrawer(-openingVelocity)
                }

                NumberAnimation {
                    id: snapAnimation

                    target: drawerSheet
                    property: "y"

                    easing.type: Easing.OutCubic
                }

                Rectangle {
                    anchors.fill: parent

                    color: drawerSheet.drawerColor
                    opacity: Math.min(1, drawerSheet.progress * 2) * (1 - loadingView.progress)
                }

                Item {
                    id: drawerHandle
                    objectName: "drawerHandle"
                    visible: !loadingView.active

                    width: 180
                    height: 90

                    anchors.horizontalCenter: parent.horizontalCenter

                    y: root.landscape
                        ? -56 + drawerSheet.chevronBlend * (drawerSheet.chevronTarget + 11) : -56

                    z: 40

                    Item {
                        id: drawerChevron
                        objectName: "drawerChevron"

                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: drawerSheet.chevronBlend
                            * (drawerSheet.chevronTarget - drawerHandle.y - drawerHandle.height / 2)

                        width: 28
                        height: 16
                        rotation: 180 * drawerSheet.chevronBlend

                        Chevron {
                            color: "#202020"
                            opacity: 1 - drawerSheet.chevronBlend
                        }

                        Chevron {
                            objectName: "arrivingChevron"
                            opacity: drawerSheet.chevronBlend
                        }
                    }

                    DragHandler {
                        id: handleDrag

                        target: drawerSheet

                        xAxis.enabled: false

                        yAxis.minimum: drawerSheet.openY
                        yAxis.maximum: drawerSheet.closedY

                        onActiveChanged: {
                            if (handleDrag.active)
                                snapAnimation.stop()
                            else {
                                // In the window's own directions. The drawer always comes from the same edge of the phone.
                                const velocity = handleDrag.centroid.velocity
                                const releaseVelocityY = !root.lying ? velocity.y
                                    : root.rotationAngle > 0 ? velocity.x : -velocity.x
                                Qt.callLater(function() { drawerSheet.settle(releaseVelocityY) })
                            }
                        }
                    }

                    TapHandler {
                        onTapped: {
                            if (qaGraphicsDiagnostics)
                                console.info("OCEAN_QA drawer-handle-tapped")
                            drawerSheet.toggleDrawer()
                        }
                    }
                }

                Item {
                    id: drawerContent
                    objectName: "drawerContent"
                    width: root.landscape ? drawerSheet.height : drawerSheet.width
                    height: root.landscape ? drawerSheet.width : drawerSheet.height
                    anchors.centerIn: parent
                    rotation: root.rotationAngle

                    DrawerAppGrid {
                        id: appGrid
                        objectName: "appDrawerGrid"
                        opacity: 1 - Math.min(1, loadingView.progress * 3)
                        enabled: !loadingView.active && !root.sessionLocked && !lockScreen.revealActive

                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 16
                        anchors.topMargin: root.landscape ? statusBar.height * drawerSheet.progress : 0

                        apps: root.drawerApps
                        displayScale: root.displayScale
                        rail: root.landscape
                        railFlipped: root.rotationAngle < 0
                        railHeight: drawerContent.height
                        function publishDockSlots() {
                            if (root.appController) root.appController.setDockSlots(dockSlots)
                        }
                        onDockSlotsChanged: Qt.callLater(publishDockSlots)
                        Component.onCompleted: publishDockSlots()
                        favoriteCount: root.favoriteApps.length
                        revealProgress: drawerSheet.progress
                        artwork: root.appArtwork
                        qaDiagnostics: qaGraphicsDiagnostics
                        qaTargetReady: root.qaDrawerReady
                        renderScale: root.contentScale
                        reduceMotion: root.reduceMotion
                        draggable: drawerSheet.open && drawerSheet.progress > 0.95
                        appDragActive: drawerSheet.draggedAppId.length > 0
                        movableAppId: root.movableAppId
                        appDragY: drawerSheet.dragPointerY - y
                        onContentYChanged: drawerSheet.updateGridInsertion()
                        onClicked: app => root.requestAppLaunch(app)
                        onAppLongPressed: app => root.showAppMenu(app)
                        onAppDragStarted: (app, x, y) => drawerSheet.beginAppDrag(app, x, y)
                        onAppDragMoved: (app, x, y) => drawerSheet.updateAppDrag(app, x, y)
                        onAppDragFinished: (app, x, y) => drawerSheet.finishAppDrag(app, x, y)
                    }

                    Rectangle {
                        readonly property point position: appGrid.insertionPoint(drawerSheet.dragInsertionIndex)
                        visible: drawerSheet.draggedAppId.length > 0
                                 && y >= appGrid.y && y + height <= appGrid.y + appGrid.height
                        x: appGrid.x + position.x
                        y: appGrid.y + position.y + 5
                        width: 5; height: appGrid.iconSize - 10; radius: 2
                        color: "#00c9f2"
                        z: 48
                    }
                    Item {
                        visible: drawerSheet.draggedAppId.length > 0
                        x: drawerSheet.dragPointerX - width / 2
                        y: drawerSheet.dragPointerY - 57
                        width: 150; height: 163
                        z: 50
                        IconImage {
                            x: (150 - appGrid.iconSize) / 2; y: 0
                            width: appGrid.iconSize; height: appGrid.iconSize
                            source: root.appArtwork[drawerSheet.draggedAppId]
                                ? root.appArtwork[drawerSheet.draggedAppId][1] : ""
                            renderScale: root.contentScale
                        }
                        Text {
                            anchors.top: parent.top; anchors.topMargin: appGrid.iconSize + 8
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.appArtwork[drawerSheet.draggedAppId]
                                ? root.appArtwork[drawerSheet.draggedAppId][0] : ""
                            color: "white"; font.family: root.font.family; font.pixelSize: 28
                        }
                    }
                }
            }
        }

        AppLoading {
            id: loadingView
            objectName: "appLoadingView"
            anchors.fill: parent
            z: crossfade && !handingOff ? 46 : 40
            // An application fades in over this. On phoc it is already there, so this has to fade out.
            opacity: root.outside && handingOff ? 1 - handoffProgress : crossfade ? progress : 1
            layer.enabled: active && (crossfade || (root.outside && handingOff))
            wallpaper: wallpaperImage
            renderScale: root.contentScale
            fontFamily: root.font.family
            reduceMotion: root.reduceMotion
            onActiveChanged: if (!active) root.earlyWindow = null
            onReady: appId => {
                const early = root.earlyWindow
                root.earlyWindow = null
                if (crossfade && root.foregroundSurface)
                    root.backgroundApplication(root.foregroundSurface, false)
                if (early) root.presentApplication(early)
                else if (!launchOnReady) root.presentPoppedApplication(appId)
            }
            onCancelled: root.cancelAppLaunch()
        }

        RecentAppTransition {
            id: recentTransition
            objectName: "recentAppTransition"
            anchors.fill: parent
            z: 47
            reduceMotion: root.reduceMotion
            onExpanded: root.finishRecentExpansion()
            onFinished: root.finishRecentHandoff()
        }

        Rectangle {
            id: terminationEdge
            objectName: "terminationEdge"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 160
            z: 90
            opacity: root.dismissalGlow
            visible: opacity > 0
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#eaff233a" }
                GradientStop { position: 0.2; color: "#aaff233a" }
                GradientStop { position: 1; color: "#00ff233a" }
            }
            Behavior on opacity {
                WRFade { quick: true; reduceMotion: root.reduceMotion }
            }
        }

        Component {
            id: clientSurfaceComponent
            ShellSurfaceItem {
                id: clientSurface
                property var toplevel: null
                property string appId: ""
                readonly property bool androidWindow: toplevel !== null && toplevel.appId === "Waydroid"
                readonly property bool belowStatusBar: androidWindow || appId.startsWith("org.openwave.webapp.h")
                    || (appId !== "" && root.installedApps.length >= 0 && root.appController !== null
                        && !root.appController.drawsUnderStatusBar(appId))
                property bool fullscreen: false
                readonly property real topInset: belowStatusBar && !fullscreen ? statusBar.height : 0
                function configureSize() {
                    if (!toplevel || width <= 0 || height <= 0)
                        return
                    const size = Qt.size(Math.round(width), Math.round(height))
                    if (fullscreen)
                        toplevel.sendFullscreen(size)
                    else
                        toplevel.sendMaximized(size)
                }
                function setFullscreen(wanted) {
                    // Waydroid draws Android's own status bar area; it stays maximized.
                    fullscreen = wanted && !androidWindow
                    Qt.callLater(configureSize)
                }
                property string launchedAppId: ""
                readonly property int uiScale: {
                    const id = appId !== "" ? appId : launchedAppId
                    return id !== "" && root.appController !== null && root.installedApps.length >= 0
                        ? root.appController.uiScale(id) : 1
                }
                readonly property real renderRatio: androidWindow ? uiScale
                    : Math.max(1, Math.min(4, uiScale * root.contentScale))
                function watchTextInput() {
                    if (root.dropletBridge && surface && root.dropletBridge.watch(surface)
                        && root.foregroundSurface === clientSurface) takeFocus(compositor.defaultSeat)
                }
                PointHandler {
                    onActiveChanged: {
                        clientSurface.watchTextInput()
                        if (!active) lateTextInput.restart()
                    }
                }
                Timer {
                    id: lateTextInput
                    interval: 400
                    onTriggered: clientSurface.watchTextInput()
                }
                function applyUiScale() {
                    if (surface) fractionalScale.setScale(surface, renderRatio)
                }
                readonly property size androidSize: androidWindow && surface && surface.destinationSize.width > 1
                    ? surface.destinationSize : Qt.size(0, 0)
                readonly property real widthRatio: androidSize.width > 0 ? width / androidSize.width : 1
                readonly property real heightRatio: androidSize.height > 0 ? height / androidSize.height : 1
                readonly property bool sameShape: Math.abs(widthRatio / heightRatio - 1) < 0.05
                readonly property real fitX: sameShape ? widthRatio : Math.min(widthRatio, heightRatio)
                readonly property real fitY: sameShape ? heightRatio : Math.min(widthRatio, heightRatio)
                readonly property real fitOffsetX: androidSize.width > 0 ? (width - androidSize.width * fitX) / 2 : 0
                readonly property real fitOffsetY: androidSize.height > 0 ? (height - androidSize.height * fitY) / 2 : 0
                onRenderRatioChanged: applyUiScale()
                Component.onCompleted: applyUiScale()
                transform: [
                    Scale {
                        xScale: clientSurface.uiScale * clientSurface.fitX
                        yScale: clientSurface.uiScale * clientSurface.fitY
                    },
                    Translate {
                        x: clientSurface.fitOffsetX * clientSurface.uiScale
                        y: clientSurface.topInset + clientSurface.fitOffsetY * clientSurface.uiScale
                    }
                ]
                onWidthChanged: configureSize()
                onHeightChanged: configureSize()
                Connections {
                    target: clientSurface.toplevel
                    ignoreUnknownSignals: true
                    function onUnsetMaximized() { Qt.callLater(clientSurface.keepMaximized) }
                    function onSetFullscreen() { clientSurface.setFullscreen(true) }
                    function onUnsetFullscreen() { clientSurface.setFullscreen(false) }
                }
                function keepMaximized() {
                    if (toplevel) configureSize()
                }
                property int captureGeneration: 0
                property bool firstPresentationPending: true
                function showFirstFrame() {
                    if (!firstPresentationPending || !surface || !surface.hasContent
                        || !root.registerApplication(clientSurface))
                        return
                    console.info("Ocean presenting the application's first frame")
                    firstPresentationPending = false
                    root.presentFirstFrame(clientSurface)
                }
                width: applicationLayer.width / uiScale
                height: (applicationLayer.height - topInset) / uiScale
                opacity: root.exitingSurface === clientSurface ? root.exitOpacity
                    : loadingView.active && loadingView.handingOff
                    && root.foregroundSurface === clientSurface
                    ? loadingView.handoffProgress : 1
                focusOnClick: true
                touchEventsEnabled: true
                inputEventsEnabled: !root.sessionLocked && !loadingView.active && !root.transitionBusy && !root.promptModal
                Connections {
                    target: clientSurface.surface
                    function onHasContentChanged() {
                        if (clientSurface.surface && clientSurface.surface.hasContent) {
                            clientSurface.watchTextInput()
                            clientSurface.showFirstFrame()
                        }
                    }
                }
                Connections {
                    target: clientSurface.toplevel
                    function onAppIdChanged() {
                        if (qaGraphicsDiagnostics)
                            console.info("OCEAN_QA surface-appid pid=" + clientSurface.surface.client.processId
                                + " appIdHint=" + clientSurface.toplevel.appId)
                        root.registerApplication(clientSurface)
                    }
                    function onTitleChanged() {
                        if (qaGraphicsDiagnostics)
                            console.info("OCEAN_QA surface-title pid=" + clientSurface.surface.client.processId
                                + " title=" + clientSurface.toplevel.title)
                    }
                    function onSetMaximized() { Qt.callLater(clientSurface.configureSize) }
                    function onSetMinimized() {
                        if (root.foregroundSurface === clientSurface)
                            root.appController.Back_Home()
                    }
                }
                Connections {
                    target: root.appController
                    function onRunningAppsChanged() {
                        if (clientSurface.androidWindow) root.adoptAndroidWindow(clientSurface)
                        else clientSurface.showFirstFrame()
                    }
                }
                onSurfaceDestroyed: root.detachApplication(clientSurface)
            }
        }

        Component {
            id: phocWindowComponent
            PhocWindow {
                id: phocWindow
                phoc: root.phoc
                appController: root.appController
                statusBarHeight: statusBar.height
                pixelScale: root.contentScale * root.windowScale
                width: applicationLayer.width
                height: applicationLayer.height
                onIdentified: root.showOutside(phocWindow)
                onAndroidAppChanged: root.adoptAndroidWindow(phocWindow)
                onClosed: root.detachApplication(phocWindow)
                onMinimizeRequested: if (root.foregroundSurface === phocWindow) root.goHome()
            }
        }

        // phoc's picture of the application in front can't be blurred. This still one can.
        Item {
            id: appPicture
            width: applicationLayer.width
            height: applicationLayer.height
            visible: false
            Rectangle { anchors.fill: parent; color: "black" }
            WindowPicture {
                id: appPictureStill
                width: parent.width
                height: parent.height - y
            }
        }

        Item {
            id: applicationLayer
            objectName: "applicationLayer"
            anchors.fill: parent
            clip: true
            z: 45
            transform: Translate {
                y: -root.appPan
                Behavior on y {
                    WRMove { reduceMotion: root.reduceMotion }
                }
            }
        }

        Rectangle {
            objectName: "dropletPanShade"
            anchors.left: parent.left
            anchors.right: parent.right
            height: statusBar.height
            z: 69
            color: "#b0000000"
            visible: root.appPan > 0
        }

        DropletLayer {
            id: dropletLayer
            objectName: "dropletLayer"
            anchors.fill: parent
            z: 135
            input: root.dropletInput
            external: inputMethodServer.connected
            externalHeight: layerShell.exclusiveBottom
            allowed: !root.sessionLocked && quickMenu.progress === 0 && !callLayer.covering
            reduceMotion: root.reduceMotion
            surfaceScale: root.dropletSurface ? root.dropletSurface.uiScale : 1
            surfaceTop: root.dropletSurface ? root.dropletSurface.topInset : 0
        }
        Connections {
            target: Applets.Appearance
            function onChanged() { root.publishKeyboardAccent() }
        }
        Connections {
            target: inputMethodServer
            function onConnectedChanged() { root.publishKeyboardAccent() }
        }
        Connections {
            target: layerShell
            function onOutputSizeChanged() { root.publishKeyboardAccent() }
        }

        Repeater {
            model: layerShell.surfaces
            delegate: WaylandQuickItem {
                id: layerItem
                required property var modelData
                readonly property var layerStack: [5, 15, 80, 280]
                surface: modelData ? modelData.surface : null
                visible: modelData ? modelData.mapped : false
                x: modelData ? modelData.geometry.x : 0
                y: modelData ? modelData.geometry.y : 0
                z: modelData ? layerStack[modelData.layer] : 0
                // Left to itself, Qt would divide its size by the window's scale, but not the place of a touch.
                width: surface ? surface.destinationSize.width : 0
                height: surface ? surface.destinationSize.height : 0
                focusOnClick: modelData ? modelData.keyboardInteractivity !== 0 : false
                inputEventsEnabled: true
            }
        }

        Repeater {
            model: layerShell.panels
            delegate: FloatingPanel {
                id: floatingPanel
                required property var modelData
                panel: modelData
                z: 57
                available: !root.sessionLocked && !root.screenOff
                reduceMotion: root.reduceMotion
                onClosing: owner => root.closedPanels[owner] = true

                WaylandQuickItem {
                    readonly property int panelScale: floatingPanel.modelData ? floatingPanel.modelData.scale : 1
                    surface: floatingPanel.modelData ? floatingPanel.modelData.surface : null
                    scale: panelScale
                    transformOrigin: Item.TopLeft
                    focusOnClick: false
                    touchEventsEnabled: true
                    inputEventsEnabled: !root.sessionLocked && !root.promptModal
                    Component.onCompleted: if (surface)
                        fractionalScale.setScale(surface, Math.max(1, Math.min(4, panelScale * root.contentScale)))
                }
            }
        }

        Item {
            id: quickMenuHandleLayer
            anchors.fill: parent
            z: 75
        }

        QuickMenu {
            id: quickMenu
            objectName: "quickMenu"
            anchors.fill: parent
            z: 60
            wallpaper: root.backdropItem
            backend: root.quickMenuBackend
            renderScale: root.contentScale
            regularFont: root.font.family
            lightFont: lightFont.name
            reduceMotion: root.reduceMotion
            appVisible: root.applicationVisible
            handleLayer: quickMenuHandleLayer
            handleColor: pageEdge.enabled && pageEdge.darkForeground ? "black" : "white"
            showDisabledHandle: root.promptModal && root.applicationVisible
            canOpen: (root.applicationVisible || (!drawerSheet.open
                     && drawerSheet.progress < 0.02)) && !loadingView.active
                     && !recentTransition.active && !root.transitionBusy
                     && !root.promptModal && !root.sessionLocked && !callLayer.covering
            rotated: root.landscape
            sideways: root.landscape && !root.outside
            onLockRequested: root.lockSession()
            onRotateRequested: root.rotate()
            onAddAppletsRequested: root.openSettingsForDetails()
            onAppearanceApplied: (id, name, wallpaper) => root.appearanceApplied(id, name, wallpaper)
        }

        AppearanceNotice {
            id: appearanceNotice
            objectName: "appearanceNotice"
            anchors.fill: parent
            z: 90
            fontFamily: lightFont.name
            reduceMotion: root.reduceMotion
        }

        EdgeNavigationMenu {
            id: edgeNavigation
            objectName: "edgeNavigation"
            anchors.fill: parent
            z: open || progress > 0 ? 136 : 95
            backdrop: root.backdropItem
            renderScale: root.contentScale
            reduceMotion: root.reduceMotion
            safeTop: statusBar.height
            safeBottom: 0
            backAvailable: !root.sessionLocked && (root.applicationVisible || drawerSheet.open || dropletLayer.wanted)
            canOpen: !root.sessionLocked && !root.transitionBusy && !root.appLoading && !root.promptModal
                && !recentTransition.active && portalFileChooser.phase === "hidden"
                && quickMenu.progress === 0
            onBackRequested: root.navigateBack()
            onHomeRequested: root.goHome()
        }

        PortalBackdrop {
            anchors.fill: parent
            z: 65
            source: root.backdropItem
            visible: portalFileChooser.visible
        }

        PortalFileChooser {
            id: portalFileChooser
            objectName: "portalFileChooser"
            anchors.fill: parent
            anchors.bottomMargin: dropletLayer.coverage
            z: 120
            backend: root.portalBackend
            filesBackend: root.portalFilesBackend
            requesterName: {
                const art = root.portalBackend ? root.appArtwork[root.portalBackend.applicationId] : undefined
                return art ? art[0] : ""
            }
            backdrop: root.backdropItem
            renderBackdrop: false
            reduceMotion: root.reduceMotion
        }

        PromptDialog {
            id: powerPrompt
            objectName: "powerConfirmation"
            anchors.fill: parent
            z: 140
            backend: root.powerController
            backdrop: root.backdropItem
            reduceMotion: root.reduceMotion
            canPresent: !root.sessionLocked && !systemPrompt.visible && !uninstallPrompt.visible
                && !(root.promptBackend && root.promptBackend.request.id)
            safeTop: statusBar.height
            safeBottom: 0
        }

        PromptDialog {
            id: uninstallPrompt
            objectName: "uninstallConfirmation"
            anchors.fill: parent
            z: 141
            backend: root.uninstallController
            backdrop: root.backdropItem
            reduceMotion: root.reduceMotion
            canPresent: !root.sessionLocked && !systemPrompt.visible && !powerPrompt.visible
                && !(root.promptBackend && root.promptBackend.request.id)
            safeTop: statusBar.height
            safeBottom: 0
        }

        AppContextMenu {
            id: appMenu
            objectName: "appMenu"
            anchors.fill: parent
            z: 125
            reduceMotion: root.reduceMotion
            safeTop: statusBar.height
            onUninstallRequested: appId => root.requestUninstall(appId)
            onDetailsRequested: appId => root.showAppDetails(appId)
            onMoveRequested: appId => root.startMovingApp(appId)
        }


        PromptDialog {
            id: systemPrompt
            objectName: "systemPrompt"
            x: root.promptOwnerSurface ? applicationLayer.x + root.promptOwnerSurface.x : 0
            y: root.promptOwnerSurface ? applicationLayer.y + root.promptOwnerSurface.y : 0
            width: root.promptOwnerSurface ? root.promptOwnerSurface.width : oceanScreen.width
            height: root.promptOwnerSurface ? root.promptOwnerSurface.height : oceanScreen.height
            z: 130
            safeBottom: Math.max(0, y + height - (oceanScreen.height - dropletLayer.coverage))
            backend: root.promptBackend
            // phoc's live picture of the app can't be blurred: there, backdropItem is the still one.
            backdrop: root.promptOwnerSurface && !root.outside ? root.promptOwnerSurface
                : root.appLoading && !root.applicationVisible ? loadingView : root.backdropItem
            reduceMotion: root.reduceMotion
            canPresent: !root.sessionLocked && (!root.displayedPromptRequest.applicationId
                || root.displayedPromptRequest.ownerPid === 0
                || (root.appController && root.appController.isWindowless(root.displayedPromptRequest.applicationId))
                || (root.applicationVisible && root.promptOwnerSurface === root.foregroundSurface
                    && root.promptOwnerSurface && root.promptOwnerSurface.surface.hasContent
                    && !root.transitionBusy && !root.appLoading))
            safeTop: statusBar.height
            onVisibleChanged: {
                if (!visible) {
                    if (root.applicationVisible && root.foregroundSurface)
                        root.foregroundSurface.forceActiveFocus()
                    root.presentPromptOwner()
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            z: 110
            visible: root.quickMenuBackend && root.quickMenuBackend.softwareBrightnessActive
            opacity: visible ? (100 - root.quickMenuBackend.brightness) / 100 * 0.65 : 0
            color: "black"
            Behavior on opacity { WRFade { quick: true } }
        }

        Rectangle {
            id: appNotice
            objectName: "appNotice"
            property string message: ""
            visible: false
            z: 320
            width: Math.min(680, parent.width - 32, noticeText.implicitWidth + 48)
            height: noticeText.implicitHeight + 32
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 205
            radius: 18
            color: "#e6202020"

            Text {
                id: noticeText
                anchors.centerIn: parent
                width: appNotice.width - 48
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                text: appNotice.message
                font.pixelSize: 26
                font.family: root.font.family
                color: "white"
            }

            Timer {
                id: noticeTimer
                interval: 2500
                onTriggered: appNotice.visible = false
            }
        }

        LockScreen {
            id: lockScreen
            objectName: "lockScreen"
            anchors.fill: parent
            z: 300
            controller: root.lockController
            wallpaper: wallpaperImage
            timeText: root.currentTime
            weekdayText: root.currentWeekday
            dateText: root.currentLongDate
            screenOff: root.screenOff
            accent: Applets.Appearance.accent
            batteryAvailable: Applets.System.batteryAvailable
            batteryPercent: Applets.System.batteryPercent
            batteryCharging: Applets.System.batteryCharging
            batteryIcon: "assets/status/battery.svg"
            cellularConnected: root.quickMenuBackend ? root.quickMenuBackend.cellularAvailable : false
            cellularStrength: root.quickMenuBackend ? root.quickMenuBackend.cellularStrength : 0
            wifiConnected: root.quickMenuBackend ? root.quickMenuBackend.wifiConnected : false
            wifiStrength: root.quickMenuBackend ? root.quickMenuBackend.wifiStrength : 0
            ethernetShown: root.ethernetShown
            ethernetConnected: root.ethernetState === "Connected"
            mobileDataShown: root.mobileDataShown
            reduceMotion: root.reduceMotion
            safeTop: 70
            safeBottom: 0
            covered: callLayer.covering
            hintHidden: callLayer.present && callLayer.minimised
        }

        CallLayer {
            id: callLayer
            objectName: "callLayer"
            anchors.fill: parent
            z: root.sessionLocked ? 305 : 59
            controller: root.callController
            contacts: Contacts {}
            locked: root.sessionLocked
            screenOff: root.screenOff
            backdrop: root.backdropItem
            safeTop: statusBar.height
            accent: Applets.Appearance.accent
            reduceMotion: root.reduceMotion
            onArrived: {
                root.screenOff = false
                root.makeRoomForCall()
            }
            onCoveringChanged: {
                if (covering)
                    root.makeRoomForCall()
                Qt.callLater(root.restoreInputFocus)
            }
        }

        PowerMenu {
            id: powerMenu
            objectName: "powerMenu"
            anchors.fill: parent
            z: 310
            wallpaperSource: wallpaperImage.source
            wallpaperFillMode: wallpaperImage.fillMode
            accent: Applets.Appearance.accent
            reduceMotion: root.reduceMotion
            onChosen: action => root.choosePowerAction(action)
            onDismissed: root.restoreInputFocus()
        }

        VolumePanel {
            id: volumePanel
            objectName: "volumePanel"
            z: 315
            unit: Math.min(Math.min(oceanScreen.width, oceanScreen.height) / 390,
                           Math.max(oceanScreen.width, oceanScreen.height) / 694)
            x: oceanScreen.width - width - 10 * unit
            y: Math.min(150 * oceanScreen.height / 694, oceanScreen.height - height - 10 * unit)
            volume: root.quickMenuBackend ? root.quickMenuBackend.volume : 0
            accent: Applets.Appearance.accent
            reduceMotion: root.reduceMotion
        }

        Rectangle {
            objectName: "qaGraphicsProbe"
            visible: qaGraphicsDiagnostics
            z: 10000
            x: 12
            y: 92
            width: 136
            height: 72
            radius: 8
            border.width: 2
            border.color: "white"

            Text {
                anchors.centerIn: parent
                text: "OCEAN QA " + root.installedApps.length + "/3 "
                    + (drawerSheet.open ? "OPEN" : "HOME")
                color: "black"
                font.pixelSize: 13
                font.bold: true
            }

            color: root.qaLaunchTargetCount === 2 && root.qaDrawerReady
                ? "#d000ff70" : "#d0ff5050"

            TapHandler {
                onTapped: console.info("OCEAN_QA visible-probe-tapped")
            }
        }
    }
}
