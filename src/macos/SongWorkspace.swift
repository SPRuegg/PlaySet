import AppKit
import Observation
import UniformTypeIdentifiers

struct LiveSetChoice: Identifiable {
    let id = UUID()
    let sources: [URL]
    let candidates: [URL]
}

struct SongOpenAlert: Identifiable {
    let id = UUID()
    let title: String
    let message: String
}

@MainActor
@Observable
final class SongWorkspace {
    private let backend = SongBackend()
    private(set) var song: LoadedSong?
    private(set) var isLoading = false
    private var isPicking = false
    private var isControlling = false
    private(set) var playback = PlaybackState()
    @ObservationIgnored private var playbackMonitor: Task<Void, Never>?
    var selection: LiveSetChoice?
    var alert: SongOpenAlert?

    var canOpen: Bool {
        !isLoading && !isPicking && !isControlling && selection == nil && alert == nil
    }

    private var canControlPlayback: Bool { canOpen && playback.hasSong }
    var canPlay: Bool { canControlPlayback && playback.status != .playing }
    var canPause: Bool { canControlPlayback && playback.status == .playing }
    var canStop: Bool {
        canControlPlayback && (playback.status == .playing || playback.position > 0)
    }

    func play() { if canPlay { control(.play) } }
    func pause() { if canPause { control(.pause) } }
    func stop() { if canStop { control(.stop) } }

    private func suspendMonitoring() -> Task<Void, Never>? {
        let previous = playbackMonitor
        previous?.cancel()
        playbackMonitor = nil
        return previous
    }

    private func monitorPlayback() {
        guard let backend, song != nil, playback.status == .playing else { return }
        playbackMonitor = Task { [weak self] in
            while !Task.isCancelled {
                let result = await backend.playback(.inspect)
                guard !Task.isCancelled else { return }
                guard self?.receivePlayback(result) == true else { return }
                guard case let .updated(state) = result, state.status == .playing else { return }
                do { try await Task.sleep(for: .milliseconds(100)) }
                catch { return }
            }
        }
    }

    @discardableResult
    private func receivePlayback(_ result: PlaybackResult) -> Bool {
        switch result {
        case let .updated(state):
            playback = state
            return true
        case let .failed(message):
            alert = SongOpenAlert(title: "Playback Failed", message: message)
            return false
        }
    }

    private func control(_ command: PlaybackCommand) {
        guard let backend else { return }
        isControlling = true
        let previous = suspendMonitoring()
        Task { [weak self] in
            await previous?.value
            let result = await backend.playback(command)
            guard let self else { return }
            self.isControlling = false
            if self.receivePlayback(result) { self.monitorPlayback() }
        }
    }

    func openSong() {
        guard canOpen else { return }
        let panel = NSOpenPanel()
        panel.title = "Open Song"
        panel.prompt = "Open"
        panel.message = "Choose a saved song, Live Set, folder, or WAV or M4A files."
        panel.canChooseFiles = true
        panel.canChooseDirectories = true
        panel.allowsMultipleSelection = true
        panel.allowedContentTypes = [.folder, .wav, .mpeg4Audio,
            UTType(filenameExtension: "als", conformingTo: .data)!,
            UTType(filenameExtension: "plsong", conformingTo: .data)!]
        isPicking = true
        let completion: (NSApplication.ModalResponse) -> Void = { [weak self] response in
            guard let self else { return }
            self.isPicking = false
            guard response == .OK else { return }
            self.open(panel.urls)
        }
        if let window = NSApp.keyWindow {
            panel.beginSheetModal(for: window, completionHandler: completion)
        } else {
            panel.begin(completionHandler: completion)
        }
    }

    func chooseSet(_ file: URL) {
        guard let selection, selection.candidates.contains(file) else { return }
        self.selection = nil
        open(selection.sources, selectedSet: file)
    }

    private func open(_ sources: [URL], selectedSet: URL? = nil) {
        guard !isLoading else { return }
        guard !sources.isEmpty, sources.count <= 256 else {
            showFailure("Choose one song source or between 1 and 256 audio files.")
            return
        }
        guard let backend else {
            showFailure("The song loading backend could not be started. Restart PlaySet and try again.")
            return
        }
        isLoading = true
        let previous = suspendMonitoring()
        Task { [weak self] in
            await previous?.value
            let result = await backend.load(sources, selectedSet: selectedSet)
            guard let self else { return }
            self.isLoading = false
            switch result {
            case let .loaded(song, warnings):
                self.song = song
                self.playback = PlaybackState()
                self.playback.hasSong = true
                self.playback.duration = song.duration
                if !warnings.isEmpty {
                    self.alert = SongOpenAlert(title: "Song Opened with Warnings",
                                               message: warnings.joined(separator: "\n"))
                }
            case let .selectionRequired(candidates):
                self.selection = LiveSetChoice(sources: sources, candidates: candidates)
            case let .failed(message):
                self.showFailure(message)
            }
            self.monitorPlayback()
        }
    }

    private func showFailure(_ message: String) {
        alert = SongOpenAlert(title: "Couldn’t Open Song", message: message)
    }
}
