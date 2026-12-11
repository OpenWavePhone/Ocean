import QtQuick
import QtTest
import "../Motion.js" as Motion

TestCase {
    name: "Motion"

    function test_settle_duration_stays_inside_the_tiers() {
        compare(Motion.settleDuration(0, 0), 180)
        compare(Motion.settleDuration(1, 0), 360)
        verify(Motion.settleDuration(0.5, 0) > 180 && Motion.settleDuration(0.5, 0) < 360)
        compare(Motion.settleDuration(2, 0), 360)
        compare(Motion.settleDuration(-1, 0), 180)
    }

    function test_a_fast_release_settles_sooner_than_a_slow_one() {
        verify(Motion.settleDuration(0.6, 4) < Motion.settleDuration(0.6, 0.2))
        compare(Motion.settleDuration(0.6, 100), 150)
    }

    function test_direction_of_release_does_not_change_the_duration() {
        compare(Motion.settleDuration(0.6, 3), Motion.settleDuration(0.6, -3))
    }

    function test_projection_follows_the_release_velocity() {
        verify(Motion.projected(0.3, 2) >= 0.5)
        verify(Motion.projected(0.7, -2) < 0.5)
        compare(Motion.projected(0.4, 0), 0.4)
    }

    function test_reduced_motion_uses_one_crossfade() {
        compare(Motion.duration(220, true), Motion.reducedFade)
        compare(Motion.duration(220, false), 220)
    }
}
