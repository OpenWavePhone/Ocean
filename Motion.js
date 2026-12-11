.pragma library

var fast = 120
var base = 220
var slow = 360
var reducedFade = 120
var pressScale = 0.92
var pressIn = 80
var pressOut = 200
var pulse = 420
var rowLag = 0.07
var projectionTime = 0.18
var coverRadius = 8
var coverPress = 0.97
var depthScale = 0.07
var depthDim = 0.6

function duration(normal, reduced) {
    return reduced ? reducedFade : normal
}

function clamp(value, low, high) {
    return Math.max(low, Math.min(high, value))
}

function settleDuration(remaining, velocity) {
    var distance = clamp(remaining, 0, 1)
    var speed = Math.abs(velocity || 0)
    var byDistance = 180 + 180 * distance
    var byVelocity = speed > 0.05 ? 1000 * distance / speed : byDistance
    return Math.round(clamp(Math.min(byDistance, byVelocity), 150, slow))
}

function projected(progress, velocity) {
    return progress + (velocity || 0) * projectionTime
}
