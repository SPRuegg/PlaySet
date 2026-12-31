import Foundation

private struct CheckFailure: Error {
    let message: String
}

private func require(_ condition: Bool, _ message: String) throws {
    if !condition { throw CheckFailure(message: message) }
}

private func copiedSongMetadata() throws {
    func copy(source: String, name: String?, key: String?) -> LoadedSong {
        source.withCString { sourcePointer in
            (name ?? "").withCString { namePointer in
                (key ?? "").withCString { keyPointer in
                    var song = PSSongInfo()
                    song.source = sourcePointer
                    song.name = name == nil ? nil : namePointer
                    song.key = key == nil ? nil : keyPointer
                    return LoadedSong(song)
                }
            }
        }
    }

    let named = copy(source: "/Music/Fallback.plsong", name: "  Supplied Name Ω  ", key: "D♭ major")
    try require(named.configuredName == "  Supplied Name Ω  " && named.name == "  Supplied Name Ω  " &&
                named.key == "D♭ major" && named.source.path == "/Music/Fallback.plsong",
                "Swift lost supplied metadata, exact text, or source identity after copying native pointers.")
    let nameOnly = copy(source: "/Music/Fallback.plsong", name: "Name only", key: nil)
    try require(nameOnly.configuredName == "Name only" && nameOnly.name == "Name only" && nameOnly.key == nil,
                "An independent name required or inherited a key.")
    let keyOnly = copy(source: "/Music/Fallback.plsong", name: nil, key: "F♯ minor")
    try require(keyOnly.configuredName == nil && keyOnly.key == "F♯ minor" && keyOnly.name == "Fallback",
                "An independent key required a stored name or changed the display fallback.")
    for (source, fallback) in [("/Music/Saved.PLSONG", "Saved"), ("/Music/Live.AlS", "Live"),
                               ("/Music/Stem folder", "Stem folder"), ("/Music/Bass.wav", "Bass.wav")] {
        let absent = copy(source: source, name: nil, key: nil)
        try require(absent.configuredName == nil && absent.key == nil && absent.name == fallback,
                    "Missing metadata was invented or the existing filename fallback changed.")
    }
}

private func copiedSignalReadings() throws {
    var track = PSTrackSignalLevels(id: 7,
        pre_fader: (PSSignalLevel(peak: 0.25, rms: 0.125), PSSignalLevel(peak: 0.5, rms: 0.25)),
        post_fader: (PSSignalLevel(peak: 0.1, rms: 0.05), PSSignalLevel(peak: 0.2, rms: 0.1)))
    let copied = withUnsafePointer(to: &track) { pointer in
        var result = PSSignalResult()
        result.success = true
        result.state.has_song = true
        result.state.status = PSPlaybackStatusPlaying
        result.state.position_seconds = 2.5
        result.state.duration_seconds = 10
        result.tracks = pointer
        result.track_count = 1
        result.output = (PSSignalLevel(peak: 1.5, rms: 0.75), PSSignalLevel(peak: 0.8, rms: 0.4))
        result.frames = 400
        result.generation = 8
        result.first_frame = 100
        result.end_frame = 500
        result.clipped_samples = 12
        result.total_clipped_samples = 900
        return SignalReadings(result)
    }
    track = PSTrackSignalLevels()
    try require(copied.playback.hasSong && copied.playback.status == .playing && copied.playback.position == 2.5 &&
                copied.playback.duration == 10 && copied.tracks.count == 1 && copied.tracks[0].id == 7,
                "Copied signals lost playback state or track identity.")
    try require(copied.tracks[0].preFader.left.peak == 0.25 && copied.tracks[0].preFader.right.rms == 0.25 &&
                copied.tracks[0].postFader.left.rms == 0.05 && copied.tracks[0].postFader.right.peak == 0.2 &&
                copied.output.left.peak == 1.5 && copied.output.right.rms == 0.4,
                "Copied signals lost channel order, amplitudes, or ownership.")
    try require(copied.frames == 400 && copied.generation == 8 && copied.firstFrame == 100 &&
                copied.endFrame == 500 && copied.clippedSamples == 12 && copied.totalClippedSamples == 900,
                "Copied signals lost measurement timing or clipping counts.")
}

@main
struct SongBackendChecks {
    static func main() async throws {
        try copiedSongMetadata()
        try copiedSignalReadings()
        let sourceFailure = "Saved stems unavailable".withCString { message in
            var result = PSLoadResult()
            result.status = PSLoadStatusRelinkRequired
            result.error = message
            return SongOpenResult(result)
        }
        guard case let .relinkRequired(message) = sourceFailure else {
            throw CheckFailure(message: "A source failure lost its recovery status across the Swift bridge.")
        }
        try require(message == "Saved stems unavailable", "The source failure message was not copied.")
        guard CommandLine.arguments.count == 2, let backend = SongBackend() else {
            throw CheckFailure(message: "Choose a fixture folder and create a backend.")
        }
        let source = URL(fileURLWithPath: CommandLine.arguments[1])
            .appendingPathComponent("fingerprint/tone.wav")
        guard case let .updated(empty) = await backend.signalLevels() else {
            throw CheckFailure(message: "Empty signal inspection failed.")
        }
        try require(!empty.playback.hasSong && empty.tracks.isEmpty && empty.output.left.peak == 0,
                    "Empty signal readings retained a song or active levels.")
        guard case .failed = await backend.setVolume(.master, to: 0.5) else {
            throw CheckFailure(message: "Volume succeeded without a loaded song.")
        }
        guard case .failed = await backend.setTrackMixer(.mute, trackID: 0, enabled: true) else {
            throw CheckFailure(message: "Mute succeeded without a loaded song.")
        }
        guard case .failed = await backend.setMasterMuted(true) else {
            throw CheckFailure(message: "Master mute succeeded without a loaded song.")
        }
        guard case let .loaded(song, _) = await backend.load([source]) else {
            throw CheckFailure(message: "The Swift adapter did not load the fixture.")
        }
        try require(song.tracks.count == 1 && song.tracks[0].volume == 1 && song.masterVolume == 1,
                    "The Swift adapter lost the loaded settings.")
        try require(song.configuredName == nil && song.key == nil && song.name == "fingerprint",
                    "A native stem load inferred metadata or lost its display fallback.")
        guard case let .updated(stopped) = await backend.signalLevels() else {
            throw CheckFailure(message: "Stopped signal inspection failed.")
        }
        try require(stopped.playback.status == .stopped && stopped.tracks.count == 1 && stopped.frames == 0 &&
                    stopped.tracks[0].preFader.right.peak == 0 && stopped.totalClippedSamples == 0,
                    "Stopped signal readings retained activity.")
        for target in [VolumeTarget.track(0), .master] {
            for level in [0.0, 0.375, 1.0] {
                guard case let .applied(applied) = await backend.setVolume(target, to: level) else {
                    throw CheckFailure(message: "A valid volume request failed.")
                }
                try require(applied == level, "The applied level changed across the bridge.")
            }
        }

        guard case let .applied(muted) = await backend.setTrackMixer(.mute, trackID: 0, enabled: true),
              case let .applied(soloed) = await backend.setTrackMixer(.solo, trackID: 0, enabled: true),
              case let .applied(cleared) = await backend.setTrackMixer(.soli, trackID: 0, enabled: false) else {
            throw CheckFailure(message: "A valid mixer request failed.")
        }
        try require(muted == [TrackMixerState(id: 0, muted: true, solo: false)] &&
                    soloed == [TrackMixerState(id: 0, muted: true, solo: true)] && cleared == muted,
                    "Mixer flags were not copied correctly or solo removed mute.")

        for muted in [true, true, false] {
            guard case let .applied(applied) = await backend.setMasterMuted(muted) else {
                throw CheckFailure(message: "A valid master mute request failed.")
            }
            try require(applied == muted, "The master mute state changed across the bridge.")
        }

        try await withThrowingTaskGroup(of: Void.self) { group in
            for index in 0..<120 {
                group.addTask {
                    switch index % 7 {
                    case 0:
                        guard case .loaded = await backend.load([source]) else {
                            throw CheckFailure(message: "Concurrent loading was rejected.")
                        }
                    case 1:
                        let commands: [PlaybackCommand] = [.play, .pause, .stop, .inspect]
                        let command = commands[(index / 7) % commands.count]
                        guard case .updated = await backend.playback(command) else {
                            throw CheckFailure(message: "Concurrent transport control was rejected.")
                        }
                    case 2:
                        let commands: [TrackMixerCommand] = [.mute, .solo, .soli]
                        let command = commands[(index / 7) % commands.count]
                        guard case let .applied(tracks) = await backend.setTrackMixer(
                            command, trackID: 0, enabled: (index / 7).isMultiple(of: 2)),
                              tracks.count == 1 && tracks[0].id == 0 else {
                            throw CheckFailure(message: "Concurrent mixer adjustment was rejected or lost its track.")
                        }
                    case 3:
                        let muted = (index / 7).isMultiple(of: 2)
                        guard case let .applied(applied) = await backend.setMasterMuted(muted), applied == muted else {
                            throw CheckFailure(message: "Concurrent master mute was rejected or returned another request's state.")
                        }
                    case 4:
                        guard case let .updated(readings) = await backend.signalLevels(),
                              readings.tracks.count == 1 && readings.tracks[0].id == 0 else {
                            throw CheckFailure(message: "Concurrent signal inspection was rejected or lost its track.")
                        }
                    default:
                        let target: VolumeTarget = index % 2 == 0 ? .track(0) : .master
                        let level = Double(index % 101) / 100
                        guard case let .applied(applied) = await backend.setVolume(target, to: level) else {
                            throw CheckFailure(message: "Concurrent volume adjustment was rejected.")
                        }
                        try require(applied == level, "A concurrent request returned another request's value.")
                    }
                }
            }
            try await group.waitForAll()
        }

        guard case let .updated(beforeRelink) = await backend.playback(.inspect),
              case .failed = await backend.relink(source.deletingPathExtension().appendingPathExtension("plsong"),
                                                  replacementFolder: source.deletingLastPathComponent()),
              case let .updated(afterRelink) = await backend.playback(.inspect) else {
            throw CheckFailure(message: "A missing saved file was accepted or blocked later requests.")
        }
        try require(afterRelink.hasSong && afterRelink.status == beforeRelink.status &&
                    afterRelink.position == beforeRelink.position && afterRelink.duration == beforeRelink.duration,
                    "A failed relink changed playback across the Swift bridge.")

        for (target, level) in [(VolumeTarget.track(-1), 0.5), (.track(1), 0.5), (.master, Double.nan)] {
            guard case .failed = await backend.setVolume(target, to: level) else {
                throw CheckFailure(message: "An invalid volume request succeeded.")
            }
        }
        for id in [-1, 1] {
            guard case .failed = await backend.setTrackMixer(.solo, trackID: id, enabled: true) else {
                throw CheckFailure(message: "An invalid mixer request succeeded.")
            }
        }
        let inspection = Task { await backend.playback(.inspect) }
        inspection.cancel()
        _ = await inspection.value
        guard case .applied(1) = await backend.setVolume(.master, to: 1) else {
            throw CheckFailure(message: "Failure or cancellation left request admission blocked.")
        }
        for command in [PlaybackCommand.play, .pause, .stop] {
            guard case .updated = await backend.playback(command),
                  case .applied(0.5) = await backend.setVolume(.track(0), to: 0.5) else {
                throw CheckFailure(message: "Transport and volume requests did not cooperate.")
            }
        }
    }
}
