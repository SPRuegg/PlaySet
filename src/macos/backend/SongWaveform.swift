import Foundation

struct LoadedSection: Identifiable, Sendable {
    let id: String
    let name: String
    let start: Double
    let end: Double

    init(_ section: PSSectionInfo) {
        id = String(cString: section.id)
        name = String(cString: section.name)
        start = section.start_seconds
        end = section.end_seconds
    }
}

struct WaveformBucket: Sendable {
    let minimum: Double
    let maximum: Double
}

struct SongWaveform: Sendable {
    let entryID: UInt64
    let sampleRate: Double
    let totalFrames: Int64
    let framesPerBucket: Int64
    let buckets: [WaveformBucket]
    let peak: Double
    let fromCache: Bool

    init(_ result: PSWaveformResult) {
        entryID = result.entry_id
        sampleRate = result.sample_rate
        totalFrames = result.total_frames
        framesPerBucket = result.frames_per_bucket
        buckets = UnsafeBufferPointer(start: result.buckets, count: result.bucket_count).map {
            WaveformBucket(minimum: $0.minimum, maximum: $0.maximum)
        }
        peak = result.peak
        fromCache = result.from_cache
    }
}

enum WaveformResult: Sendable {
    case ready(SongWaveform)
    case cancelled
    case failed(String)

    var failureMessage: String? {
        switch self {
        case .ready: nil
        case .cancelled: "Waveform preparation was cancelled."
        case let .failed(message): message
        }
    }
}

private final class WaveformCompletion: Sendable {
    let continuation: CheckedContinuation<WaveformResult, Never>

    init(_ continuation: CheckedContinuation<WaveformResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishWaveformRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSWaveformResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<WaveformCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    switch value.status {
    case PSWaveformStatusReady:
        completion.continuation.resume(returning: .ready(SongWaveform(value)))
    case PSWaveformStatusCancelled:
        completion.continuation.resume(returning: .cancelled)
    default:
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The song waveform could not be prepared."))
    }
}

// Cancellation can arrive before the C API returns its request ID.
private final class WaveformCancellation: @unchecked Sendable {
    private let lock = NSLock()
    private let backend: OpaquePointer
    private var requestID: UInt64 = 0
    private var cancelled = false

    init(_ backend: OpaquePointer) { self.backend = backend }

    func register(_ id: UInt64) {
        lock.lock()
        requestID = id
        let shouldCancel = cancelled
        lock.unlock()
        if shouldCancel, id != 0 { ps_backend_cancel_waveform(backend, id) }
    }

    func cancel() {
        lock.lock()
        cancelled = true
        let id = requestID
        lock.unlock()
        if id != 0 { ps_backend_cancel_waveform(backend, id) }
    }
}

nonisolated func requestWaveform(_ backend: OpaquePointer, entryID: UInt64) async -> WaveformResult {
    guard !Task.isCancelled else { return .cancelled }
    let cancellation = WaveformCancellation(backend)
    let result: WaveformResult = await withTaskCancellationHandler {
        await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(WaveformCompletion(continuation))
            let id = ps_backend_waveform(backend, entryID, finishWaveformRequest, context.toOpaque())
            cancellation.register(id)
            if id == 0 {
                context.release()
                continuation.resume(returning: .failed("The waveform request could not be started. Please try again."))
            }
        }
    } onCancel: {
        cancellation.cancel()
    }
    return Task.isCancelled ? .cancelled : result
}
