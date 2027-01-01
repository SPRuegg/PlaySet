import SwiftUI

struct WaveformTile: Sendable {
    let start: CGFloat
    let path: Path
}

struct WaveformDrawing: Sendable {
    let width: CGFloat
    let tileWidth: CGFloat
    let tiles: [WaveformTile]

    nonisolated static func prepare(_ waveform: SongWaveform) -> WaveformDrawing? {
        guard !Task.isCancelled, waveform.totalFrames > 0, waveform.sampleRate > 0 else { return nil }
        let seconds = Double(waveform.totalFrames) / waveform.sampleRate
        let width = seconds * Double(TrackTimelineLayout.pointsPerSecond)
        guard waveform.peak > 0, !waveform.buckets.isEmpty else {
            return WaveformDrawing(width: CGFloat(width), tileWidth: TrackTimelineLayout.tileWidth, tiles: [])
        }
        let columns = reduce(waveform, duration: seconds)
        guard !Task.isCancelled, !columns.isEmpty else { return nil }
        let columnWidth = width / Double(columns.count)
        let columnsPerTile = max(1, Int(min(Double(columns.count),
            floor(Double(TrackTimelineLayout.tileWidth) / columnWidth))))
        let tileWidth = Double(columnsPerTile) * columnWidth
        let amplitude = 0.45 / waveform.peak
        var tiles: [WaveformTile] = []
        for first in stride(from: 0, to: columns.count, by: columnsPerTile) {
            guard !Task.isCancelled else { return nil }
            let last = min(first + columnsPerTile, columns.count)
            var path = Path()
            path.move(to: CGPoint(x: 0, y: 0.5 - columns[first].maximum * amplitude))
            for column in first..<last {
                let x = Double(column - first) * columnWidth
                let y = 0.5 - columns[column].maximum * amplitude
                path.addLine(to: CGPoint(x: x, y: y))
                path.addLine(to: CGPoint(x: x + columnWidth, y: y))
            }
            for column in (first..<last).reversed() {
                let x = Double(column - first) * columnWidth
                let y = 0.5 - columns[column].minimum * amplitude
                path.addLine(to: CGPoint(x: x + columnWidth, y: y))
                path.addLine(to: CGPoint(x: x, y: y))
            }
            path.closeSubpath()
            tiles.append(WaveformTile(start: CGFloat(Double(first) * columnWidth), path: path))
        }
        return WaveformDrawing(width: CGFloat(width), tileWidth: CGFloat(tileWidth), tiles: tiles)
    }

    private nonisolated static func reduce(_ waveform: SongWaveform, duration: Double) -> [WaveformBucket] {
        let count = min(waveform.buckets.count,
                        max(1, Int(ceil(duration * Double(TrackTimelineLayout.pointsPerSecond) * 2))))
        let framesPerColumn = Double(waveform.totalFrames) / Double(count)
        let framesPerBucket = Double(waveform.framesPerBucket)
        var columns: [WaveformBucket] = []
        columns.reserveCapacity(count)
        for column in 0..<count {
            guard !Task.isCancelled else { return [] }
            let first = min(waveform.buckets.count, Int(floor(Double(column) * framesPerColumn / framesPerBucket)))
            let last = min(waveform.buckets.count, Int(ceil(Double(column + 1) * framesPerColumn / framesPerBucket)))
            var minimum = 0.0
            var maximum = 0.0
            for index in first..<last {
                minimum = min(minimum, waveform.buckets[index].minimum)
                maximum = max(maximum, waveform.buckets[index].maximum)
            }
            columns.append(WaveformBucket(minimum: minimum, maximum: maximum))
        }
        return columns
    }
}
