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
    var relinkFile: URL? = nil
}

@MainActor
@Observable
final class SongWorkspace {
    private let backend = SongBackend()
    private(set) var song: LoadedSong?
    private(set) var waveformDrawing: WaveformDrawing?
    private(set) var entries: [SetEntrySummary] = []

    private(set) var songGeneration = UUID()
    private(set) var trackVolumes: [Double] = []
    private(set) var masterVolume = 1.0
    private(set) var masterMuted = false
    private(set) var isChangingMasterMute = false
    @ObservationIgnored private var masterMuteWriter: Task<Void, Never>?
    private(set) var trackMixerStates: [TrackMixerState] = []
    private(set) var isChangingTrackMixer = false
    @ObservationIgnored private var mixerWriter: Task<Void, Never>?
    @ObservationIgnored private var acceptedTrackVolumes: [Double] = []
    @ObservationIgnored private var acceptedMasterVolume = 1.0
    @ObservationIgnored private var pendingLevels: [VolumeTarget: Double] = [:]
    @ObservationIgnored private var pendingTargets: [VolumeTarget] = []
    @ObservationIgnored private var volumeWriter: Task<Void, Never>?
    private(set) var isLoading = false
    private(set) var isReorderingSet = false
    private(set) var loadingMessage = "Opening song…"
    private var isPicking = false
    private var isControlling = false
    private(set) var playback = PlaybackState()
    private(set) var playbackReceivedAt = ContinuousClock.now
    private(set) var signalReadings: SignalReadings?
    private(set) var outputClipping = false
    @ObservationIgnored private var lastClippedSamples: UInt64 = 0
    @ObservationIgnored private var clippingUntil: ContinuousClock.Instant?
    @ObservationIgnored private var playbackMonitor: Task<Void, Never>?
    var selection: LiveSetChoice?
    var alert: SongOpenAlert?

    var activeEntryID: UInt64? { song?.entryID }

    var canOpen: Bool {
        !isLoading && !isReorderingSet && !isPicking && !isControlling && selection == nil && alert == nil
    }

    var canChangeSong: Bool { canOpen && playback.status != .playing }

    var canAdjustVolumes: Bool { song != nil && !isLoading }
    var canAdjustTrackMixer: Bool { song != nil && !isLoading && !isChangingTrackMixer }
    var canAdjustMasterMute: Bool { song != nil && !isLoading && !isChangingMasterMute }

    func toggleMasterMute(for generation: UUID) {
        guard generation == songGeneration, canAdjustMasterMute, let backend else { return }
        let muted = !masterMuted
        isChangingMasterMute = true
        masterMuteWriter = Task { [weak self] in
            guard let self else { return }
            defer {
                self.isChangingMasterMute = false
                self.masterMuteWriter = nil
            }
            let result = await backend.setMasterMuted(muted)
            guard generation == self.songGeneration else { return }
            switch result {
            case let .applied(muted): self.masterMuted = muted
            case let .failed(message):
                self.alert = SongOpenAlert(title: "Couldn’t Change Master Mute", message: message)
            }
        }
    }

    func toggleTrackMixer(_ command: TrackMixerCommand, trackID: Int, for generation: UUID) {
        guard generation == songGeneration, canAdjustTrackMixer, let backend else { return }
        guard let state = trackMixerStates.first(where: { $0.id == trackID }) else {
            alert = SongOpenAlert(title: "Couldn’t Change Track Controls",
                                  message: "That track is no longer available.")
            return
        }
        let enabled: Bool
        switch command {
        case .mute: enabled = !state.muted
        case .solo, .soli: enabled = !state.solo
        }
        isChangingTrackMixer = true
        mixerWriter = Task { [weak self] in
            guard let self else { return }
            defer {
                self.isChangingTrackMixer = false
                self.mixerWriter = nil
            }
            let result = await backend.setTrackMixer(command, trackID: trackID, enabled: enabled)
            guard generation == self.songGeneration else { return }
            switch result {
            case let .applied(tracks): self.trackMixerStates = tracks
            case let .failed(message):
                self.alert = SongOpenAlert(title: "Couldn’t Change Track Controls", message: message)
            }
        }
    }

    func volume(for target: VolumeTarget) -> Double {
        switch target {
        case let .track(id): trackVolumes.indices.contains(id) ? trackVolumes[id] : 1
        case .master: masterVolume
        }
    }

    func setVolume(_ target: VolumeTarget, to level: Double, for generation: UUID) {
        guard generation == songGeneration, canAdjustVolumes, let backend else { return }
        guard level.isFinite, (0...1).contains(level) else {
            alert = SongOpenAlert(title: "Couldn’t Change Volume", message: "Volume must be between 0 and 1.")
            return
        }
        if case let .track(id) = target, !trackVolumes.indices.contains(id) {
            alert = SongOpenAlert(title: "Couldn’t Change Volume", message: "That track is no longer available.")
            return
        }
        guard volume(for: target) != level else { return }
        displayVolume(target, level: level)
        if pendingLevels.updateValue(level, forKey: target) == nil { pendingTargets.append(target) }
        guard volumeWriter == nil else { return }
        volumeWriter = Task { [weak self] in
            guard let self else { return }
            defer { self.volumeWriter = nil }
            while !self.pendingTargets.isEmpty {
                guard generation == self.songGeneration else { return }
                let target = self.pendingTargets.removeFirst()
                guard let requested = self.pendingLevels.removeValue(forKey: target) else { continue }
                let result = await backend.setVolume(target, to: requested)
                guard generation == self.songGeneration else { return }
                switch result {
                case let .applied(level):
                    switch target {
                    case let .track(id): self.acceptedTrackVolumes[id] = level
                    case .master: self.acceptedMasterVolume = level
                    }
                    if self.pendingLevels[target] == nil { self.displayVolume(target, level: level) }
                case let .failed(message):
                    self.pendingTargets.removeAll()
                    self.pendingLevels.removeAll()
                    self.trackVolumes = self.acceptedTrackVolumes
                    self.masterVolume = self.acceptedMasterVolume
                    self.alert = SongOpenAlert(title: "Couldn’t Change Volume", message: message)
                    return
                }
            }
        }
    }

    private func displayVolume(_ target: VolumeTarget, level: Double) {
        switch target {
        case let .track(id): trackVolumes[id] = level
        case .master: masterVolume = level
        }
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
        let generation = songGeneration
        playbackMonitor = Task { [weak self] in
            while !Task.isCancelled {
                let result = await backend.signalLevels()
                guard !Task.isCancelled, self?.songGeneration == generation else { return }
                guard self?.receiveSignals(result) == true else { return }
                guard case let .updated(readings) = result, readings.playback.status == .playing else { return }
                do { try await Task.sleep(for: .milliseconds(50)) }
                catch { return }
            }
        }
    }

    private func clearSignalDisplay() {
        signalReadings = nil
        outputClipping = false
        clippingUntil = nil
    }

    @discardableResult
    private func receiveSignals(_ result: SignalResult) -> Bool {
        switch result {
        case let .updated(readings):
            playback = readings.playback
            playbackReceivedAt = .now
            if playback.status == .playing {
                signalReadings = readings
                let now = ContinuousClock.now
                if readings.totalClippedSamples > lastClippedSamples {
                    clippingUntil = now.advanced(by: .seconds(1))
                }
                outputClipping = clippingUntil.map { $0 > now } ?? false
            } else {
                clearSignalDisplay()
            }
            lastClippedSamples = readings.totalClippedSamples
            return true
        case let .failed(message):
            clearSignalDisplay()
            alert = SongOpenAlert(title: "Couldn’t Read Signal Levels", message: message)
            return false
        }
    }

    @discardableResult
    private func receivePlayback(_ result: PlaybackResult) -> Bool {
        switch result {
        case let .updated(state):
            playback = state
            playbackReceivedAt = .now
            return true
        case let .failed(message):
            clearSignalDisplay()
            alert = SongOpenAlert(title: "Playback Failed", message: message)
            return false
        }
    }

    private func control(_ command: PlaybackCommand) {
        guard let backend else { return }
        let generation = songGeneration
        isControlling = true
        clearSignalDisplay()
        let previous = suspendMonitoring()
        let pendingVolumes = volumeWriter
        let pendingMixer = mixerWriter
        let pendingMasterMute = masterMuteWriter
        Task { [weak self] in
            await previous?.value
            await pendingVolumes?.value
            await pendingMixer?.value
            await pendingMasterMute?.value
            let result = await backend.playback(command)
            let signals: SignalResult?
            if case .updated = result { signals = await backend.signalLevels() }
            else { signals = nil }
            guard let self else { return }
            self.isControlling = false
            guard generation == self.songGeneration else { return }
            if self.receivePlayback(result), let signals, self.receiveSignals(signals) {
                self.monitorPlayback()
            }
        }
    }

    func openSong() {
        guard canChangeSong else { return }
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

    func relinkStems(for file: URL) {
        alert = nil
        guard canOpen else { return }
        isPicking = true
        DispatchQueue.main.async { [weak self] in
            self?.chooseReplacementFolder(for: file)
        }
    }

    private func chooseReplacementFolder(for file: URL) {
        let panel = NSOpenPanel()
        panel.title = "Choose Replacement Stems"
        panel.prompt = "Relink"
        panel.message = "Choose the replacement stem folder for \(file.lastPathComponent). The saved file won’t be changed."
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.allowsMultipleSelection = false
        let completion: (NSApplication.ModalResponse) -> Void = { [weak self] response in
            guard let self else { return }
            self.isPicking = false
            guard response == .OK, let folder = panel.url else { return }
            self.loadSong(progress: "Relinking song…", failureTitle: "Couldn’t Relink Song") { backend in
                await backend.relink(file, replacementFolder: folder)
            }
        }
        if let window = NSApp.mainWindow {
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
        loadSong(sources: sources) { backend in
            await backend.load(sources, selectedSet: selectedSet)
        }
    }

    func activateEntry(_ id: UInt64) {
        guard canChangeSong, id != activeEntryID, let backend else { return }
        guard entries.contains(where: { $0.id == id }) else {
            alert = SongOpenAlert(title: "Couldn’t Switch Song", message: "That song is no longer in the set.")
            return
        }
        let generation = songGeneration
        let pending = beginSongChange(progress: "Switching song…")
        Task { [weak self] in
            for task in pending { await task.value }
            let result = await backend.activateEntry(id)
            let drawing: WaveformDrawing?
            if case let .updated(snapshot) = result, let song = snapshot.song {
                drawing = await Self.prepareDrawing(song)
            } else { drawing = nil }
            guard let self, generation == self.songGeneration else { return }
            self.isLoading = false
            switch result {
            case let .updated(snapshot):
                self.displaySet(snapshot, drawing: drawing)
                if let message = snapshot.song?.waveform?.failureMessage {
                    self.alert = SongOpenAlert(title: "Waveform Unavailable", message: message)
                }
            case let .failed(message):
                self.alert = SongOpenAlert(title: "Couldn’t Switch Song", message: message)
            }
            self.monitorPlayback()
        }
    }

    @discardableResult
    func moveEntry(_ id: UInt64, to position: Int) async -> Bool {
        guard canOpen, let backend else { return false }
        guard let current = entries.firstIndex(where: { $0.id == id }), entries.indices.contains(position) else {
            alert = SongOpenAlert(title: "Couldn’t Reorder Songs",
                                  message: "That song or position is no longer available.")
            return false
        }
        guard current != position else { return true }
        isReorderingSet = true
        defer { isReorderingSet = false }
        switch await backend.moveEntry(id, to: position) {
        case let .updated(snapshot):
            displaySet(snapshot)
            return true
        case let .failed(message):
            alert = SongOpenAlert(title: "Couldn’t Reorder Songs", message: message)
            return false
        }
    }

    private func beginSongChange(progress: String) -> [Task<Void, Never>] {
        loadingMessage = progress
        isLoading = true
        clearSignalDisplay()
        let previous = suspendMonitoring()
        return [previous, volumeWriter, mixerWriter, masterMuteWriter].compactMap { $0 }
    }

    private func displaySet(_ snapshot: SetSnapshot, drawing: WaveformDrawing? = nil) {
        entries = snapshot.entries
        guard activeEntryID != snapshot.activeEntryID else { return }
        displaySong(snapshot.song, playback: snapshot.playback, drawing: drawing)
    }

    private static func prepareDrawing(_ song: LoadedSong) async -> WaveformDrawing? {
        guard case let .ready(waveform)? = song.waveform else { return nil }
        let preparation = Task.detached(priority: .utility) {
            WaveformDrawing.prepare(waveform, sections: song.sections)
        }
        return await withTaskCancellationHandler {
            await preparation.value
        } onCancel: {
            preparation.cancel()
        }
    }

    private func displaySong(_ song: LoadedSong?, playback: PlaybackState, drawing: WaveformDrawing?) {
        self.song = song
        waveformDrawing = drawing
        self.playback = playback
        playbackReceivedAt = .now
        pendingLevels.removeAll()
        pendingTargets.removeAll()
        trackMixerStates = song?.tracks.map {
            TrackMixerState(id: $0.id, muted: $0.muted, solo: $0.solo)
        } ?? []
        trackVolumes = song?.tracks.map(\.volume) ?? []
        acceptedTrackVolumes = trackVolumes
        masterVolume = song?.masterVolume ?? 1
        acceptedMasterVolume = masterVolume
        masterMuted = song?.masterMuted ?? false
        lastClippedSamples = 0
        clearSignalDisplay()
        songGeneration = UUID()
    }

    private func displayOpenedSong(_ song: LoadedSong, setResult: SetResult, drawing: WaveformDrawing?) {
        switch setResult {
        case let .updated(snapshot):
            if let waveform = song.waveform { displaySet(snapshot.withWaveform(waveform), drawing: drawing) }
            else { displaySet(snapshot, drawing: drawing) }
        case let .failed(message):
            if !entries.contains(where: { $0.id == song.entryID }) {
                entries.append(SetEntrySummary(loadedSong: song))
            }
            var stopped = PlaybackState()
            stopped.hasSong = true
            stopped.duration = song.duration
            displaySong(song, playback: stopped, drawing: drawing)
            alert = SongOpenAlert(title: "Couldn’t Refresh Set",
                message: "The song opened, but some set details could not be refreshed.\n\n" + message)
        }
    }

    private func loadSong(
        sources: [URL] = [], progress: String = "Opening song…", failureTitle: String = "Couldn’t Open Song",
        request: @escaping @Sendable (SongBackend) async -> SongOpenResult
    ) {
        guard !isLoading else { return }
        guard let backend else {
            alert = SongOpenAlert(title: failureTitle,
                                 message: "The song loading backend could not be started. Restart PlaySet and try again.")
            return
        }
        let generation = songGeneration
        let pending = beginSongChange(progress: progress)
        Task { [weak self] in
            for task in pending { await task.value }
            let result = await request(backend)
            let setResult: SetResult?
            let drawing: WaveformDrawing?
            if case let .loaded(song, _) = result {
                drawing = await Self.prepareDrawing(song)
                setResult = await backend.setEntries()
            } else {
                drawing = nil
                setResult = nil
            }
            guard let self, generation == self.songGeneration else { return }
            self.isLoading = false
            switch result {
            case let .loaded(song, warnings):
                if let setResult { self.displayOpenedSong(song, setResult: setResult, drawing: drawing) }
                let messages = warnings + [song.waveform?.failureMessage].compactMap { $0 }
                if !messages.isEmpty, self.alert == nil {
                    self.alert = SongOpenAlert(title: "Song Opened with Warnings",
                                               message: messages.joined(separator: "\n"))
                }
            case let .selectionRequired(candidates):
                self.selection = LiveSetChoice(sources: sources, candidates: candidates)
            case let .relinkRequired(message):
                if sources.count == 1, let file = sources.first, file.pathExtension.lowercased() == "plsong" {
                    self.alert = SongOpenAlert(title: "Invalid Stems Directory",
                        message: "The saved stem folder is unavailable or its files could not be verified. Choose Relink Stems to select a replacement folder.\n\n" + message,
                        relinkFile: file)
                } else {
                    self.alert = SongOpenAlert(title: failureTitle, message: message)
                }
            case let .failed(message):
                self.alert = SongOpenAlert(title: failureTitle, message: message)
            }
            self.monitorPlayback()
        }
    }

    private func showFailure(_ message: String) {
        alert = SongOpenAlert(title: "Couldn’t Open Song", message: message)
    }
}
