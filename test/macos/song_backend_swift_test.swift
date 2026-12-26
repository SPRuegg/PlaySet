import Foundation

private struct CheckFailure: Error {
    let message: String
}

private func require(_ condition: Bool, _ message: String) throws {
    if !condition { throw CheckFailure(message: message) }
}

@main
struct SongBackendChecks {
    static func main() async throws {
        guard CommandLine.arguments.count == 2, let backend = SongBackend() else {
            throw CheckFailure(message: "Choose a fixture folder and create a backend.")
        }
        let source = URL(fileURLWithPath: CommandLine.arguments[1])
            .appendingPathComponent("fingerprint/tone.wav")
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
                    switch index % 6 {
                    case 0:
                        guard case .loaded = await backend.load([source]) else {
                            throw CheckFailure(message: "Concurrent loading was rejected.")
                        }
                    case 1:
                        let commands: [PlaybackCommand] = [.play, .pause, .stop, .inspect]
                        let command = commands[(index / 6) % commands.count]
                        guard case .updated = await backend.playback(command) else {
                            throw CheckFailure(message: "Concurrent transport control was rejected.")
                        }
                    case 2:
                        let commands: [TrackMixerCommand] = [.mute, .solo, .soli]
                        let command = commands[(index / 6) % commands.count]
                        guard case let .applied(tracks) = await backend.setTrackMixer(
                            command, trackID: 0, enabled: (index / 6).isMultiple(of: 2)),
                              tracks.count == 1 && tracks[0].id == 0 else {
                            throw CheckFailure(message: "Concurrent mixer adjustment was rejected or lost its track.")
                        }
                    case 3:
                        let muted = (index / 6).isMultiple(of: 2)
                        guard case let .applied(applied) = await backend.setMasterMuted(muted), applied == muted else {
                            throw CheckFailure(message: "Concurrent master mute was rejected or returned another request's state.")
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
