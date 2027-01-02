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

private func copiedSetEntries() throws {
    var pixels: [UInt8] = [1, 2, 3]
    func copy(metadata: Bool) -> SetSnapshot {
        "/Music/Fallback.plsong".withCString { source in
            "Supplied Song Ω".withCString { name in
                "D♭ major".withCString { key in
                    pixels.withUnsafeBufferPointer { artwork in
                        var entry = PSSetEntryInfo()
                        entry.id = UInt64.max
                        entry.source = source
                        entry.name = metadata ? name : nil
                        entry.key = metadata ? key : nil
                        entry.has_initial_tempo = metadata
                        entry.initial_tempo = 120
                        entry.artwork_png = metadata ? artwork.baseAddress : nil
                        entry.artwork_size = metadata ? artwork.count : 0
                        return withUnsafePointer(to: &entry) { pointer in
                            var result = PSSetResult()
                            result.success = true
                            result.entries = pointer
                            result.entry_count = 1
                            result.active_entry_id = metadata ? UInt64.max : 0
                            return SetSnapshot(result)
                        }
                    }
                }
            }
        }
    }
    let supplied = copy(metadata: true)
    let absent = copy(metadata: false)
    pixels[0] = 0
    try require(supplied.activeEntryID == UInt64.max && supplied.entries[0].id == UInt64.max &&
                supplied.entries[0].configuredName == "Supplied Song Ω" &&
                supplied.entries[0].name == "Supplied Song Ω" && supplied.entries[0].key == "D♭ major" &&
                supplied.entries[0].initialTempo == 120 && supplied.entries[0].artwork == Data([1, 2, 3]),
                "Set summaries did not copy identities, optional metadata, or artwork before callback storage changed.")
    try require(absent.activeEntryID == nil && absent.entries[0].name == "Fallback" &&
                absent.entries[0].configuredName == nil && absent.entries[0].key == nil &&
                absent.entries[0].initialTempo == nil && absent.entries[0].artwork == nil,
                "Missing entry metadata was invented or the source fallback changed.")
}

private func setEntryRequests(source: URL) async throws {
    guard let backend = SongBackend(), case let .updated(empty) = await backend.setEntries() else {
        throw CheckFailure(message: "Could not inspect a new set backend.")
    }
    try require(empty.entries.isEmpty && empty.activeEntryID == nil && empty.song == nil && !empty.playback.hasSong,
                "A new set bridge invented an active song.")
    guard case let .loaded(first, _) = await backend.load([source]),
          case .applied = await backend.setVolume(.track(0), to: 0.25),
          case let .loaded(second, _) = await backend.load([source]),
          case let .updated(entries) = await backend.setEntries() else {
        throw CheckFailure(message: "Could not append independent songs through Swift.")
    }
    try require(first.entryID != second.entryID && first.entryID != 0 &&
                entries.entries.map(\.id) == [first.entryID, second.entryID] &&
                entries.activeEntryID == second.entryID && entries.song?.entryID == second.entryID &&
                second.tracks[0].volume == 1,
                "Swift lost entry order, active identity, or independent defaults.")
    guard case let .updated(selected) = await backend.activateEntry(first.entryID),
          case let .updated(moved) = await backend.moveEntry(first.entryID, to: 1) else {
        throw CheckFailure(message: "Swift could not activate or move an entry.")
    }
    try require(selected.song?.tracks[0].volume == 0.25 && selected.playback.status == .stopped &&
                selected.playback.position == 0 && moved.entries.map(\.id) == [second.entryID, first.entryID] &&
                moved.activeEntryID == first.entryID,
                "Swift switching lost settings or moving returned the wrong final order.")
    guard case .failed = await backend.moveEntry(first.entryID, to: -1),
          case .failed = await backend.activateEntry(0),
          case .updated = await backend.playback(.play),
          case .failed = await backend.removeEntry(first.entryID),
          case .updated = await backend.playback(.pause),
          case .failed = await backend.removeEntry(first.entryID),
          case .updated = await backend.playback(.stop),
          case let .updated(removed) = await backend.removeEntry(first.entryID) else {
        throw CheckFailure(message: "Swift did not enforce set failure and active-removal rules.")
    }
    try require(removed.entries.map(\.id) == [second.entryID] && removed.activeEntryID == nil &&
                removed.song == nil && !removed.playback.hasSong,
                "Removing an active entry left or invented an active song.")
    guard case let .updated(restored) = await backend.activateEntry(second.entryID) else {
        throw CheckFailure(message: "Swift could not reactivate the remaining entry.")
    }
    try require(restored.song?.tracks[0].volume == 1 && restored.playback.status == .stopped,
                "The remaining occurrence inherited another entry's mixer edits.")
    guard case let .ready(waveform)? = restored.song?.waveform else {
        throw CheckFailure(message: "Activation returned before its source overview was prepared.")
    }
    try require(waveform.fromCache && waveform.entryID == second.entryID,
                "Activation recalculated unchanged sources or attached another entry's waveform.")
}

private func copiedSectionsAndWaveform() throws {
    let song = "/Music/Song.als".withCString { source in
        "verse-1".withCString { firstID in
            "verse-2".withCString { secondID in
                "Verse".withCString { name in
                    let sections = [PSSectionInfo(id: firstID, name: name, start_seconds: 0.5, end_seconds: 2),
                                    PSSectionInfo(id: secondID, name: name, start_seconds: 2, end_seconds: 4)]
                    return sections.withUnsafeBufferPointer { sections in
                        var info = PSSongInfo()
                        info.source = source
                        info.sections = sections.baseAddress
                        info.section_count = sections.count
                        return LoadedSong(info)
                    }
                }
            }
        }
    }
    try require(song.sections.map(\.id) == ["verse-1", "verse-2"] &&
                song.sections.map(\.name) == ["Verse", "Verse"] && song.sectionCount == 2 &&
                song.sections[0].start == 0.5 && song.sections[0].end == 2 &&
                song.sections[1].start == 2 && song.sections[1].end == 4,
                "Section copies lost identities, repeated names, order, boundaries, or text ownership.")
    var buckets = [PSWaveformBucket(minimum: -1.5, maximum: 0.75),
                   PSWaveformBucket(minimum: 0, maximum: 0.25)]
    let copied = buckets.withUnsafeBufferPointer { buckets in
        var result = PSWaveformResult()
        result.status = PSWaveformStatusReady
        result.entry_id = UInt64.max
        result.sample_rate = 44100
        result.total_frames = 300
        result.frames_per_bucket = 256
        result.buckets = buckets.baseAddress
        result.bucket_count = buckets.count
        result.peak = 1.5
        result.from_cache = true
        return SongWaveform(result)
    }
    buckets[0] = PSWaveformBucket()
    try require(copied.entryID == UInt64.max && copied.sampleRate == 44100 && copied.totalFrames == 300 &&
                copied.framesPerBucket == 256 && copied.peak == 1.5 && copied.fromCache && copied.buckets.count == 2 &&
                copied.buckets[0].minimum == -1.5 && copied.buckets[0].maximum == 0.75 &&
                copied.buckets[1].maximum == 0.25,
                "Waveform copies lost amplitudes, source timing, entry identity, or array ownership.")
}

private func waveformRequests(source: URL) async throws {
    guard let backend = SongBackend(), case let .loaded(song, _) = await backend.load([source]),
          case let .ready(initial)? = song.waveform,
          case let .ready(waveform) = await backend.waveform(entryID: song.entryID) else {
        throw CheckFailure(message: "Swift could not prepare a source waveform.")
    }
    try require(waveform.entryID == song.entryID && waveform.sampleRate == song.sampleRate &&
                Double(waveform.totalFrames) / waveform.sampleRate == song.duration &&
                !waveform.buckets.isEmpty && !initial.fromCache && waveform.fromCache &&
                initial.entryID == song.entryID && initial.totalFrames == waveform.totalFrames && song.sections.isEmpty,
                "Swift lost waveform identity, duration, or invented source sections.")
    try await withThrowingTaskGroup(of: Void.self) { group in
        for index in 0..<12 {
            group.addTask {
                if index.isMultiple(of: 2) {
                    guard case let .ready(result) = await backend.waveform(entryID: song.entryID),
                          result.entryID == song.entryID && result.fromCache && result.buckets.count == waveform.buckets.count else {
                        throw CheckFailure(message: "Concurrent waveform requests were rejected or mixed up.")
                    }
                } else {
                    guard case .updated = await backend.playback(.inspect),
                          case .applied = await backend.setVolume(.master, to: 0.5) else {
                        throw CheckFailure(message: "Waveform preparation blocked playback or mixer requests.")
                    }
                }
            }
        }
        try await group.waitForAll()
    }
    let cancelled = Task {
        withUnsafeCurrentTask { $0?.cancel() }
        return await backend.waveform(entryID: song.entryID)
    }
    guard case .cancelled = await cancelled.value,
          case .ready = await backend.waveform(entryID: song.entryID),
          case .failed = await backend.waveform(entryID: 0) else {
        throw CheckFailure(message: "Cancellation or rejection left the Swift waveform gate blocked.")
    }
}

private func timingGridRequests(source: URL) async throws {
    func retainedGrid() async throws -> SongTimingGrid {
        guard let backend = SongBackend(), case let .loaded(stem, _) = await backend.load([source]) else {
            throw CheckFailure(message: "Could not inspect timing fixture duration.")
        }
        try require(stem.timingGrid == nil, "A stem-only song invented a timing grid.")
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }
        try FileManager.default.copyItem(at: source, to: folder.appendingPathComponent("Bass.wav"))
        let set = folder.appendingPathComponent("Timing.als")
        let xml = """
        <Ableton><LiveSet><Tracks><AudioTrack><DeviceChain><MainSequencer><Sample>
        <ArrangerAutomation><Events><AudioClip><CurrentStart Value="0"/>
        <CurrentEnd Value="\(stem.duration)"/><IsWarped Value="false"/>
        <Loop><LoopStart Value="0"/><StartRelative Value="0"/>
        <LoopEnd Value="\(stem.duration)"/><LoopOn Value="false"/></Loop>
        <SampleRef><FileRef><RelativePathType Value="3"/><RelativePath Value="Bass.wav"/>
        </FileRef></SampleRef></AudioClip></Events></ArrangerAutomation></Sample></MainSequencer>
        </DeviceChain></AudioTrack></Tracks><MasterTrack><MasterChain><Mixer>
        <Tempo><Manual Value="120"/></Tempo><TimeSignature><Manual Value="201"/>
        </TimeSignature></Mixer></MasterChain></MasterTrack></LiveSet></Ableton>
        """
        try xml.write(to: set, atomically: true, encoding: .utf8)
        guard case let .loaded(song, _) = await backend.load([set]), let grid = song.timingGrid else {
            throw CheckFailure(message: "The Swift adapter lost imported tempo or meter data.")
        }
        try require(song.sections.isEmpty, "A timing grid invented sections.")
        return grid
    }
    let grid = try await retainedGrid()
    let ticks = grid.ticks(from: 0, to: 0.5)
    try require(ticks.count == 2 && ticks[0].seconds == 0 && ticks[0].measure &&
                ticks[1].seconds == 0.5 && !ticks[1].measure,
                "Swift timing data depended on released callbacks, media files, or backend ownership.")
}

private func waveformLoadingResults() throws {
    let original = "/Music/Song.als".withCString { source in
        var song = PSSongInfo()
        song.source = source
        song.entry_id = 7
        song.duration_seconds = 10
        return LoadedSong(song)
    }
    let loaded = SongOpenResult.loaded(original, warnings: ["Import warning"])
    for failure in [WaveformResult.failed("Source changed"), .cancelled] {
        guard case let .loaded(song, warnings) = loaded.withWaveform(failure) else {
            throw CheckFailure(message: "A waveform failure became an audio loading failure.")
        }
        try require(song.entryID == original.entryID && song.source == original.source &&
                    song.duration == original.duration && warnings == ["Import warning"] &&
                    song.waveform?.failureMessage != nil && original.waveform == nil,
                    "Attaching a waveform failure changed song metadata, import warnings, or the original summary.")
    }
    guard case let .failed(message) = SongOpenResult.failed("Audio failure").withWaveform(.cancelled),
          message == "Audio failure" else {
        throw CheckFailure(message: "An audio loading failure was replaced by a waveform result.")
    }
}

private func compressedLoadingWaveforms(fixtures: URL) async throws {
    guard let backend = SongBackend() else { throw CheckFailure(message: "Could not start waveform loading backend.") }
    for name in ["tone.m4a", "tone-alac.m4a"] {
        let source = fixtures.appendingPathComponent(name)
        guard case let .loaded(song, _) = await backend.load([source]),
              case let .ready(waveform)? = song.waveform else {
            throw CheckFailure(message: "Compressed loading returned without preparing its waveform.")
        }
        try require(waveform.entryID == song.entryID && !waveform.fromCache &&
                    Double(waveform.totalFrames) / waveform.sampleRate == song.duration,
                    "Compressed loading returned another source's waveform or timeline.")
        guard case let .updated(state) = await backend.playback(.inspect), state.status == .stopped,
              state.position == 0 else {
            throw CheckFailure(message: "Waveform preparation changed stopped loading behavior.")
        }
    }
}

@main
struct SongBackendChecks {
    static func main() async throws {
        try copiedSetEntries()
        try copiedSongMetadata()
        try copiedSignalReadings()
        try copiedSectionsAndWaveform()
        try waveformLoadingResults()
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
        try await setEntryRequests(source: source)
        try await waveformRequests(source: source)
        try await timingGridRequests(source: source)
        try await compressedLoadingWaveforms(fixtures: URL(fileURLWithPath: CommandLine.arguments[1]))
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
