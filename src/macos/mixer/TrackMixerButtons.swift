import AppKit
import SwiftUI

struct TrackMixerButtons: View {
    let name: String
    let state: TrackMixerState?
    let onMute: () -> Void
    let onSolo: (Bool) -> Void
    let onHoverStateChange: (Bool) -> Void

    var body: some View {
        HStack(spacing: 8) {
            Button {
                onSolo(NSEvent.modifierFlags.contains(.command))
            } label: {
                Text("S")
                    .frame(width: 22, height: 22)
            }
            .buttonStyle(TrackMixerButtonStyle(active: state?.solo == true, cornerRadius: 11))
            .accessibilityLabel("\(name) solo")
            .accessibilityValue(state?.solo == true ? "On" : "Off")
            .accessibilityAddTraits(state?.solo == true ? .isSelected : [])
            .help("Solo this track. Command-click to add or remove it from the Soli selection.")
            .contextMenu {
                Button(state?.solo == true ? "Remove from Soli" : "Add to Soli") { onSolo(true) }
            }

            Button(action: onMute) {
                Text("Mute")
                    .frame(width: 46, height: 22)
            }
            .buttonStyle(TrackMixerButtonStyle(active: state?.muted == true, cornerRadius: 4))
            .accessibilityLabel("\(name) mute")
            .accessibilityValue(state?.muted == true ? "On" : "Off")
            .accessibilityAddTraits(state?.muted == true ? .isSelected : [])
            .help("Mute this track without changing its volume. Muted tracks stay silent when soloed.")
        }
        .onHover(perform: onHoverStateChange)
        .accessibilityElement(children: .contain)
        .accessibilityLabel("\(name) controls")
    }
}

private struct TrackMixerButtonStyle: ButtonStyle {
    let active: Bool
    let cornerRadius: CGFloat
    @Environment(\.isEnabled) private var isEnabled
    @State private var isHovered = false

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 10, weight: .medium))
            .foregroundStyle(Color(white: active ? 1 : 135 / 255))
            .background {
                RoundedRectangle(cornerRadius: cornerRadius)
                    .fill(Color(white: active ? 0 : 20 / 255))
            }
            .overlay {
                RoundedRectangle(cornerRadius: cornerRadius)
                    .strokeBorder(Color(white: isEnabled && (isHovered || configuration.isPressed)
                                        ? 120 / 255 : (active ? 0 : 52 / 255)), lineWidth: 1)
            }
            .brightness(isEnabled && configuration.isPressed ? 0.08 : 0)
            .opacity(isEnabled ? 1 : 0.4)
            .contentShape(RoundedRectangle(cornerRadius: cornerRadius))
            .onHover { isHovered = $0 }
    }
}
