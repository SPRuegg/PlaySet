import SwiftUI

struct MixerButtonStyle: ButtonStyle {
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
