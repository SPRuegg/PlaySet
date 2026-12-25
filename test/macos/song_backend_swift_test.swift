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

        try await withThrowingTaskGroup(of: Void.self) { group in
            for index in 0..<120 {
                group.addTask {
                    switch index % 4 {
                    case 0:
                        guard case .loaded = await backend.load([source]) else {
                            throw CheckFailure(message: "Concurrent loading was rejected.")
                        }
                    case 1:
                        let commands: [PlaybackCommand] = [.play, .pause, .stop, .inspect]
                        let command = commands[(index / 4) % commands.count]
                        guard case .updated = await backend.playback(command) else {
                            throw CheckFailure(message: "Concurrent transport control was rejected.")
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
