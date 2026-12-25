import Foundation

// Equal spacing between marks gives quieter levels more room on the rail.
enum FaderScale {
    static let decibels: [Double] = [0, -6, -12, -18, -24, -36, -48, -60]
    static let quietestLevel = pow(10, decibels.last! / 20)

    static func position(for level: Double) -> Double {
        let level = min(1, max(0, level))
        let intervals = Double(decibels.count)
        if level <= quietestLevel {
            return (intervals - level / quietestLevel) / intervals
        }
        let db = 20 * log10(level)
        for index in 0..<(decibels.count - 1) {
            let upper = decibels[index]
            let lower = decibels[index + 1]
            if db >= lower {
                return (Double(index) + (upper - db) / (upper - lower)) / intervals
            }
        }
        return 1
    }

    static func level(at position: Double) -> Double {
        let scaled = min(1, max(0, position)) * Double(decibels.count)
        let index = min(Int(scaled), decibels.count - 1)
        let fraction = scaled - Double(index)
        if index == decibels.count - 1 {
            return quietestLevel * (1 - fraction)
        }
        let db = decibels[index] + (decibels[index + 1] - decibels[index]) * fraction
        return pow(10, db / 20)
    }

    static func label(for level: Double) -> String {
        guard level > 0 else { return "−∞ dB" }
        let db = 20 * log10(level)
        return "\(db.formatted(.number.precision(.fractionLength(1)))) dB"
    }
}
