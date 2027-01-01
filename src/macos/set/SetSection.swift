import SwiftUI

struct SetSection: View {
    let workspace: SongWorkspace
    @State private var scrollPosition = ScrollPosition(edge: .leading)
    @State private var scrollMetrics = SetScrollMetrics()
    @State private var scrollDragOrigin: CGFloat?
    @State private var hoveredTile: SetHoverTarget?
    @GestureState private var isPanning = false

    var body: some View {
        GeometryReader { geometry in
            ScrollViewReader { scroller in
                ScrollView(.horizontal) {
                    LazyHStack(alignment: .top, spacing: 18) {
                        ForEach(workspace.entries) { entry in
                            SongTile(entry: entry, isActive: entry.id == workspace.activeEntryID,
                                     onHoverStateChange: { setHoveredTile(.song(entry.id), hovered: $0) }) {
                                workspace.activateEntry(entry.id)
                            }
                            .disabled(!workspace.canOpen)
                            .id(entry.id)
                        }
                        AddSongTile(onHoverStateChange: { setHoveredTile(.add, hovered: $0) },
                                    action: workspace.openSong)
                            .disabled(!workspace.canOpen)
                    }
                    .padding(.horizontal, 24)
                    .padding(.top, 24)
                    .padding(.bottom, 8)
                    .frame(minWidth: geometry.size.width, minHeight: geometry.size.height, alignment: .topLeading)
                    .contentShape(Rectangle())
                    // Keep drags from activating tiles even when the row fits without scrolling.
                    .highPriorityGesture(panGesture)
                }
                .scrollIndicators(.hidden)
                .scrollPosition($scrollPosition)
                .onScrollGeometryChange(for: SetScrollMetrics.self) { geometry in
                    SetScrollMetrics(offset: geometry.contentOffset.x,
                        maximumOffset: max(0, geometry.contentSize.width - geometry.containerSize.width))
                } action: { _, metrics in
                    scrollMetrics = metrics
                }
                .onChange(of: isPanning) { _, active in
                    if !active { scrollDragOrigin = nil }
                }
                .pointerStyle(pointerStyle)
                .accessibilityLabel("Set songs")
                .onChange(of: workspace.activeEntryID) { _, id in
                    if let id { scroller.scrollTo(id, anchor: .center) }
                }
            }
        }
    }

    private var canScroll: Bool { scrollMetrics.maximumOffset > 0 }

    private var pointerStyle: PointerStyle {
        if canScroll && isPanning { return .grabActive }
        if hoveredTile != nil && workspace.canOpen { return .link }
        return canScroll ? .grabIdle : .default
    }

    private func setHoveredTile(_ tile: SetHoverTarget, hovered: Bool) {
        if hovered { hoveredTile = tile }
        else if hoveredTile == tile { hoveredTile = nil }
    }

    private var panGesture: some Gesture {
        DragGesture(minimumDistance: 4, coordinateSpace: .global)
            .updating($isPanning) { _, active, _ in active = true }
            .onChanged { event in
                guard canScroll else { return }
                if scrollDragOrigin == nil { scrollDragOrigin = scrollMetrics.offset }
                let requested = (scrollDragOrigin ?? scrollMetrics.offset) - event.translation.width
                scrollPosition.scrollTo(x: min(scrollMetrics.maximumOffset, max(0, requested)))
            }
    }
}

private struct SetScrollMetrics: Equatable {
    var offset: CGFloat = 0
    var maximumOffset: CGFloat = 0
}

private enum SetHoverTarget: Equatable {
    case song(UInt64)
    case add
}
