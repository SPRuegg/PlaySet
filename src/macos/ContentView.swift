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
        .frame(minWidth: 480, maxWidth: .infinity, minHeight: 320, maxHeight: .infinity)
    }
}
