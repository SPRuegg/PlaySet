import SwiftUI

struct AddSongTile: View {
    let onHoverStateChange: (Bool) -> Void
    let action: () -> Void
    @Environment(\.isEnabled) private var isEnabled
    @State private var isHovered = false
    @FocusState private var isFocused: Bool

    var body: some View {
        Button(action: action) {
            VStack(spacing: 16) {
                Image(systemName: "plus")
                    .font(.system(size: 29, weight: .ultraLight))
                    .foregroundStyle(Color(white: 153 / 255))
                Text("Add a song")
                    .font(.system(size: 15))
                    .foregroundStyle(Color(white: 170 / 255))
            }
            .frame(width: SongTile.coverSize, height: SongTile.coverSize)
            .background {
                RoundedRectangle(cornerRadius: 10)
                    .fill(Color(white: isEnabled && isHovered ? 23 / 255 : 27 / 255))
            }
            .overlay {
                RoundedRectangle(cornerRadius: 10)
                    .strokeBorder(borderColor, lineWidth: 1)
            }
            .contentShape(RoundedRectangle(cornerRadius: 10))
        }
        .buttonStyle(.plain)
        .focused($isFocused)
        .focusEffectDisabled()
        .onHover {
            isHovered = $0
            onHoverStateChange($0)
        }
        .onDisappear { onHoverStateChange(false) }
        .help("Open a song and add it to the set")
        .accessibilityLabel("Add a song")
        .accessibilityIdentifier("add-song")
    }

    private var borderColor: Color {
        if isFocused { return Color(white: 223 / 255) }
        return Color(white: isEnabled && isHovered ? 147 / 255 : 51 / 255)
    }
}
