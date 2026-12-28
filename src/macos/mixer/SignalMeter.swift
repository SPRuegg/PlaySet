import SwiftUI

struct TrackSignalMeter: View {
    let workspace: SongWorkspace
    let trackID: Int
    let name: String

    var body: some View {
        let reading = workspace.signalReadings?.tracks.first { $0.id == trackID }?.preFader
        let peak = max(reading?.left.peak ?? 0, reading?.right.peak ?? 0)
        let rms = max(reading?.left.rms ?? 0, reading?.right.rms ?? 0)
        SignalMeter(label: "\(name) pre-fader signal", peak: peak, rms: rms,
                    active: reading != nil)
            .frame(width: 4)
            .frame(maxWidth: .infinity)
    }
}

struct MasterSignalMeter: View {
    let workspace: SongWorkspace

    var body: some View {
        let reading = workspace.signalReadings?.output
        HStack(spacing: 3) {
            SignalMeter(label: "Master left signal", peak: reading?.left.peak ?? 0,
                        rms: reading?.left.rms ?? 0, active: reading != nil)
            SignalMeter(label: "Master right signal", peak: reading?.right.peak ?? 0,
                        rms: reading?.right.rms ?? 0, active: reading != nil)
        }
        .frame(width: 9)
        .overlay(alignment: .top) {
            RoundedRectangle(cornerRadius: 1)
                .fill(workspace.outputClipping ? SignalMeterStyle.red : SignalMeterStyle.background)
                .frame(height: 4)
                .offset(y: -10)
                .accessibilityLabel("Output clipping")
                .accessibilityValue(workspace.outputClipping ? "Recent clipping" : "No clipping")
        }
        .frame(maxWidth: .infinity)
    }
}

private struct SignalMeter: View {
    let label: String
    let peak: Double
    let rms: Double
    let active: Bool

    var body: some View {
        SignalBar(peak: active ? fraction(peak) : 0, rms: active ? fraction(rms) : 0, active: active)
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(label)
            .accessibilityValue("Peak \(reading(peak)), RMS \(reading(rms))")
    }

    private func fraction(_ amplitude: Double) -> Double {
        guard amplitude.isFinite, amplitude > 0 else { return 0 }
        return 1 - FaderScale.position(for: amplitude)
    }

    private func reading(_ amplitude: Double) -> String {
        guard amplitude.isFinite, amplitude > 0 else { return "no signal" }
        let decibels = 20 * log10(amplitude)
        return "\(decibels.formatted(.number.precision(.fractionLength(1)))) dBFS"
    }
}

private struct SignalBar: View {
    let peak: Double
    let rms: Double
    let active: Bool
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var displayedPeak = 0.0
    @State private var displayedRMS = 0.0

    var body: some View {
        GeometryReader { geometry in
            ZStack(alignment: .top) {
                SignalMeterStyle.background
                SignalMeterStyle.gradient
                    .opacity(0.5)
                    .mask(alignment: .bottom) {
                        Rectangle().frame(height: geometry.size.height * displayedPeak)
                    }
                SignalMeterStyle.gradient
                    .mask(alignment: .bottom) {
                        Rectangle().frame(height: geometry.size.height * displayedRMS)
                    }
                Rectangle()
                    .fill(Color.white.opacity(0.85))
                    .frame(height: 1)
                    .position(x: geometry.size.width / 2,
                              y: min(geometry.size.height - 0.5,
                                     max(0.5, geometry.size.height * (1 - displayedPeak))))
                    .opacity(displayedPeak > 0 ? 1 : 0)
            }
            .clipShape(RoundedRectangle(cornerRadius: 1))
        }
        .onChange(of: [peak, rms, active ? 1 : 0], initial: true) { _, _ in
            let fallDuration = active ? 0.09 : 0.25
            withAnimation(!reduceMotion && peak < displayedPeak ? .linear(duration: fallDuration) : nil) {
                displayedPeak = peak
            }
            withAnimation(!reduceMotion && rms < displayedRMS ? .linear(duration: fallDuration) : nil) {
                displayedRMS = rms
            }
        }
    }
}

private enum SignalMeterStyle {
    static let background = Color(white: 9 / 255)
    static let green = Color(red: 69 / 255, green: 199 / 255, blue: 122 / 255)
    static let yellow = Color(red: 229 / 255, green: 195 / 255, blue: 87 / 255)
    static let red = Color(red: 223 / 255, green: 85 / 255, blue: 85 / 255)
    static let gradient = LinearGradient(stops: [
        .init(color: red, location: 0),
        .init(color: red, location: FaderScale.position(for: pow(10, -3.0 / 20))),
        .init(color: yellow, location: FaderScale.position(for: pow(10, -3.0 / 20))),
        .init(color: yellow, location: FaderScale.position(for: pow(10, -12.0 / 20))),
        .init(color: green, location: FaderScale.position(for: pow(10, -12.0 / 20))),
        .init(color: green, location: 1)
    ], startPoint: .top, endPoint: .bottom)
}
