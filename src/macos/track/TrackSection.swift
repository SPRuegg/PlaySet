import SwiftUI

struct TrackSection: View {
    let workspace: SongWorkspace

    var body: some View {
        ZStack(alignment: .topLeading) {
            if let song = workspace.song {
                TrackTimeline(duration: song.duration, playback: workspace.playback,
                              receivedAt: workspace.playbackReceivedAt, drawing: workspace.waveformDrawing,
                              grid: song.timingGrid, sections: song.sections)
                    .id(workspace.songGeneration)
                if let error = waveformError(for: song) {
                    Label("Waveform unavailable", systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .help(error)
                        .accessibilityLabel("Waveform unavailable: \(error)")
                        .padding(.leading, 40)
                        .padding(.top, TrackTimelineLayout.topSpace + 20)
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private func waveformError(for song: LoadedSong) -> String? {
        if let message = song.waveform?.failureMessage { return message }
        if case .ready? = song.waveform, workspace.waveformDrawing == nil {
            return "The waveform drawing could not be prepared."
        }
        return nil
    }
}
