import SwiftUI

struct SongOpeningView: View {
    let workspace: SongWorkspace

    var body: some View {
        VStack(spacing: 16) {
            if let song = workspace.song {
                HStack(spacing: 16) {
                    if let artwork = song.artwork, let image = NSImage(data: artwork) {
                        Image(nsImage: image)
                            .resizable()
                            .scaledToFit()
                            .frame(width: 64, height: 64)
                            .accessibilityLabel("Album artwork")
                    }
                    VStack(alignment: .leading, spacing: 6) {
                        Text(song.name).font(.headline).lineLimit(1).help(song.source.path)
                        Text("\(song.tracks.count) tracks · \(Int(song.sampleRate)) Hz · \(duration(song.duration))")
                            .font(.subheadline).foregroundStyle(.secondary)
                        Text(workspace.playback.status.rawValue).font(.caption).foregroundStyle(.secondary)
                    }
                }
                .padding(.horizontal, 24)
            }
            if workspace.isLoading {
                ProgressView(workspace.loadingMessage).controlSize(.small)
            }
        }
    }

    private func duration(_ seconds: Double) -> String {
        let seconds = Int(seconds)
        return String(format: "%d:%02d", seconds / 60, seconds % 60)
    }
}

struct LiveSetSelectionView: View {
    let choice: LiveSetChoice
    let open: (URL) -> Void
    let cancel: () -> Void
    @State private var selected: URL?

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Choose a Live Set").font(.headline)
            Text("This project contains multiple Live Sets.").foregroundStyle(.secondary)
            List(choice.candidates, id: \.self, selection: $selected) { file in
                Text(file.lastPathComponent).help(file.path).tag(file)
            }
            .frame(height: 180)
            HStack {
                Spacer()
                Button("Cancel", action: cancel).keyboardShortcut(.cancelAction)
                Button("Open") {
                    if let selected { open(selected) }
                }
                .keyboardShortcut(.defaultAction)
                .disabled(selected == nil)
            }
        }
        .padding(24)
        .frame(width: 420)
    }
}
