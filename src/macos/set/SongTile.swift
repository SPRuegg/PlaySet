import SwiftUI

struct SongTile: View {
    static let coverSize: CGFloat = 184
    private static let cornerRadius: CGFloat = 10
    let entry: SetEntrySummary
    let isActive: Bool
    let focus: FocusState<UInt64?>.Binding
    let moveLeft: (() -> Void)?
    let moveRight: (() -> Void)?
    let onHoverStateChange: (Bool) -> Void
    let activate: () -> Void
    @Environment(\.isEnabled) private var isEnabled
    @State private var artwork: NSImage?
    @State private var isHovered = false

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            coverButton
            details
        }
        .frame(width: Self.coverSize, alignment: .leading)
        .onDisappear { onHoverStateChange(false) }
        .onChange(of: entry.artwork, initial: true) { _, data in
            artwork = data.flatMap { NSImage(data: $0) }
        }
    }

    private var coverButton: some View {
        interactiveCover
            .help(helpText)
            .accessibilityLabel(entry.name)
            .accessibilityValue(accessibilitySummary)
            .accessibilityAddTraits(isActive ? .isSelected : [])
            .accessibilityIdentifier("set-entry-\(entry.id)")
            .accessibilityActions {
                if let moveLeft { Button("Move Left", action: moveLeft) }
                if let moveRight { Button("Move Right", action: moveRight) }
            }
    }

    private var interactiveCover: some View {
        Button(action: activate) { cover }
            .buttonStyle(.plain)
            .contentShape(RoundedRectangle(cornerRadius: Self.cornerRadius))
            .focused(focus, equals: entry.id)
            .focusEffectDisabled()
            .onHover {
                isHovered = $0
                onHoverStateChange($0)
            }
            .onKeyPress(keys: [.leftArrow, .rightArrow], phases: .down) { press in
                guard isEnabled, press.modifiers.contains(.option) else { return .ignored }
                if press.key == .leftArrow { moveLeft?() }
                else { moveRight?() }
                return .handled
            }
    }

    private var details: some View {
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

    private var helpText: String {
        let instructions = "Hold and drag to reorder. Option–Left/Right moves one position."
        let labels = [entry.name] + metadataLabels + [entry.source.path, instructions]
        return labels.joined(separator: "\n")
    }

    private var accessibilitySummary: String {
        let status: [String] = isActive ? ["Active song"] : []
        return (status + metadataLabels).joined(separator: ", ")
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
        if focus.wrappedValue == entry.id { return Color(white: 223 / 255) }
        if isActive { return Color(white: 169 / 255) }
        return Color(white: isEnabled && isHovered ? 147 / 255 : 68 / 255)
    }
}
