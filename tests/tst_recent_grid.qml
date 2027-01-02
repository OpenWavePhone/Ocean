import QtQuick
import QtTest
import ".."

Item {
    id: scene
    width: 768; height: 1100
    Rectangle { anchors.fill: parent; color: "#eeeeee" }
    ListModel { id: apps }
    QtObject {
        id: controller
        signal terminationFailed(string appId, string message)
    }
    RecentAppGrid {
        id: grid
        x: 32; y: 100; width: 704; height: 700
        model: apps; viewportItem: scene; appController: controller
        reduceMotion: true
    }
    SignalSpy { id: activation; target: grid; signalName: "activated" }
    SignalSpy { id: termination; target: grid; signalName: "terminationRequested" }
    SignalSpy { id: dismissal; target: grid; signalName: "dismissed" }
    TestCase {
        name: "RecentAppGrid"
        when: windowShown
        function populate(count) {
            apps.clear()
            for (let i = 0; i < count; ++i)
                apps.append({appId: "app" + i, title: "Application " + i,
                    iconSource: "", previewUrl: "", revealed: true})
            grid.forceLayout()
            wait(30)
        }
        function card(index) { return findChild(grid, "recentCard_app" + index) }
        function init() {
            grid.width = 704; grid.height = 700; grid.interactionEnabled = true
            grid.contentY = 0; activation.clear(); termination.clear(); dismissal.clear()
            populate(3)
        }
        function cleanup() { grid.cancelFlick(); apps.clear() }
        function part(index, name) { return findChild(findChild(card(index), "coverArt"), name) }
        function test_every_app_gets_a_tinted_cover() {
            for (let index = 0; index < 3; ++index) {
                verify(part(index, "tintedCover").visible)
                compare(part(index, "coverTitle").text, "Application " + index)
                verify(!part(index, "coverHeadline").visible)
                verify(!part(index, "coverDetail").visible)
            }
        }
        function test_cover_content_follows_its_app() {
            grid.covers = {app1: {style: "tinted", headline: "12 + 4", detail: "16", accent: "#d85206"}}
            wait(10)
            compare(part(1, "coverHeadline").text, "12 + 4")
            compare(part(1, "coverDetail").text, "16")
            compare(findChild(card(1), "coverArt").accent, Qt.color("#d85206"))
            compare(part(0, "coverHeadline").text, "")
            grid.covers = {}
            wait(10)
            compare(part(1, "coverHeadline").text, "")
        }
        function test_cover_styles() {
            grid.covers = {app0: {style: "page", headline: "A page", detail: "example.org"},
                app1: {style: "picture"},
                app2: {style: "picture", picture: "image://missing/1"}}
            wait(10)
            verify(part(0, "pageCover").visible && !part(0, "tintedCover").visible)
            verify(part(1, "tintedCover").visible && !part(1, "pictureCover").visible)
            verify(part(2, "pictureCover").visible && !part(2, "tintedCover").visible)
            grid.covers = {}
        }
        function test_list_cover_shows_rows_that_fit() {
            const lines = []
            for (let i = 0; i < 12; ++i)
                lines.push({text: "Row " + i, value: i ? "" : "42", marker: ""})
            grid.covers = {app0: {style: "list", headline: "Folder", detail: "12 items", lines: lines}}
            wait(10)
            verify(part(0, "listCover").visible)
            compare(part(0, "listHeadline").text, "Folder")
            verify(part(0, "coverLine0") !== null)
            const art = findChild(card(0), "coverArt")
            let shown = 0
            while (part(0, "coverLine" + shown) !== null)
                ++shown
            verify(shown > 0 && shown < 12)
            const last = part(0, "coverLine" + (shown - 1))
            verify(last.mapToItem(art, 0, last.height).y <= art.height)
            grid.covers = {}
            wait(10)
            verify(!part(0, "listCover").visible)
        }
        function test_page_cover_shows_the_capture() {
            grid.covers = {app0: {style: "page", headline: "A page", picture: "image://missing/2"}}
            wait(10)
            verify(part(0, "pageCapture").visible)
            grid.covers = {app0: {style: "page", headline: "A page"}}
            wait(10)
            verify(!part(0, "pageCapture").visible)
            grid.covers = {}
        }
        function test_two_columns_then_next_row() {
            const a = card(0).mapToItem(grid, 0, 0)
            const b = card(1).mapToItem(grid, 0, 0)
            const c = card(2).mapToItem(grid, 0, 0)
            compare(a.y, b.y); compare(a.x, c.x)
            compare(b.x - a.x, grid.cellWidth)
            compare(c.y - a.y, grid.cellHeight)
            verify(a.x >= 0 && b.x + card(1).width <= grid.width)
        }
        function test_two_columns_after_resizing() {
            for (const width of [330, 520, 704, 1000]) {
                grid.width = width; grid.forceLayout(); wait(10)
                compare(card(0).mapToItem(grid, 0, 0).y, card(1).mapToItem(grid, 0, 0).y)
                compare(card(2).mapToItem(grid, 0, 0).y, grid.cellHeight)
                verify(card(0).width + 34 <= grid.cellWidth)
                verify(card(1).mapToItem(grid, card(1).width, 0).x <= grid.width)
            }
        }
        function test_a_mouse_wheel_scrolls_vertically() {
            populate(12)
            verify(grid.contentHeight > grid.height)
            mouseWheel(grid, 350, 250, 0, -360)
            tryVerify(() => grid.contentY > 0)
            compare(grid.contentX, 0)
        }
        function test_drag_on_card_scrolls_without_activation() {
            populate(12)
            mouseDrag(card(0), 100, 300, 0, -220, Qt.LeftButton)
            tryVerify(() => grid.contentY > 0)
            compare(grid.contentX, 0); compare(activation.count, 0); compare(termination.count, 0)
        }
        function test_scrolled_card_activation_uses_visible_origin() {
            populate(12)
            grid.positionViewAtIndex(6, GridView.Beginning); grid.forceLayout(); wait(20)
            const target = card(6)
            verify(target !== null)
            const origin = target.mapToItem(scene, 0, 0)
            verify(origin.y >= grid.y && origin.y < grid.y + grid.height)
            mouseClick(target, 100, 100)
            compare(activation.count, 1)
            compare(activation.signalArguments[0][0], "app6")
            compare(activation.signalArguments[0][1], target)
        }
        function test_touch_drag_scrolls_without_activation() {
            populate(12)
            const touch = touchEvent(grid)
            touch.press(0, grid, 150, 360).commit()
            for (let i = 1; i <= 12; ++i) {
                touch.move(0, grid, 150, 360 - i * 20).commit()
                wait(16)
            }
            touch.release(0, grid, 150, 120).commit()
            tryVerify(() => grid.contentY > 0)
            compare(grid.contentX, 0); compare(activation.count, 0); compare(termination.count, 0)
        }
        function test_removal_reflows_rows() {
            apps.remove(0); grid.forceLayout(); wait(20)
            compare(card(1).mapToItem(grid, 0, 0).y, card(2).mapToItem(grid, 0, 0).y)
            verify(card(1).x < card(2).mapToItem(grid, 0, 0).x)
        }
        function test_card_rect_matches_the_card_in_the_target_space() {
            const rect = grid.cardRect(1, scene)
            const card1 = card(1)
            const point = card1.mapToItem(scene, 0, 0)
            compare(rect.x, point.x)
            compare(rect.y, point.y)
            compare(rect.width, card1.width)
            compare(rect.height, card1.height)
            compare(grid.cardRect(99, scene).width, 0)
        }
        function test_disabled_card_does_not_activate() {
            grid.interactionEnabled = false
            mouseClick(card(0), 100, 100)
            compare(activation.count, 0)
        }
        function test_pulse_keeps_all_edges_inside_viewport_data() {
            return [{tag: "first row", count: 3, index: 0},
                    {tag: "right column", count: 3, index: 1},
                    {tag: "scrolled row", count: 12, index: 6}]
        }
        function test_pulse_keeps_all_edges_inside_viewport(data) {
            populate(data.count)
            grid.positionViewAtIndex(data.index, GridView.Beginning)
            grid.forceLayout()
            grid.reduceMotion = false
            const target = card(data.index)
            const visual = findChild(target, "recentCardVisual")
            const viewport = findChild(grid, "recentAppViewport")
            mousePress(target, 100, 100)
            try {
                tryCompare(target, "armed", true, 3500)
                let expanded = false
                for (let i = 0; i < 20; ++i) {
                    wait(40)
                    expanded = expanded || visual.scale > 1.03
                    const topLeft = visual.mapToItem(viewport, 0, 0)
                    const bottomRight = visual.mapToItem(viewport, visual.width, visual.height)
                    verify(topLeft.x >= 0 && topLeft.y >= 0,
                           "The pulse must not clip the top or left edge")
                    verify(bottomRight.x <= viewport.width && bottomRight.y <= viewport.height,
                           "The pulse must not clip the bottom or right edge")
                    if (visual.scale > 1.03) {
                        const origin = visual.mapToItem(scene, visual.width / 2, 0)
                        const image = grabImage(scene)
                        verify(!Qt.colorEqual(image.pixel(Math.round(origin.x), Math.ceil(origin.y) + 2),
                                              "#eeeeee"),
                               "The expanded top edge must actually render beyond the scrolling area")
                    }
                }
                verify(expanded)
            } finally {
                mouseRelease(target, 100, 100)
                grid.reduceMotion = true
            }
        }
        function test_scrolled_content_stays_clipped() {
            populate(12)
            const viewport = findChild(grid, "recentAppViewport")
            const outside = viewport.mapToItem(scene, viewport.width / 4, viewport.height + 3)
            const image = grabImage(scene)
            verify(Qt.colorEqual(image.pixel(Math.round(outside.x), Math.round(outside.y)), "#eeeeee"))
        }
        function test_hold_dismissal_and_failed_termination_recovery() {
            const target = card(0)
            target.reduceMotion = false
            mousePress(target, 100, 100); wait(target.holdDuration + 100)
            verify(target.armed)
            mouseMove(target, -150, 100, 20)
            compare(termination.count, 1) // while the card is still there
            compare(dismissal.count, 0)
            compare(termination.signalArguments[0][0], "app0")
            controller.terminationFailed("app0", "Try again")
            compare(target.terminating, false)
            mouseRelease(target, -150, 100)
            compare(activation.count, 0)
            wait(600)
            compare(dismissal.count, 0) // the card came back
        }
        function test_dismissed_once_the_card_is_gone_data() {
            return [{tag: "flies out", reduced: false}, {tag: "reduced motion", reduced: true}]
        }
        function test_dismissed_once_the_card_is_gone(data) {
            const target = card(1)
            target.reduceMotion = data.reduced
            const visual = findChild(target, "recentCardVisual")
            mousePress(target, 100, 100); wait(target.holdDuration + 100)
            mouseMove(target, -150, 100, 20)
            mouseRelease(target, -150, 100)
            compare(termination.count, 1)
            tryCompare(dismissal, "count", 1)
            compare(dismissal.signalArguments[0][0], "app1")
            verify(visual.x < -visual.width)
            compare(termination.count, 1)
            compare(activation.count, 0)
        }
        function test_reduced_motion_hold_does_not_pulse() {
            const target = card(0)
            const visual = findChild(target, "recentCardVisual")
            target.reduceMotion = true
            mousePress(target, 100, 100)
            wait(target.holdDuration + 100)
            verify(target.armed)
            compare(visual.scale, 1)
            mouseRelease(target, 100, 100)
            tryCompare(target, "armed", false)
        }
    }
}
