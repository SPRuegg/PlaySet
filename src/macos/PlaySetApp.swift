import SwiftUI

@main
struct PlaySetApp: App {
    @State private var workspace = SongWorkspace()

    var body: some Scene {
        Window("PlaySet", id: "main") {
            ContentView(workspace: workspace)
                .frame(minWidth: 900, maxWidth: .infinity, minHeight: 800, maxHeight: .infinity)
                .preferredColorScheme(.dark)
                .containerBackground(Color(red: 30 / 255, green: 32 / 255, blue: 32 / 255), for: .window)
                .toolbarBackgroundVisibility(.hidden, for: .windowToolbar)
        }
        .defaultSize(width: 1000, height: 800)
        .windowStyle(.titleBar)
        .windowResizability(.contentMinSize)
        .commands {
            CommandGroup(replacing: .newItem) {
                Button("Open Song…", action: workspace.openSong)
                    .keyboardShortcut("o", modifiers: .command)
                    .disabled(!workspace.canChangeSong)
            }
            CommandMenu("Playback") {
                Button("Play", action: workspace.play).disabled(!workspace.canPlay)
                Button("Pause", action: workspace.pause).disabled(!workspace.canPause)
                Button("Stop", action: workspace.stop).disabled(!workspace.canStop)
            }
        }
    }
}
