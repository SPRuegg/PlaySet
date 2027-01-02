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
    let sections: [LoadedSection]

    var body: some View {
        ZStack {
            TimelineView(.animation(minimumInterval: 1.0 / 60, paused: playback.status != .playing)) { _ in
                TimelineFrame(duration: duration, position: displayedPosition, drawing: drawing,
                              grid: grid, sections: sections)
            }
            .padding(.top, TrackTimelineLayout.topSpace)
            PlaybackNeedle()
                .fill(Color(white: 238 / 255))
                .accessibilityHidden(true)
        }
        .clipped()
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Song waveform")
        .accessibilityValue(positionDescription)
        .allowsHitTesting(false)
    }

    private var positionDescription: String {
        let description = "Position \(Int(max(0, playback.position))) of \(Int(duration)) seconds"
        var lower = 0
        var upper = sections.count
        while lower < upper {
            let middle = lower + (upper - lower) / 2
            if sections[middle].start <= playback.position { lower = middle + 1 }
            else { upper = middle }
        }
        guard lower > 0 else { return description }
        let section = sections[lower - 1]
        let atEnd = playback.position == duration && section.end == duration
        guard playback.position < section.end || atEnd else { return description }
        return "\(description), section \(section.name)"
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
    let sections: [LoadedSection]

    var body: some View {
        Canvas { context, size in
            let left = TrackTimelineLayout.needleInset - CGFloat(position) * TrackTimelineLayout.pointsPerSecond
            let width = drawing?.width ?? CGFloat(duration) * TrackTimelineLayout.pointsPerSecond
            let height = size.height - TrackTimelineLayout.verticalInset * 2
            guard width > 0, height > 0 else { return }
            let frame = CGRect(x: left, y: TrackTimelineLayout.verticalInset, width: width, height: height)
            let outline = Path(roundedRect: frame, cornerRadius: min(TrackTimelineLayout.frameRadius, width / 2))
            context.fill(outline, with: .color(Color(white: 27 / 255)))
            let frames = visibleFrames(in: frame, viewport: size.width)
            let viewport = frame.intersection(CGRect(origin: .zero, size: size))
            guard !viewport.isNull, !viewport.isEmpty else { return }
            for section in frames { section.drawBackground(in: &context) }
            var clipped = context
            clipped.clip(to: outline)
            var baseline = Path()
            baseline.move(to: CGPoint(x: viewport.minX, y: frame.midY))
            baseline.addLine(to: CGPoint(x: viewport.maxX, y: frame.midY))
            clipped.stroke(baseline, with: .color(Color(white: 85 / 255)), lineWidth: 1)
            if let drawing {
                for section in frames {
                    guard let id = section.section?.id, let waveform = drawing.sections[id] else { continue }
                    var scoped = clipped
                    scoped.clip(to: section.outline)
                    drawWaveform(waveform, context: &scoped, frame: section.rect,
                                 viewport: section.rect.intersection(viewport))
                }
                let scale = Double(TrackTimelineLayout.pointsPerSecond)
                let from = max(0, Double(viewport.minX - frame.minX) / scale)
                let to = min(duration, Double(viewport.maxX - frame.minX) / scale)
                for waveform in drawing.visibleUnsectioned(from: from, to: to) {
                    let range = CGRect(x: frame.minX + CGFloat(waveform.sourceStart) * TrackTimelineLayout.pointsPerSecond,
                                       y: frame.minY, width: waveform.width, height: frame.height)
                    drawWaveform(waveform, context: &clipped, frame: range, viewport: range.intersection(viewport))
                }
            }
            if let grid { drawGrid(grid, context: &clipped, frame: frame, viewport: viewport) }
            for section in frames { section.drawBorder(in: &context) }
            for section in frames { section.drawName(in: &context) }
        }
    }

    private func visibleFrames(in frame: CGRect, viewport: CGFloat) -> [SectionFrame] {
        guard !sections.isEmpty else { return [SectionFrame(section: nil, rect: frame, active: false)] }
        let scale = Double(TrackTimelineLayout.pointsPerSecond)
        let from = max(0, Double(-frame.minX) / scale)
        let to = min(duration, Double(viewport - frame.minX) / scale)
        var lower = 0
        var upper = sections.count
        while lower < upper {
            let middle = lower + (upper - lower) / 2
            if sections[middle].end < from { lower = middle + 1 }
            else { upper = middle }
        }
        var frames: [SectionFrame] = []
        for section in sections[lower...] {
            if section.start > to { break }
            let start = max(0, section.start)
            let end = min(duration, section.end)
            guard end > start else { continue }
            let rect = CGRect(x: frame.minX + CGFloat(start) * TrackTimelineLayout.pointsPerSecond,
                              y: frame.minY, width: CGFloat(end - start) * TrackTimelineLayout.pointsPerSecond,
                              height: frame.height)
            let active = position >= start && (position < end || (position == duration && end == duration))
            frames.append(SectionFrame(section: section, rect: rect, active: active))
        }
        return frames
    }

    private func drawGrid(_ grid: SongTimingGrid, context: inout GraphicsContext,
                          frame: CGRect, viewport: CGRect) {
        let scale = Double(TrackTimelineLayout.pointsPerSecond)
        let from = max(0, Double(viewport.minX - frame.minX) / scale)
        let to = min(duration, Double(viewport.maxX - frame.minX) / scale)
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

    private func drawWaveform(_ drawing: SectionWaveformDrawing, context: inout GraphicsContext,
                              frame: CGRect, viewport: CGRect) {
        guard !viewport.isNull, !viewport.isEmpty, !drawing.tiles.isEmpty, drawing.tileWidth > 0 else { return }
        let count = Double(drawing.tiles.count)
        let first = Int(min(count, max(0, floor(Double((viewport.minX - frame.minX) / drawing.tileWidth)))))
        let last = Int(min(count, max(0, ceil(Double((viewport.maxX - frame.minX) / drawing.tileWidth)))))
        guard first < last else { return }
        for index in first..<last {
            let tile = drawing.tiles[index]
            var image = context.resolve(Image(decorative: tile.image, scale: 1).renderingMode(.template))
            image.shading = .color(Color(white: 141 / 255))
            context.draw(image, in: CGRect(x: frame.minX + tile.start, y: frame.minY,
                                          width: tile.width, height: frame.height))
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
