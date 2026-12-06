.pragma library

// This models the shape of each effect for the on-screen LEDs. The hub owns
// the timing and rendering of the physical LEDs.
function ledColor(effect, position, time, fanIndex, palette) {
    const phase = time * 0.33
    const shift = position - phase
    const pulse = cycle => (1 + Math.cos(2 * Math.PI * cycle)) / 2
    const mix = (left, right, ratio) => Qt.rgba(
        left.r + (right.r - left.r) * ratio,
        left.g + (right.g - left.g) * ratio,
        left.b + (right.b - left.b) * ratio, 1)
    const glow = (color, brightness) => Qt.alpha(color, 0.08 + brightness * 0.92)
    const trail = (offset, width) => Math.pow(1 - ((offset % 1) + 1) % 1, width)
    const hue = offset => ((offset % 1) + 1) % 1

    switch (effect) {
    case "gpu-external":
    case "off":
        return "transparent"
    case "static":
        return palette.first
    case "rainbow":
    case "pastelrainbow":
    case "spiralrainbow":
    case "pastelspiralrainbow": {
        const spiral = effect.includes("spiral")
        const pastel = effect.startsWith("pastel")
        return Qt.hsla(hue(shift + (spiral ? fanIndex * 0.14 + position : 0)),
                       pastel ? 0.68 : 0.90, pastel ? 0.72 : 0.53, 1)
    }
    case "gpu-blue":
        return "#0080ff"
    case "gpu-spectrum":
        return Qt.hsla(hue(phase), 0.90, 0.53, 1)
    case "gpu-runway":
        return Qt.hsla(hue(shift), 0.90, 0.22 + 0.38 * trail(shift, 4), 1)
    case "gpu-serial":
        return Qt.hsla(hue(Math.floor(shift * 5) / 5), 0.90, 0.53, 1)
    case "colorpulse":
        return glow(palette.first, pulse(phase))
    case "colorshift":
        return mix(palette.first, palette.last, pulse(phase))
    case "colorwarp":
        return Qt.hsla(hue(phase * 0.8 + fanIndex * 0.08), 0.82, 0.53, 1)
    case "wave":
        return glow(mix(palette.first, palette.last, pulse(shift)), 0.25 + 0.75 * pulse(shift))
    case "arc":
        return glow(palette.first, trail(shift, 6))
    case "circle":
        return glow(palette.first, pulse(shift))
    case "circleshift":
        return mix(palette.first, palette.last, pulse(shift))
    case "marquee":
        return glow(palette.first, pulse(shift * 3) > 0.48 ? 1 : 0)
    case "spinner":
        return glow(palette.first, trail(shift * 1.8, 10))
    case "rotator":
        return glow(palette.first, trail(shift * 2, 4))
    case "rotarystack":
        return glow(mix(palette.first, palette.last, position), Math.floor(pulse(shift) * 4) / 4)
    case "sequential":
        return glow(palette.first, pulse(phase - fanIndex * 0.16) > 0.52 ? 1 : 0)
    case "flickering":
        return glow(palette.first, 0.22 + 0.78 * pulse(phase * 7 + position * 9))
    case "storm":
        return glow(palette.last, Math.pow(pulse(phase * 4 + position * 5 + fanIndex), 12))
    case "rain":
        return glow(palette.first, trail(shift * 3 + fanIndex * 0.13, 13))
    case "nebula":
        return glow(mix(palette.first, palette.last, pulse(shift * 2)), 0.35 + 0.65 * pulse(position + phase))
    case "watercolor":
        return mix(palette.first, palette.last, pulse(position * 2 + phase * 0.5))
    case "gradient":
    case "cpu-temperature":
    case "gpu-temperature":
    case "liquid-temperature":
        return position <= 0.5 ? mix(palette.first, palette.middle, position * 2)
                               : mix(palette.middle, palette.last, (position - 0.5) * 2)
    default:
        return glow(palette.first, pulse(phase + position))
    }
}

function isAnimated(effect) {
    return !["off", "static", "gpu-blue", "gpu-external", "gradient", "cpu-temperature", "gpu-temperature", "liquid-temperature"].includes(effect)
}
