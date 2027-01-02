import Foundation

struct SetEntrySummary: Identifiable, Sendable {
    let id: UInt64
    let source: URL
    let configuredName: String?
    let key: String?
    let initialTempo: Double?
    let artwork: Data?

    var name: String { songDisplayName(source: source, configuredName: configuredName) }

    init(_ entry: PSSetEntryInfo) {
        id = entry.id
        source = URL(fileURLWithPath: String(cString: entry.source))
        configuredName = entry.name.map { String(cString: $0) }
        key = entry.key.map { String(cString: $0) }
        initialTempo = entry.has_initial_tempo ? entry.initial_tempo : nil
        artwork = entry.artwork_png.map { Data(bytes: $0, count: entry.artwork_size) }
    }

    init(loadedSong: LoadedSong) {
        id = loadedSong.entryID
        source = loadedSong.source
        configuredName = loadedSong.configuredName
        key = loadedSong.key
        initialTempo = nil
        artwork = loadedSong.artwork
    }
}

struct SetSnapshot: Sendable {
    let entries: [SetEntrySummary]
    let activeEntryID: UInt64?
    private(set) var song: LoadedSong?
    let playback: PlaybackState

    func withWaveform(_ waveform: WaveformResult) -> SetSnapshot {
        var snapshot = self
        snapshot.song = song?.withWaveform(waveform)
        return snapshot
    }

    init(_ result: PSSetResult) {
        entries = UnsafeBufferPointer(start: result.entries, count: result.entry_count).map(SetEntrySummary.init)
        activeEntryID = result.active_entry_id == 0 ? nil : result.active_entry_id
        song = result.song.map { LoadedSong($0.pointee) }
        playback = PlaybackState(result.playback)
    }
}

enum SetResult: Sendable {
    case updated(SetSnapshot)
    case failed(String)
}

final class SetRequestCompletion: Sendable {
    let continuation: CheckedContinuation<SetResult, Never>

    init(_ continuation: CheckedContinuation<SetResult, Never>) {
        self.continuation = continuation
    }
}

nonisolated func finishSetRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSSetResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<SetRequestCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        completion.continuation.resume(returning: .updated(SetSnapshot(value)))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The set request failed."))
    }
}
