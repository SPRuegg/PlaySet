struct SignalLevel: Sendable {
    let peak: Double
    let rms: Double

    init(_ level: PSSignalLevel) {
        peak = level.peak
        rms = level.rms
    }
}

struct StereoSignalReading: Sendable {
    let left: SignalLevel
    let right: SignalLevel

    init(_ levels: (PSSignalLevel, PSSignalLevel)) {
        left = SignalLevel(levels.0)
        right = SignalLevel(levels.1)
    }
}

struct TrackSignalReading: Sendable {
    let id: Int
    let preFader: StereoSignalReading
    let postFader: StereoSignalReading

    init(_ track: PSTrackSignalLevels) {
        id = track.id
        preFader = StereoSignalReading(track.pre_fader)
        postFader = StereoSignalReading(track.post_fader)
    }
}

struct SignalReadings: Sendable {
    let playback: PlaybackState
    let tracks: [TrackSignalReading]
    let output: StereoSignalReading
    let frames: UInt64
    let generation: UInt64
    let firstFrame: Int64
    let endFrame: Int64
    let clippedSamples: UInt64
    let totalClippedSamples: UInt64

    init(_ result: PSSignalResult) {
        playback = PlaybackState(result.state)
        tracks = UnsafeBufferPointer(start: result.tracks, count: result.track_count).map(TrackSignalReading.init)
        output = StereoSignalReading(result.output)
        frames = result.frames
        generation = result.generation
        firstFrame = result.first_frame
        endFrame = result.end_frame
        clippedSamples = result.clipped_samples
        totalClippedSamples = result.total_clipped_samples
    }
}

enum SignalResult: Sendable {
    case updated(SignalReadings)
    case failed(String)
}
