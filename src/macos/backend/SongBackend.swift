import Foundation

struct LoadedTrack: Sendable {
    let id: Int
    let name: String
    let volume: Double
    let muted: Bool
    let solo: Bool
}

struct LoadedSong: Sendable {
    let source: URL
    let tracks: [LoadedTrack]
    let sampleRate: Double
    let duration: Double
    let masterVolume: Double
    let masterMuted: Bool
    let artwork: Data?
    let tempoPointCount: Int
    let timeSignatureCount: Int
    let sectionCount: Int

    var name: String {
        if ["als", "plsong"].contains(source.pathExtension.lowercased()) {
            return source.deletingPathExtension().lastPathComponent
        }
        return source.lastPathComponent
    }

    init(_ song: PSSongInfo) {
        source = URL(fileURLWithPath: String(cString: song.source))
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
        sectionCount = song.section_count
    }
}

enum SongOpenResult: Sendable {
    case loaded(LoadedSong, warnings: [String])
    case selectionRequired([URL])
    case failed(String)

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
        default:
            self = .failed(result.error.map { String(cString: $0) } ?? "The song could not be opened.")
        }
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

    func open(_ sources: [URL], selectedSet: URL? = nil,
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
