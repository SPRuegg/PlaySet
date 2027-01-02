import SwiftUI

enum TrackTimelineLayout {
    static let pointsPerSecond: CGFloat = 36
    static let needleInset: CGFloat = 24
    static let tileWidth: CGFloat = 512
    static let topSpace: CGFloat = 16
    static let verticalInset: CGFloat = 12
    static let frameRadius: CGFloat = 14
    static let maximumPrediction = 0.1
}

struct TrackTimeline: View {
    let duration: Double
    let playback: PlaybackState
    let receivedAt: ContinuousClock.Instant
    let drawing: WaveformDrawing?
    let grid: SongTimingGrid?

    var body: some View {
        ZStack {
            TimelineView(.animation(minimumInterval: 1.0 / 60, paused: playback.status != .playing)) { _ in
                TimelineFrame(duration: duration, position: displayedPosition, drawing: drawing, grid: grid)
            }
            .padding(.top, TrackTimelineLayout.topSpace)
            PlaybackNeedle()
                .fill(Color(white: 238 / 255))
                .accessibilityHidden(true)
        }
        .clipped()
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Song waveform")
        .accessibilityValue("Position \(Int(max(0, playback.position))) of \(Int(duration)) seconds")
        .allowsHitTesting(false)
    }

    private var displayedPosition: Double {
        var seconds = playback.position
        if playback.status == .playing {
            let elapsed = receivedAt.duration(to: .now).components
            let interval = Double(elapsed.seconds) + Double(elapsed.attoseconds) / 1e18
            seconds += min(max(interval, 0), TrackTimelineLayout.maximumPrediction)
        }
        return min(max(seconds, 0), duration)
    }
}

private struct TimelineFrame: View {
    let duration: Double
    let position: Double
    let drawing: WaveformDrawing?
    let grid: SongTimingGrid?

    var body: some View {
        Canvas { context, size in
            let left = TrackTimelineLayout.needleInset - CGFloat(position) * TrackTimelineLayout.pointsPerSecond
            let width = drawing?.width ?? CGFloat(duration) * TrackTimelineLayout.pointsPerSecond
            let height = size.height - TrackTimelineLayout.verticalInset * 2
            guard width > 0, height > 0 else { return }
            let frame = CGRect(x: left, y: TrackTimelineLayout.verticalInset, width: width, height: height)
            let outline = Path(roundedRect: frame, cornerRadius: min(TrackTimelineLayout.frameRadius, width / 2))
            context.fill(outline, with: .color(Color(white: 27 / 255)))
            if let drawing {
                var clipped = context
                clipped.clip(to: outline)
                drawWaveform(drawing, context: &clipped, frame: frame, viewport: size.width)
            }
            if let grid {
                var clipped = context
                clipped.clip(to: outline)
                drawGrid(grid, context: &clipped, frame: frame, viewport: size.width)
            }
            context.stroke(outline, with: .color(Color(white: 64 / 255)), lineWidth: 1)
        }
    }

    private func drawGrid(_ grid: SongTimingGrid, context: inout GraphicsContext,
                          frame: CGRect, viewport: CGFloat) {
        let scale = Double(TrackTimelineLayout.pointsPerSecond)
        let from = max(0, Double(-frame.minX) / scale)
        let to = min(duration, Double(viewport - frame.minX) / scale)
        guard frame.height > 20 else { return }
        var beats = Path()
        var measures = Path()
        for tick in grid.ticks(from: from, to: to) {
            let x = frame.minX + CGFloat(tick.seconds) * TrackTimelineLayout.pointsPerSecond
            let top = CGPoint(x: x, y: frame.minY + 10)
            let bottom = CGPoint(x: x, y: frame.maxY - 10)
            if tick.measure {
                measures.move(to: top)
                measures.addLine(to: bottom)
            } else {
                beats.move(to: top)
                beats.addLine(to: bottom)
            }
        }
        context.stroke(beats, with: .color(.white.opacity(0.12)), lineWidth: 0.7)
        context.stroke(measures, with: .color(Color(white: 129 / 255)), lineWidth: 1.2)
    }

    private func drawWaveform(_ drawing: WaveformDrawing, context: inout GraphicsContext,
                              frame: CGRect, viewport: CGFloat) {
        var baseline = Path()
        baseline.move(to: CGPoint(x: max(0, frame.minX), y: frame.midY))
        baseline.addLine(to: CGPoint(x: min(viewport, frame.maxX), y: frame.midY))
        context.stroke(baseline, with: .color(Color(white: 85 / 255)), lineWidth: 1)
        guard !drawing.tiles.isEmpty, drawing.tileWidth > 0 else { return }
        let count = Double(drawing.tiles.count)
        let first = Int(min(count, max(0, floor(Double(-frame.minX / drawing.tileWidth)))))
        let last = Int(min(count, max(0, ceil(Double((viewport - frame.minX) / drawing.tileWidth)))))
        guard first < last else { return }
        for index in first..<last {
            let tile = drawing.tiles[index]
            var translated = context
            translated.translateBy(x: frame.minX + tile.start, y: frame.minY)
            translated.scaleBy(x: 1, y: frame.height)
            translated.fill(tile.path, with: .color(Color(white: 141 / 255)))
        }
    }
}

private struct PlaybackNeedle: Shape {
    func path(in rect: CGRect) -> Path {
        let x = TrackTimelineLayout.needleInset
        var path = Path(CGRect(x: x - 1, y: 8, width: 2, height: max(0, rect.height - 16)))
        path.move(to: CGPoint(x: x - 6, y: 8))
        path.addLine(to: CGPoint(x: x + 6, y: 8))
        path.addLine(to: CGPoint(x: x, y: 14))
        path.closeSubpath()
        return path
    }
}
