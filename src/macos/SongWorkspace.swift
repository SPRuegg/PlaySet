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
    var selection: LiveSetChoice?
    var alert: SongOpenAlert?

    var canOpen: Bool {
        !isLoading && !isPicking && selection == nil && alert == nil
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
        let accepted = backend.open(sources, selectedSet: selectedSet) { [weak self] result in
            Task { @MainActor [weak self] in
                guard let self else { return }
                self.isLoading = false
                switch result {
                case let .loaded(song, warnings):
                    self.song = song
                    if !warnings.isEmpty {
                        self.alert = SongOpenAlert(title: "Song Opened with Warnings",
                                                   message: warnings.joined(separator: "\n"))
                    }
                case let .selectionRequired(candidates):
                    self.selection = LiveSetChoice(sources: sources, candidates: candidates)
                case let .failed(message):
                    self.showFailure(message)
                }
            }
        }
        if !accepted {
            isLoading = false
            showFailure("The open request could not be started. Please try again.")
        }
    }

    private func showFailure(_ message: String) {
        alert = SongOpenAlert(title: "Couldn’t Open Song", message: message)
    }
}
