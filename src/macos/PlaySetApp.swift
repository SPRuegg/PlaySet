import SwiftUI

@main
struct PlaySetApp: App {
    var body: some Scene {
        Window("PlaySet", id: "main") {
            ContentView()
                .frame(minWidth: 900, maxWidth: .infinity, minHeight: 800, maxHeight: .infinity)
                .preferredColorScheme(.dark)
                .containerBackground(Color(red: 30 / 255, green: 32 / 255, blue: 32 / 255), for: .window)
                .toolbarBackgroundVisibility(.hidden, for: .windowToolbar)
        }
        .defaultSize(width: 1000, height: 800)
        .windowStyle(.titleBar)
        .windowResizability(.contentMinSize)
    }
}
