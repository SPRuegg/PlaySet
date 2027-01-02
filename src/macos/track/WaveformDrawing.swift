import SwiftUI

struct WaveformTile: Sendable {
    let start: CGFloat
    let width: CGFloat
    let image: CGImage
}

struct SectionWaveformDrawing: Sendable {
    let sectionID: String?
    let sourceStart: Double
    let sourceEnd: Double
    let width: CGFloat
    let tileWidth: CGFloat
    let tiles: [WaveformTile]
}

struct WaveformDrawing: Sendable {
    let width: CGFloat
    let sections: [String: SectionWaveformDrawing]
    let unsectioned: [SectionWaveformDrawing]

    func visibleUnsectioned(from: Double, to: Double) -> ArraySlice<SectionWaveformDrawing> {
        var lower = 0
        var upper = unsectioned.count
        while lower < upper {
            let middle = lower + (upper - lower) / 2
            if unsectioned[middle].sourceEnd < from { lower = middle + 1 }
            else { upper = middle }
        }
        let first = lower
        while lower < unsectioned.count && unsectioned[lower].sourceStart <= to { lower += 1 }
        return unsectioned[first..<lower]
    }

    nonisolated static func prepare(_ waveform: SongWaveform,
                                   sections: [LoadedSection]) -> WaveformDrawing? {
        guard !Task.isCancelled, waveform.totalFrames > 0, waveform.sampleRate > 0,
              waveform.framesPerBucket > 0 else { return nil }
        let duration = Double(waveform.totalFrames) / waveform.sampleRate
        var named: [String: SectionWaveformDrawing] = [:]
        var unsectioned: [SectionWaveformDrawing] = []
        var cursor = 0.0
        for section in sections {
            let start = max(0, section.start)
            let end = min(duration, section.end)
            guard end > start else { continue }
            if start > cursor {
                guard let gap = prepareRange(waveform, id: nil, start: cursor, end: start) else { return nil }
                unsectioned.append(gap)
            }
            guard let drawing = prepareRange(waveform, id: section.id, start: start, end: end) else { return nil }
            named[section.id] = drawing
            cursor = end
        }
        if cursor < duration {
            guard let gap = prepareRange(waveform, id: nil, start: cursor, end: duration) else { return nil }
            unsectioned.append(gap)
        }
        return WaveformDrawing(width: CGFloat(duration) * TrackTimelineLayout.pointsPerSecond,
                               sections: named, unsectioned: unsectioned)
    }

    private nonisolated static func prepareRange(_ waveform: SongWaveform, id: String?,
                                                start: Double, end: Double) -> SectionWaveformDrawing? {
        guard !Task.isCancelled else { return nil }
        let width = (end - start) * Double(TrackTimelineLayout.pointsPerSecond)
        let empty = SectionWaveformDrawing(sectionID: id, sourceStart: start, sourceEnd: end,
                                          width: CGFloat(width), tileWidth: TrackTimelineLayout.tileWidth, tiles: [])
        guard waveform.peak > 0, !waveform.buckets.isEmpty else { return empty }
        let columns = reduce(waveform, start: start, end: end)
        guard !Task.isCancelled, !columns.isEmpty else { return nil }
        let columnWidth = width / Double(columns.count)
        let columnsPerTile = max(1, Int(min(Double(columns.count),
            floor(Double(TrackTimelineLayout.tileWidth) / columnWidth))))
        let tileWidth = Double(columnsPerTile) * columnWidth
        var tiles: [WaveformTile] = []
        for first in stride(from: 0, to: columns.count, by: columnsPerTile) {
            guard !Task.isCancelled else { return nil }
            let last = min(first + columnsPerTile, columns.count)
            guard let image = rasterize(columns[first..<last], peak: waveform.peak) else { return nil }
            tiles.append(WaveformTile(start: CGFloat(Double(first) * columnWidth),
                                      width: CGFloat(Double(last - first) * columnWidth), image: image))
        }
        return SectionWaveformDrawing(sectionID: id, sourceStart: start, sourceEnd: end,
                                      width: CGFloat(width), tileWidth: CGFloat(tileWidth), tiles: tiles)
    }

    private nonisolated static func rasterize(_ columns: ArraySlice<WaveformBucket>, peak: Double) -> CGImage? {
        let height = 512
        guard let bitmap = CGContext(data: nil, width: columns.count, height: height, bitsPerComponent: 8,
                                     bytesPerRow: columns.count, space: nil,
                                     bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.alphaOnly.rawValue)) else { return nil }
        bitmap.setFillColor(gray: 1, alpha: 1)
        let amplitude = Double(height) * 0.45 / peak
        let center = Double(height) / 2
        for (index, column) in columns.enumerated() {
            let bottom = center + column.minimum * amplitude
            let top = center + column.maximum * amplitude
            if top > bottom {
                bitmap.fill(CGRect(x: Double(index), y: bottom, width: 1, height: top - bottom))
            }
        }
        return bitmap.makeImage()
    }

    private nonisolated static func reduce(_ waveform: SongWaveform,
                                          start: Double, end: Double) -> [WaveformBucket] {
        let framesPerBucket = Double(waveform.framesPerBucket)
        let first = min(waveform.buckets.count, Int(floor(start * waveform.sampleRate / framesPerBucket)))
        let last = min(waveform.buckets.count, Int(ceil(end * waveform.sampleRate / framesPerBucket)))
        let count = min(last - first,
                        max(1, Int(ceil((end - start) * Double(TrackTimelineLayout.pointsPerSecond) * 2))))
        guard count > 0 else { return [] }
        var columns: [WaveformBucket] = []
        columns.reserveCapacity(count)
        for column in 0..<count {
            guard !Task.isCancelled else { return [] }
            let from = (start + (end - start) * Double(column) / Double(count)) * waveform.sampleRate
            let to = (start + (end - start) * Double(column + 1) / Double(count)) * waveform.sampleRate
            let firstBucket = max(first, Int(floor(from / framesPerBucket)))
            let lastBucket = min(last, Int(ceil(to / framesPerBucket)))
            var minimum = 0.0
            var maximum = 0.0
            for index in firstBucket..<lastBucket {
                minimum = min(minimum, waveform.buckets[index].minimum)
                maximum = max(maximum, waveform.buckets[index].maximum)
            }
            columns.append(WaveformBucket(minimum: minimum, maximum: maximum))
        }
        return columns
    }
}
