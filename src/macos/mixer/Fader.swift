import SwiftUI

struct Fader<Meters: View>: View {
    let name: String
    @Binding var level: Double
    let meters: Meters
    let focus: FocusState<Int?>.Binding
    let focusIndex: Int
    let onDragStateChange: (Bool) -> Void
    let onHoverStateChange: (Bool) -> Void
    @Environment(\.isEnabled) private var isEnabled
    @State private var isThumbHovered = false
    @State private var dragOrigin: Double?
    @GestureState private var isDragging = false
    @Namespace private var dragSpace

    var body: some View {
        VStack(spacing: 8) {
            stage
                .frame(minHeight: 120)
            Text(name)
                .font(.system(size: 12))
                .foregroundStyle(isEnabled ? FaderStyle.label : FaderStyle.markLabel)
                .lineLimit(1)
                .truncationMode(.tail)
                .frame(maxWidth: .infinity)
                .frame(height: 22)
                .help(name)
        }
        .padding(.horizontal, 12)
        .padding(.top, 14)
        .padding(.bottom, 10)
        .frame(width: 112)
        .accessibilityElement(children: .contain)
    }

    private var stage: some View {
        GeometryReader { geometry in
            let center = geometry.size.width / 2
            let travel = max(1, geometry.size.height - FaderStyle.thumbHeight)
            let thumbY = FaderStyle.thumbHeight / 2 + FaderScale.position(for: level) * travel

            ZStack(alignment: .topLeading) {
                meters
                    .frame(width: 12, height: geometry.size.height)
                    .position(x: -6, y: geometry.size.height / 2)
                    .allowsHitTesting(false)

                ForEach(0...FaderScale.decibels.count, id: \.self) { index in
                    let y = FaderStyle.thumbHeight / 2
                        + Double(index) / Double(FaderScale.decibels.count) * travel
                    Rectangle()
                        .fill(index == 0 ? FaderStyle.originalMark : FaderStyle.mark)
                        .frame(width: index.isMultiple(of: 2) ? 40 : 20, height: 1)
                        .position(x: center, y: y)
                    if index.isMultiple(of: 2) {
                        Text(index == FaderScale.decibels.count ? "−∞" : String(Int(FaderScale.decibels[index])))
                            .font(.system(size: 9))
                            .foregroundStyle(FaderStyle.markLabel)
                            .frame(width: 20, alignment: .trailing)
                            .position(x: 9, y: y)
                    }
                }
                .allowsHitTesting(false)
                .accessibilityHidden(true)

                RoundedRectangle(cornerRadius: 3)
                    .fill(FaderStyle.rail)
                    .frame(width: 5, height: geometry.size.height)
                    .position(x: center, y: geometry.size.height / 2)
                    .allowsHitTesting(false)
                    .accessibilityHidden(true)

                Color.clear
                    .frame(width: 20, height: geometry.size.height)
                    .contentShape(Rectangle())
                    .gesture(SpatialTapGesture(coordinateSpace: .named(dragSpace))
                        .onEnded { event in
                            guard isEnabled else { return }
                            level = FaderScale.level(at: (event.location.y - FaderStyle.thumbHeight / 2) / travel)
                            focus.wrappedValue = nil
                        })
                    .position(x: center, y: geometry.size.height / 2)

                thumb
                    .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .named(dragSpace))
                        .updating($isDragging) { _, active, _ in active = true }
                        .onChanged { event in
                            guard isEnabled else { return }
                            focus.wrappedValue = focusIndex
                            if dragOrigin == nil { dragOrigin = FaderScale.position(for: level) }
                            level = FaderScale.level(at: (dragOrigin ?? 0) + event.translation.height / travel)
                        }
                        .onEnded { _ in
                            dragOrigin = nil
                            clearFocus()
                        })
                    .simultaneousGesture(TapGesture(count: 2).onEnded {
                        guard isEnabled else { return }
                        level = 1
                        dragOrigin = nil
                    })
                    .position(x: center, y: thumbY)

                if isEnabled && isThumbHovered {
                    Text(FaderScale.label(for: level))
                        .font(.system(size: 10).monospacedDigit())
                        .foregroundStyle(FaderStyle.label)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 3)
                        .background(FaderStyle.tooltip, in: RoundedRectangle(cornerRadius: 4))
                        .fixedSize()
                        .position(x: center, y: thumbY - FaderStyle.thumbHeight / 2 - 16)
                        .allowsHitTesting(false)
                }
            }
        }
        .coordinateSpace(name: dragSpace)
        .allowsHitTesting(isEnabled)
        .onChange(of: isEnabled) { _, enabled in
            if !enabled {
                isThumbHovered = false
                dragOrigin = nil
                onHoverStateChange(false)
                onDragStateChange(false)
                clearFocus()
            }
        }
        .onChange(of: isDragging) { _, active in
            onDragStateChange(active && isEnabled)
            if !active {
                dragOrigin = nil
                clearFocus()
            }
        }
    }

    private var thumb: some View {
        RoundedRectangle(cornerRadius: 3)
            .fill(FaderStyle.thumb)
            .brightness(isEnabled && isThumbHovered && !isDragging ? 0.03 : 0)
            .overlay {
                RoundedRectangle(cornerRadius: 3)
                    .strokeBorder(isEnabled && (isDragging || isFocused) ? FaderStyle.originalMark : .clear, lineWidth: 1)
            }
            .overlay {
                Rectangle()
                    .fill(isEnabled ? (isDragging ? .white : FaderStyle.label) : FaderStyle.inactiveLine)
                    .frame(width: 34, height: 2)
            }
            .shadow(color: .black.opacity(isEnabled && isDragging ? 0.55 : 0.3),
                    radius: isEnabled && isDragging ? 4 : 2, y: 2)
            .frame(width: 44, height: FaderStyle.thumbHeight)
            .contentShape(RoundedRectangle(cornerRadius: 3))
            .onHover { hovered in
                isThumbHovered = hovered
                onHoverStateChange(hovered)
            }
            .focusable(isEnabled)
            .focused(focus, equals: focusIndex)
            .focusEffectDisabled()
            .onKeyPress(.upArrow) { adjust(by: -0.01); return .handled }
            .onKeyPress(.downArrow) { adjust(by: 0.01); return .handled }
            .accessibilityElement(children: .ignore)
            .accessibilityLabel("\(name) volume")
            .accessibilityValue(FaderScale.label(for: level))
            .accessibilityAdjustableAction { direction in
                switch direction {
                case .increment: adjust(by: -0.01)
                case .decrement: adjust(by: 0.01)
                @unknown default: break
                }
            }
            .help("Drag to adjust. Double-click the thumb to reset to original volume.")
    }

    private var isFocused: Bool { focus.wrappedValue == focusIndex }

    private func clearFocus() {
        if isFocused { focus.wrappedValue = nil }
    }

    private func adjust(by distance: Double) {
        guard isEnabled else { return }
        level = FaderScale.level(at: FaderScale.position(for: level) + distance)
    }
}

private enum FaderStyle {
    static let thumbHeight: CGFloat = 32
    static let inactiveLine = Color(white: 17 / 255)
    static let rail = Color(red: 16 / 255, green: 16 / 255, blue: 16 / 255)
    static let mark = Color(red: 82 / 255, green: 82 / 255, blue: 82 / 255)
    static let originalMark = Color(red: 157 / 255, green: 157 / 255, blue: 157 / 255)
    static let label = Color(red: 223 / 255, green: 223 / 255, blue: 223 / 255)
    static let markLabel = Color(red: 135 / 255, green: 135 / 255, blue: 135 / 255)
    static let tooltip = Color(red: 19 / 255, green: 19 / 255, blue: 19 / 255)
    static let thumb = LinearGradient(stops: [
        .init(color: Color(red: 25 / 255, green: 25 / 255, blue: 25 / 255), location: 0),
        .init(color: Color(red: 13 / 255, green: 13 / 255, blue: 13 / 255), location: 0.32),
        .init(color: Color(red: 3 / 255, green: 3 / 255, blue: 3 / 255), location: 0.48),
        .init(color: Color(red: 3 / 255, green: 3 / 255, blue: 3 / 255), location: 0.52),
        .init(color: Color(red: 13 / 255, green: 13 / 255, blue: 13 / 255), location: 0.68),
        .init(color: Color(red: 25 / 255, green: 25 / 255, blue: 25 / 255), location: 1)
    ], startPoint: .top, endPoint: .bottom)
}
