import SwiftUI

struct MasterMuteButton: View {
    let muted: Bool
    let onToggle: () -> Void

    var body: some View {
        Button(action: onToggle) {
            Text("Mute")
                .frame(width: 64, height: 22)
        }
        .buttonStyle(MixerButtonStyle(active: muted, cornerRadius: 4))
        .accessibilityLabel("Master mute")
        .accessibilityValue(muted ? "On" : "Off")
        .accessibilityAddTraits(muted ? .isSelected : [])
        .help("Mute the combined output without changing master volume or track settings.")
    }
}
