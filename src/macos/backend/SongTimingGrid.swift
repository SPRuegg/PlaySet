import Foundation

struct SongTimingTick: Sendable {
    let seconds: Double
    let measure: Bool
}

// Native data is immutable, and every query uses its own output buffer.
final class SongTimingGrid: @unchecked Sendable {
    private let native: OpaquePointer

    init?(copying grid: OpaquePointer?) {
        guard let grid, let copy = ps_timing_grid_copy(grid) else { return nil }
        native = copy
    }

    deinit { ps_timing_grid_destroy(native) }

    func ticks(from: Double, to: Double) -> [SongTimingTick] {
        withUnsafeTemporaryAllocation(of: PSTimingTick.self, capacity: Int(PS_TIMING_GRID_MAX_TICKS)) { buffer in
            let count = ps_timing_grid_ticks(native, from, to, buffer.baseAddress, buffer.count)
            return UnsafeBufferPointer(start: buffer.baseAddress, count: count).map {
                SongTimingTick(seconds: $0.seconds, measure: $0.measure)
            }
        }
    }
}
