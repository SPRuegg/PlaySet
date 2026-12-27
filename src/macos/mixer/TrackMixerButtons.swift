import AppKit
import SwiftUI

struct TrackMixerButtons: View {
    let name: String
    let state: TrackMixerState?
    let onMute: () -> Void
    let onSolo: (Bool) -> Void
    let onHoverStateChange: (Bool) -> Void

    var body: some View {
        HStack(spacing: 16) {
            Button {
                onSolo(NSEvent.modifierFlags.contains(.command))
            } label: {
                Text("S")
                    .frame(width: 22, height: 22)
            }
            .buttonStyle(MixerButtonStyle(active: state?.solo == true, cornerRadius: 11))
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
            .buttonStyle(MixerButtonStyle(active: state?.muted == true, cornerRadius: 4))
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
