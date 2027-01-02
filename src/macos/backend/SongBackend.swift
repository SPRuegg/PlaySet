import Foundation

struct LoadedTrack: Sendable {
    let id: Int
    let name: String
    let volume: Double
    let muted: Bool
    let solo: Bool
}

struct LoadedSong: Sendable {
    let entryID: UInt64
    let source: URL
    let configuredName: String?
    let key: String?
    let tracks: [LoadedTrack]
    let sampleRate: Double
    let duration: Double
    let masterVolume: Double
    let masterMuted: Bool
    let artwork: Data?
    let tempoPointCount: Int
    let timeSignatureCount: Int
    let sections: [LoadedSection]
    let timingGrid: SongTimingGrid?
    private(set) var waveform: WaveformResult?

    var sectionCount: Int { sections.count }

    var name: String { songDisplayName(source: source, configuredName: configuredName) }

    func withWaveform(_ waveform: WaveformResult) -> LoadedSong {
        var song = self
        song.waveform = waveform
        return song
    }

    init(_ song: PSSongInfo) {
        entryID = song.entry_id
        source = URL(fileURLWithPath: String(cString: song.source))
        configuredName = song.name.map { String(cString: $0) }
        key = song.key.map { String(cString: $0) }
        tracks = UnsafeBufferPointer(start: song.tracks, count: song.track_count).map {
            LoadedTrack(id: $0.id, name: String(cString: $0.name), volume: $0.volume,
                        muted: $0.muted, solo: $0.solo)
        }
        sampleRate = song.sample_rate
        duration = song.duration_seconds
        masterVolume = song.master_volume
        masterMuted = song.master_muted
        artwork = song.artwork_png.map { Data(bytes: $0, count: song.artwork_size) }
        tempoPointCount = song.tempo_point_count
        timeSignatureCount = song.time_signature_count
        sections = UnsafeBufferPointer(start: song.sections, count: song.section_count).map(LoadedSection.init)
        timingGrid = SongTimingGrid(copying: song.timing_grid)
    }
}

func songDisplayName(source: URL, configuredName: String?) -> String {
    if let configuredName { return configuredName }
    if ["als", "plsong"].contains(source.pathExtension.lowercased()) {
        return source.deletingPathExtension().lastPathComponent
    }
    return source.lastPathComponent
}

enum SongOpenResult: Sendable {
    case loaded(LoadedSong, warnings: [String])
    case selectionRequired([URL])
    case relinkRequired(String)
    case failed(String)

    func withWaveform(_ waveform: WaveformResult) -> SongOpenResult {
        guard case let .loaded(song, warnings) = self else { return self }
        return .loaded(song.withWaveform(waveform), warnings: warnings)
    }

    init(_ result: PSLoadResult) {
        switch result.status {
        case PSLoadStatusLoaded:
            guard let song = result.song else {
                self = .failed("The loaded song has no summary.")
                return
            }
            let warnings = UnsafeBufferPointer(start: result.warnings, count: result.warning_count)
                .compactMap { $0.map { String(cString: $0) } }
            self = .loaded(LoadedSong(song.pointee), warnings: warnings)
        case PSLoadStatusSelectionRequired:
            let candidates = UnsafeBufferPointer(start: result.candidates, count: result.candidate_count)
                .compactMap { $0.map { URL(fileURLWithPath: String(cString: $0)) } }
            self = .selectionRequired(candidates)
        case PSLoadStatusRelinkRequired:
            self = .relinkRequired(result.error.map { String(cString: $0) } ?? "The saved stems could not be verified.")
        default:
            self = .failed(result.error.map { String(cString: $0) } ?? "The song could not be opened.")
        }
    }
}

enum PlaybackStatus: String, Sendable {
    case stopped = "Stopped"
    case playing = "Playing"
    case paused = "Paused"
    case ended = "Ended"
}

struct PlaybackState: Sendable {
    var hasSong = false
    var status: PlaybackStatus = .stopped
    var position = 0.0
    var duration = 0.0

    init() {}

    init(_ state: PSPlaybackState) {
        hasSong = state.has_song
        position = state.position_seconds
        duration = state.duration_seconds
        switch state.status {
        case PSPlaybackStatusPlaying: status = .playing
        case PSPlaybackStatusPaused: status = .paused
        case PSPlaybackStatusEnded: status = .ended
        default: status = .stopped
        }
    }
}

enum PlaybackCommand: Sendable {
    case inspect, play, pause, stop

    var native: PSPlaybackCommand {
        switch self {
        case .inspect: PSPlaybackCommandInspect
        case .play: PSPlaybackCommandPlay
        case .pause: PSPlaybackCommandPause
        case .stop: PSPlaybackCommandStop
        }
    }
}

enum PlaybackResult: Sendable {
    case updated(PlaybackState)
    case failed(String)
}

private final class PlaybackCompletion: Sendable {
    let continuation: CheckedContinuation<PlaybackResult, Never>

    init(_ continuation: CheckedContinuation<PlaybackResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishPlaybackRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSPlaybackResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<PlaybackCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        completion.continuation.resume(returning: .updated(PlaybackState(value.state)))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The playback request failed."))
    }
}

enum VolumeTarget: Hashable, Sendable {
    case track(Int)
    case master
}

enum VolumeResult: Sendable {
    case applied(Double)
    case failed(String)
}

private final class VolumeCompletion: Sendable {
    let continuation: CheckedContinuation<VolumeResult, Never>

    init(_ continuation: CheckedContinuation<VolumeResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishVolumeRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSVolumeResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<VolumeCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        completion.continuation.resume(returning: .applied(value.volume))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The volume request failed."))
    }
}

enum TrackMixerCommand: Sendable {
    case mute, solo, soli

    var native: PSTrackMixerCommand {
        switch self {
        case .mute: PSTrackMixerCommandMute
        case .solo: PSTrackMixerCommandSolo
        case .soli: PSTrackMixerCommandSoli
        }
    }
}

struct TrackMixerState: Sendable, Equatable {
    let id: Int
    let muted: Bool
    let solo: Bool
}

enum TrackMixerResult: Sendable {
    case applied([TrackMixerState])
    case failed(String)
}

private final class TrackMixerCompletion: Sendable {
    let continuation: CheckedContinuation<TrackMixerResult, Never>

    init(_ continuation: CheckedContinuation<TrackMixerResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishTrackMixerRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSTrackMixerResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<TrackMixerCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        let tracks = UnsafeBufferPointer(start: value.tracks, count: value.track_count).map {
            TrackMixerState(id: $0.id, muted: $0.muted, solo: $0.solo)
        }
        completion.continuation.resume(returning: .applied(tracks))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The track mixer request failed."))
    }
}

enum MasterMuteResult: Sendable {
    case applied(Bool)
    case failed(String)
}

private final class MasterMuteCompletion: Sendable {
    let continuation: CheckedContinuation<MasterMuteResult, Never>

    init(_ continuation: CheckedContinuation<MasterMuteResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishMasterMuteRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSMasterMuteResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<MasterMuteCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        completion.continuation.resume(returning: .applied(value.muted))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The master mute request failed."))
    }
}

private final class SignalCompletion: Sendable {
    let continuation: CheckedContinuation<SignalResult, Never>

    init(_ continuation: CheckedContinuation<SignalResult, Never>) {
        self.continuation = continuation
    }
}

private nonisolated func finishSignalRequest(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSSignalResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<SignalCompletion>.fromOpaque(context).takeRetainedValue()
    let value = result.pointee
    if value.success {
        completion.continuation.resume(returning: .updated(SignalReadings(value)))
    } else {
        completion.continuation.resume(returning: .failed(
            value.error.map { String(cString: $0) } ?? "The signal readings could not be obtained."))
    }
}

// Actor methods can interleave at await points; hold admission until the native callback finishes.
private actor BackendRequestGate {
    private var busy = false
    private var waiting: [CheckedContinuation<Void, Never>] = []

    func acquire() async {
        if !busy {
            busy = true
            return
        }
        await withCheckedContinuation { waiting.append($0) }
    }

    func release() {
        if waiting.isEmpty { busy = false }
        else { waiting.removeFirst().resume() }
    }
}

private struct NativeBackendPointer: @unchecked Sendable {
    // The C API synchronizes requests and confines playback to its worker.
    let value: OpaquePointer
}

private final class OpenCompletion: Sendable {
    let callback: @Sendable (SongOpenResult) -> Void

    init(_ callback: @escaping @Sendable (SongOpenResult) -> Void) {
        self.callback = callback
    }
}

private nonisolated func finishOpeningSong(
    _ context: UnsafeMutableRawPointer?, _ result: UnsafePointer<PSLoadResult>?
) {
    guard let context, let result else { return }
    let completion = Unmanaged<OpenCompletion>.fromOpaque(context).takeRetainedValue()
    completion.callback(SongOpenResult(result.pointee))
}

final class SongBackend: Sendable {
    private let native: NativeBackendPointer
    private let requests = BackendRequestGate()
    private let waveformRequests = BackendRequestGate()

    init?() {
        guard let pointer = ps_backend_create() else { return nil }
        native = NativeBackendPointer(value: pointer)
    }

    deinit {
        let native = native
        DispatchQueue.global(qos: .utility).async {
            ps_backend_destroy(native.value)
        }
    }

    func load(_ sources: [URL], selectedSet: URL? = nil) async -> SongOpenResult {
        await requests.acquire()
        let result: SongOpenResult = await withCheckedContinuation { continuation in
            let accepted = open(sources, selectedSet: selectedSet) {
                continuation.resume(returning: $0)
            }
            if !accepted {
                continuation.resume(returning: .failed("The open request could not be started. Please try again."))
            }
        }
        await requests.release()
        return await prepareWaveform(result)
    }

    func relink(_ file: URL, replacementFolder: URL) async -> SongOpenResult {
        await requests.acquire()
        let result: SongOpenResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(OpenCompletion {
                continuation.resume(returning: $0)
            })
            let accepted = file.path.withCString { file in
                replacementFolder.path.withCString { folder in
                    ps_backend_relink(native.value, file, folder, finishOpeningSong, context.toOpaque())
                }
            }
            if !accepted {
                context.release()
                continuation.resume(returning: .failed("The relink request could not be started. Please try again."))
            }
        }
        await requests.release()
        return await prepareWaveform(result)
    }

    func setEntries() async -> SetResult {
        await setRequest(PSSetCommandInspect)
    }

    func activateEntry(_ id: UInt64) async -> SetResult {
        let result = await setRequest(PSSetCommandActivate, entryID: id)
        guard case let .updated(snapshot) = result, let song = snapshot.song else { return result }
        let prepared = await waveform(entryID: song.entryID)
        return .updated(snapshot.withWaveform(prepared))
    }

    private func prepareWaveform(_ result: SongOpenResult) async -> SongOpenResult {
        guard case let .loaded(song, _) = result else { return result }
        let prepared = await waveform(entryID: song.entryID)
        return result.withWaveform(prepared)
    }

    func moveEntry(_ id: UInt64, to position: Int) async -> SetResult {
        guard position >= 0 else { return .failed("The set position is outside the song order.") }
        return await setRequest(PSSetCommandMove, entryID: id, position: position)
    }

    func removeEntry(_ id: UInt64) async -> SetResult {
        await setRequest(PSSetCommandRemove, entryID: id)
    }

    private func setRequest(_ command: PSSetCommand, entryID: UInt64 = 0, position: Int = 0) async -> SetResult {
        await requests.acquire()
        let result: SetResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(SetRequestCompletion(continuation))
            if !ps_backend_set_request(native.value, command, entryID, position,
                                       finishSetRequest, context.toOpaque()) {
                context.release()
                continuation.resume(returning: .failed("The set request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    func waveform(entryID: UInt64) async -> WaveformResult {
        await waveformRequests.acquire()
        let result = await requestWaveform(native.value, entryID: entryID)
        await waveformRequests.release()
        return result
    }

    func playback(_ command: PlaybackCommand) async -> PlaybackResult {
        await requests.acquire()
        let result: PlaybackResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(PlaybackCompletion(continuation))
            if !ps_backend_playback(native.value, command.native, finishPlaybackRequest, context.toOpaque()) {
                context.release()
                continuation.resume(returning: .failed("The playback request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    func setVolume(_ target: VolumeTarget, to level: Double) async -> VolumeResult {
        if case let .track(id) = target, id < 0 { return .failed("Unknown track ID.") }
        await requests.acquire()
        let result: VolumeResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(VolumeCompletion(continuation))
            let accepted: Bool
            switch target {
            case let .track(id):
                accepted = ps_backend_set_track_volume(native.value, id, level,
                                                       finishVolumeRequest, context.toOpaque())
            case .master:
                accepted = ps_backend_set_master_volume(native.value, level,
                                                        finishVolumeRequest, context.toOpaque())
            }
            if !accepted {
                context.release()
                continuation.resume(returning: .failed("The volume request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    func setTrackMixer(_ command: TrackMixerCommand, trackID: Int, enabled: Bool) async -> TrackMixerResult {
        guard trackID >= 0 else { return .failed("Unknown track ID.") }
        await requests.acquire()
        let result: TrackMixerResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(TrackMixerCompletion(continuation))
            if !ps_backend_set_track_mixer(native.value, command.native, trackID, enabled,
                                           finishTrackMixerRequest, context.toOpaque()) {
                context.release()
                continuation.resume(returning: .failed("The track mixer request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    func setMasterMuted(_ muted: Bool) async -> MasterMuteResult {
        await requests.acquire()
        let result: MasterMuteResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(MasterMuteCompletion(continuation))
            if !ps_backend_set_master_muted(native.value, muted, finishMasterMuteRequest, context.toOpaque()) {
                context.release()
                continuation.resume(returning: .failed("The master mute request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    func signalLevels() async -> SignalResult {
        await requests.acquire()
        let result: SignalResult = await withCheckedContinuation { continuation in
            let context = Unmanaged.passRetained(SignalCompletion(continuation))
            if !ps_backend_signal_levels(native.value, finishSignalRequest, context.toOpaque()) {
                context.release()
                continuation.resume(returning: .failed("The signal reading request could not be started. Please try again."))
            }
        }
        await requests.release()
        return result
    }

    private func open(_ sources: [URL], selectedSet: URL? = nil,
              completion: @escaping @Sendable (SongOpenResult) -> Void) -> Bool {
        let paths = sources.map { strdup($0.path) }
        defer { paths.forEach { free($0) } }
        let pointers = paths.map { $0.map { UnsafePointer<CChar>($0) } }
        let context = Unmanaged.passRetained(OpenCompletion(completion))
        let accepted = pointers.withUnsafeBufferPointer { paths in
            if let selectedSet {
                return selectedSet.path.withCString {
                    ps_backend_open(native.value, paths.baseAddress, paths.count, $0,
                                    finishOpeningSong, context.toOpaque())
                }
            }
            return ps_backend_open(native.value, paths.baseAddress, paths.count, nil,
                                   finishOpeningSong, context.toOpaque())
        }
        if !accepted { context.release() }
        return accepted
    }
}
