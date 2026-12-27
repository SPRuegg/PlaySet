import AppKit
import SwiftUI

struct MixerSection: View {
    @Bindable var workspace: SongWorkspace
    @State private var scrollPosition = ScrollPosition(edge: .leading)
    @State private var scrollMetrics = ScrollMetrics()
    @State private var scrollDragOrigin: CGFloat?
    @State private var hoverLocation: CGPoint?
    @State private var hoveredFader: Int?
    @State private var isHoveringTrackControls = false
    @State private var isAdjustingFader = false
    @GestureState private var isPanning = false
    @FocusState private var focusedFader: Int?
    @FocusState private var isMixerFocused: Bool

    var body: some View {
        let tracks = workspace.song?.tracks
        let trackCount = tracks?.count ?? 10
        let generation = workspace.songGeneration

        GeometryReader { geometry in
            let stripHeight = geometry.size.height

            ScrollViewReader { scroller in
                HStack(alignment: .top, spacing: 0) {
                    ScrollView(.horizontal) {
                        HStack(spacing: 0) {
                            ForEach(0..<trackCount, id: \.self) { index in
                                let name = tracks?[index].name ?? "Track \(index + 1)"
                                let id = tracks?[index].id ?? index
                                VStack(spacing: 0) {
                                    TrackMixerButtons(name: name,
                                        state: workspace.trackMixerStates.first { $0.id == id },
                                        onMute: {
                                            workspace.toggleTrackMixer(.mute, trackID: id, for: generation)
                                        },
                                        onSolo: { additive in
                                            workspace.toggleTrackMixer(additive ? .soli : .solo,
                                                                       trackID: id, for: generation)
                                        },
                                        onHoverStateChange: { isHoveringTrackControls = $0 })
                                        .disabled(!workspace.canAdjustTrackMixer)
                                        .frame(height: 30)
                                        .offset(x: -19, y: 9)

                                    Fader(name: name,
                                          level: volumeBinding(.track(id), generation: generation),
                                          meters: TrackSignalMeter(workspace: workspace, trackID: id, name: name),
                                          focus: $focusedFader, focusIndex: index,
                                          onDragStateChange: { isAdjustingFader = $0 },
                                          onHoverStateChange: { setHoveredFader(index, hovered: $0) })
                                        .disabled(!isEnabled)
                                }
                                .id(index)
                            }
                        }
                        .padding(.horizontal, 12)
                        .frame(height: stripHeight)
                        .contentShape(Rectangle())
                        .gesture(panGesture, including: canScroll ? .all : .subviews)
                    }
                    .scrollIndicators(.hidden)
                    .scrollPosition($scrollPosition)
                    .onScrollGeometryChange(for: ScrollMetrics.self) { geometry in
                        ScrollMetrics(offset: geometry.contentOffset.x,
                                      maximumOffset: max(0, geometry.contentSize.width - geometry.containerSize.width),
                                      viewportWidth: geometry.containerSize.width)
                    } action: { _, metrics in
                        scrollMetrics = metrics
                    }
                    .onChange(of: isPanning) { _, active in
                        if !active { scrollDragOrigin = nil }
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .accessibilityLabel("Track faders")

                    Rectangle()
                        .fill(Color(white: 56 / 255))
                        .frame(width: 1)

                    VStack(spacing: 0) {
                        MasterMuteButton(muted: workspace.masterMuted) {
                            workspace.toggleMasterMute(for: generation)
                        }
                        .disabled(!workspace.canAdjustMasterMute)
                        .frame(width: 112, height: 30)
                        .offset(y: 9)
                        Fader(name: "Master", level: volumeBinding(.master, generation: generation),
                              meters: MasterSignalMeter(workspace: workspace),
                              focus: $focusedFader, focusIndex: trackCount,
                              onDragStateChange: { isAdjustingFader = $0 },
                              onHoverStateChange: { setHoveredFader(trackCount, hovered: $0) })
                            .disabled(!isEnabled)
                    }
                        .padding(.horizontal, 12)
                        .frame(height: stripHeight)
                }
                .onContinuousHover { phase in
                    switch phase {
                    case let .active(location):
                        hoverLocation = location
                    case .ended:
                        hoverLocation = nil
                    }
                    updateCursor()
                }
                .onChange(of: isDragging) { _, _ in updateCursor() }
                .onChange(of: isEnabled) { _, _ in updateCursor() }
                .onChange(of: hoveredFader) { _, _ in updateCursor() }
                .onChange(of: isHoveringTrackControls) { _, _ in updateCursor() }
                .onChange(of: scrollMetrics) { _, _ in updateCursor() }
                .onDisappear {
                    if hoverLocation != nil || isDragging { NSCursor.arrow.set() }
                }
                .focusable()
                .focused($isMixerFocused)
                .focusEffectDisabled()
                .defaultFocus($isMixerFocused, true)
                .onKeyPress(keys: [.tab], phases: .down) { press in
                    guard isEnabled else { return .ignored }
                    let count = trackCount + 1
                    let step = press.modifiers.contains(.shift) ? -1 : 1
                    let next: Int
                    if let current = focusedFader {
                        next = (current + step + count) % count
                    } else {
                        next = step > 0 ? 0 : count - 1
                    }
                    if (0..<trackCount).contains(next) { scroller.scrollTo(next) }
                    focusedFader = next
                    return .handled
                }
            }
        }
    }

    private var isEnabled: Bool { workspace.canAdjustVolumes }

    private func volumeBinding(_ target: VolumeTarget, generation: UUID) -> Binding<Double> {
        Binding(get: { workspace.volume(for: target) },
                set: { workspace.setVolume(target, to: $0, for: generation) })
    }

    private var isDragging: Bool { isPanning || isAdjustingFader }

    private var canScroll: Bool { scrollMetrics.maximumOffset > 0 }

    private func setHoveredFader(_ index: Int, hovered: Bool) {
        if hovered {
            hoveredFader = index
        } else if hoveredFader == index {
            hoveredFader = nil
        }
    }

    private func updateCursor() {
        if isDragging {
            NSCursor.closedHand.set()
        } else if isHoveringTrackControls {
            NSCursor.arrow.set()
        } else if let location = hoverLocation,
                  (isEnabled && hoveredFader != nil) || (canScroll && location.x < scrollMetrics.viewportWidth) {
            NSCursor.openHand.set()
        } else {
            NSCursor.arrow.set()
        }
    }

    private var panGesture: some Gesture {
        DragGesture(minimumDistance: 4, coordinateSpace: .global)
            .updating($isPanning) { _, active, _ in active = true }
            .onChanged { event in
                if scrollDragOrigin == nil { scrollDragOrigin = scrollMetrics.offset }
                let requested = (scrollDragOrigin ?? scrollMetrics.offset) - event.translation.width
                scrollPosition.scrollTo(x: min(scrollMetrics.maximumOffset, max(0, requested)))
            }
    }
}

private struct ScrollMetrics: Equatable {
    var offset: CGFloat = 0
    var maximumOffset: CGFloat = 0
    var viewportWidth: CGFloat = 0
}
