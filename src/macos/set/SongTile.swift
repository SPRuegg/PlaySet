import SwiftUI

struct SongTile: View {
    private static let coverSize: CGFloat = 184
    private static let cornerRadius: CGFloat = 10
    let entry: SetEntrySummary
    let isActive: Bool
    let onHoverStateChange: (Bool) -> Void
    let activate: () -> Void
    @Environment(\.isEnabled) private var isEnabled
    @State private var artwork: NSImage?
    @State private var isHovered = false
    @FocusState private var isFocused: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Button(action: activate) { cover }
                .buttonStyle(.plain)
                .contentShape(RoundedRectangle(cornerRadius: Self.cornerRadius))
                .focused($isFocused)
                .focusEffectDisabled()
                .onHover {
                    isHovered = $0
                    onHoverStateChange($0)
                }
                .help(([entry.name] + metadataLabels + [entry.source.path]).joined(separator: "\n"))
                .accessibilityLabel(entry.name)
                .accessibilityValue(([isActive ? "Active song" : nil].compactMap { $0 } + metadataLabels)
                    .joined(separator: ", "))
                .accessibilityAddTraits(isActive ? .isSelected : [])
                .accessibilityIdentifier("set-entry-\(entry.id)")
            VStack(alignment: .leading, spacing: 2) {
                Text(entry.name)
                    .font(.system(size: 14, weight: .medium))
                    .foregroundStyle(Color(white: 223 / 255))
                    .lineLimit(1)
                    .truncationMode(.tail)
                    .frame(height: 20, alignment: .leading)
                metadata
            }
            .help(entry.name)
            .accessibilityHidden(true)
        }
        .frame(width: Self.coverSize, alignment: .leading)
        .onDisappear { onHoverStateChange(false) }
        .onChange(of: entry.artwork, initial: true) { _, data in
            artwork = data.flatMap { NSImage(data: $0) }
        }
    }

    private var cover: some View {
        RoundedRectangle(cornerRadius: Self.cornerRadius)
            .fill(Color(white: 37 / 255))
            .overlay {
                if let artwork {
                    Image(nsImage: artwork)
                        .resizable()
                        .scaledToFill()
                }
            }
            .frame(width: Self.coverSize, height: Self.coverSize)
            .clipShape(RoundedRectangle(cornerRadius: Self.cornerRadius))
            .overlay {
                RoundedRectangle(cornerRadius: Self.cornerRadius)
                    .strokeBorder(borderColor, lineWidth: 2)
            }
            .accessibilityHidden(true)
    }

    private var metadata: some View {
        HStack(spacing: 8) {
            if let key = entry.key { Text(key).lineLimit(1).truncationMode(.tail) }
            if let tempoLabel { Text(tempoLabel).fixedSize() }
        }
        .font(.system(size: 12))
        .foregroundStyle(Color(white: 155 / 255))
        .frame(maxWidth: .infinity, alignment: .leading)
        .frame(height: 16)
    }

    private var tempoLabel: String? {
        entry.initialTempo.map {
            $0.formatted(.number.grouping(.never).precision(.fractionLength(0...2))) + " BPM"
        }
    }

    private var metadataLabels: [String] { [entry.key, tempoLabel].compactMap { $0 } }

    private var borderColor: Color {
        if isFocused { return Color(white: 223 / 255) }
        if isActive { return Color(white: 169 / 255) }
        return Color(white: isEnabled && isHovered ? 147 / 255 : 68 / 255)
    }
}
