import SwiftUI

struct ContentView: View {
    @Bindable var workspace: SongWorkspace

    var body: some View {
        GeometryReader { geometry in
            let remainingHeight = geometry.size.height - WorkspaceStyle.setHeight
                - WorkspaceStyle.dividerHeight * 2
            let trackHeight = min(
                max(remainingHeight * WorkspaceStyle.trackShare + WorkspaceStyle.trackExtraHeight,
                    WorkspaceStyle.trackMinimumHeight),
                remainingHeight - WorkspaceStyle.mixerMinimumHeight
            )

            VStack(spacing: 0) {
                SetSection(workspace: workspace)
                    .frame(height: WorkspaceStyle.setHeight)
                    .background(WorkspaceStyle.setBackground)
                    .accessibilityIdentifier("set-section")

                WorkspaceStyle.setDivider
                    .frame(height: WorkspaceStyle.dividerHeight)

                WorkspaceStyle.trackBackground
                    .frame(height: trackHeight)
                    .overlay { SongOpeningView(workspace: workspace) }
                    .accessibilityIdentifier("track-section")

                WorkspaceStyle.mixerDivider
                    .frame(height: WorkspaceStyle.dividerHeight)

                MixerSection(workspace: workspace)
                    .id(workspace.songGeneration)
                    .frame(maxHeight: .infinity)
                    .background(WorkspaceStyle.mixerBackground)
                    .accessibilityIdentifier("mixer-section")
            }
        }
        .sheet(item: $workspace.selection) { choice in
            LiveSetSelectionView(choice: choice, open: workspace.chooseSet) {
                workspace.selection = nil
            }
        }
        .alert(item: $workspace.alert) { alert in
            if let file = alert.relinkFile {
                Alert(title: Text(alert.title), message: Text(alert.message),
                      primaryButton: .default(Text("Relink Stems")) { workspace.relinkStems(for: file) },
                      secondaryButton: .cancel())
            } else {
                Alert(title: Text(alert.title), message: Text(alert.message), dismissButton: .default(Text("OK")))
            }
        }
    }
}

private enum WorkspaceStyle {
    static let setHeight: CGFloat = 264
    static let trackMinimumHeight: CGFloat = 160
    static let mixerMinimumHeight: CGFloat = 204
    static let trackShare: CGFloat = 0.4
    static let trackExtraHeight: CGFloat = 16
    static let dividerHeight: CGFloat = 1

    static let setBackground = Color(red: 32 / 255, green: 32 / 255, blue: 32 / 255)
    static let trackBackground = Color(red: 20 / 255, green: 20 / 255, blue: 20 / 255)
    static let mixerBackground = Color(red: 34 / 255, green: 34 / 255, blue: 34 / 255)
    static let setDivider = Color(red: 51 / 255, green: 51 / 255, blue: 51 / 255)
    static let mixerDivider = Color(red: 56 / 255, green: 56 / 255, blue: 56 / 255)
}
