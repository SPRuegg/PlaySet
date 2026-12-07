import SwiftUI

struct ContentView: View {
    var body: some View {
        VStack(spacing: 8) {
            Text("PlaySet")
                .font(.largeTitle)
                .fontWeight(.semibold)
            Text("macOS application shell")
                .foregroundStyle(.secondary)
        }
        .padding(32)
    }
}
