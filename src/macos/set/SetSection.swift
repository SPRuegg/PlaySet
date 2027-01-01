import SwiftUI

struct SetSection: View {
    private static let spacing: CGFloat = 18
    private static let inset: CGFloat = 24
    private static let dragThreshold: CGFloat = 4
    let workspace: SongWorkspace
    @State private var scrollPosition = ScrollPosition(edge: .leading)
    @State private var scrollMetrics = SetScrollMetrics()
    @State private var hoveredTile: SetPointerTarget?
    @State private var press: SetPointerPress?
    @State private var reorder: SongReorder?
    @State private var isCommittingReorder = false
    @GestureState private var pointerIsDown = false
    @FocusState private var focusedEntry: UInt64?

    var body: some View {
        GeometryReader { geometry in
            ScrollViewReader { scroller in
                ScrollView(.horizontal) {
                    // Keep the dragged entry mounted while scrolling past its original position.
                    HStack(alignment: .top, spacing: Self.spacing) {
                        ForEach(Array(workspace.entries.enumerated()), id: \.element.id) { index, entry in
                            songTile(entry, at: index)
                        }
                        AddSongTile(onHoverStateChange: { setHoveredTile(.add, hovered: $0) },
                                    action: workspace.openSong)
                            .disabled(!workspace.canChangeSong)
                    }
                    .padding(.horizontal, Self.inset)
                    .padding(.top, Self.inset)
                    .padding(.bottom, 8)
                    .frame(minWidth: geometry.size.width, minHeight: geometry.size.height, alignment: .topLeading)
                    .contentShape(Rectangle())
                    .highPriorityGesture(pointerGesture(in: geometry.frame(in: .global)))
                }
                .scrollIndicators(.hidden)
                .scrollPosition($scrollPosition)
                .onScrollGeometryChange(for: SetScrollMetrics.self) { geometry in
                    SetScrollMetrics(offset: geometry.contentOffset.x,
                        maximumOffset: max(0, geometry.contentSize.width - geometry.containerSize.width))
                } action: { _, metrics in
                    scrollMetrics = metrics
                    updateDestination(scrollOffset: metrics.offset)
                }
                .onChange(of: pointerIsDown) { _, down in
                    if !down, press != nil { clearInteraction() }
                }
                .onChange(of: workspace.canOpen) { _, available in
                    if !available, !isCommittingReorder { cancelPress() }
                }
                .onChange(of: workspace.entries.map(\.id)) { _, _ in
                    cancelPress()
                    if isCommittingReorder { clearInteraction() }
                }
                .pointerStyle(pointerStyle)
                .accessibilityLabel("Set songs")
                .onChange(of: workspace.activeEntryID) { _, id in
                    if let id { scroller.scrollTo(id, anchor: .center) }
                }
                .onKeyPress(.escape) {
                    guard reorder != nil, !isCommittingReorder else { return .ignored }
                    cancelPress()
                    return .handled
                }
                .task(id: pendingHoldToken) {
                    guard let token = pendingHoldToken else { return }
                    do { try await Task.sleep(for: .milliseconds(250)) }
                    catch { return }
                    beginReorder(token: token)
                }
                .task(id: activeDragToken) {
                    guard let token = activeDragToken else { return }
                    while !Task.isCancelled, reorder?.token == token, !isCommittingReorder {
                        autoscroll(viewport: geometry.size)
                        do { try await Task.sleep(for: .milliseconds(16)) }
                        catch { return }
                    }
                }
                .onDisappear { clearInteraction() }
            }
        }
    }

    private func songTile(_ entry: SetEntrySummary, at index: Int) -> some View {
        let dragged = reorder?.entryID == entry.id
        let canMove = workspace.canOpen && press == nil && reorder == nil
        return SongTile(entry: entry, isActive: entry.id == workspace.activeEntryID, focus: $focusedEntry,
                        moveLeft: canMove && index > 0 ? moveAction(entry.id, to: index - 1) : nil,
                        moveRight: canMove && index + 1 < workspace.entries.count ? moveAction(entry.id, to: index + 1) : nil,
                        onHoverStateChange: { setHoveredTile(.song(entry.id), hovered: $0) }) {
            workspace.activateEntry(entry.id)
        }
        .disabled(!workspace.canChangeSong)
        .id(entry.id)
        .overlay(alignment: .topLeading) {
            if reorder?.insertionSlot == index { insertionMarker.offset(x: -Self.spacing / 2) }
        }
        .overlay(alignment: .topTrailing) {
            if index + 1 == workspace.entries.count, reorder?.insertionSlot == workspace.entries.count {
                insertionMarker.offset(x: Self.spacing / 2)
            }
        }
        .opacity(dragged ? 0.85 : 1)
        .scaleEffect(dragged ? 1.02 : 1)
        .shadow(color: .black.opacity(dragged ? 0.3 : 0), radius: 8, y: 6)
        .offset(dragged ? reorder?.offset(scrollOffset: scrollMetrics.offset) ?? .zero : .zero)
        .zIndex(dragged ? 1 : 0)
    }

    private var insertionMarker: some View {
        Rectangle()
            .fill(Color(white: 221 / 255))
            .frame(width: 2, height: SongTile.coverSize)
            .allowsHitTesting(false)
            .accessibilityHidden(true)
    }

    private var canScroll: Bool { scrollMetrics.maximumOffset > 0 }
    private var activeDragToken: UUID? { isCommittingReorder ? nil : reorder?.token }
    private var pendingHoldToken: UUID? {
        guard press?.mode == .pending, case .song = press?.target, workspace.canOpen else { return nil }
        return press?.token
    }

    private var pointerStyle: PointerStyle {
        if press?.mode == .reordering || canScroll && press?.mode == .scrolling { return .grabActive }
        if hoveredTile != nil && workspace.canChangeSong { return .link }
        return canScroll ? .grabIdle : .default
    }

    private func setHoveredTile(_ tile: SetPointerTarget, hovered: Bool) {
        if hovered { hoveredTile = tile }
        else if hoveredTile == tile { hoveredTile = nil }
    }

    private func moveAction(_ id: UInt64, to position: Int) -> () -> Void {
        {
            Task {
                if await workspace.moveEntry(id, to: position) { focusedEntry = id }
            }
        }
    }

    private func target(at point: CGPoint, scrollOffset: CGFloat) -> SetPointerTarget? {
        guard workspace.canOpen, point.y >= Self.inset, point.y <= Self.inset + SongTile.coverSize else { return nil }
        let contentX = point.x + scrollOffset - Self.inset
        guard contentX >= 0 else { return nil }
        let stride = SongTile.coverSize + Self.spacing
        let index = Int(contentX / stride)
        guard contentX - CGFloat(index) * stride <= SongTile.coverSize else { return nil }
        if workspace.entries.indices.contains(index) { return .song(workspace.entries[index].id) }
        return index == workspace.entries.count ? .add : nil
    }

    private func pointerGesture(in viewport: CGRect) -> some Gesture {
        // One recognizer owns mouse clicks and drags; buttons retain keyboard and accessibility actions.
        DragGesture(minimumDistance: 0, coordinateSpace: .global)
            .updating($pointerIsDown) { _, down, _ in down = true }
            .onChanged { updatePress($0, in: viewport) }
            .onEnded { event in
                updatePress(event, in: viewport)
                guard let current = press else { return }
                switch current.mode {
                case .pending:
                    let inside = CGRect(origin: .zero, size: viewport.size).contains(current.pointer)
                    let released = inside ? target(at: current.pointer, scrollOffset: scrollMetrics.offset) : nil
                    clearInteraction()
                    guard current.target == released else { return }
                    switch current.target {
                    case let .song(id):
                        guard workspace.canChangeSong else { return }
                        focusedEntry = id
                        workspace.activateEntry(id)
                    case .add: workspace.openSong()
                    case nil: break
                    }
                case .scrolling, .cancelled: clearInteraction()
                case .reordering:
                    press = nil
                    finishReorder(viewport: viewport.size)
                }
            }
    }

    private func updatePress(_ event: DragGesture.Value, in viewport: CGRect) {
        let location = CGPoint(x: event.location.x - viewport.minX, y: event.location.y - viewport.minY)
        var current: SetPointerPress
        if let existing = press {
            current = existing
        } else {
            let start = CGPoint(x: event.startLocation.x - viewport.minX, y: event.startLocation.y - viewport.minY)
            current = SetPointerPress(target: target(at: start, scrollOffset: scrollMetrics.offset),
                                      initialScrollOffset: scrollMetrics.offset, pointer: start)
        }
        current.update(translation: event.translation, pointer: location, threshold: Self.dragThreshold)
        press = current
        switch current.mode {
        case .pending, .cancelled: break
        case .scrolling:
            guard canScroll else { return }
            let requested = current.initialScrollOffset - current.translation.width
            scrollPosition.scrollTo(x: min(scrollMetrics.maximumOffset, max(0, requested)))
        case .reordering:
            guard var held = reorder else { return }
            held.translation = current.translation
            held.pointer = current.pointer
            held.updateDestination(scrollOffset: scrollMetrics.offset,
                                   stride: SongTile.coverSize + Self.spacing, count: workspace.entries.count)
            reorder = held
        }
    }

    private func beginReorder(token: UUID) {
        guard var current = press, current.token == token, current.mode == .pending,
              workspace.canOpen, workspace.entries.count > 1, case let .song(id) = current.target,
              let index = workspace.entries.firstIndex(where: { $0.id == id }) else { return }
        current.mode = .reordering
        press = current
        var held = SongReorder(entryID: id, index: index, scrollOffset: current.initialScrollOffset)
        held.translation = current.translation
        held.pointer = current.pointer
        reorder = held
        focusedEntry = id
    }

    private func finishReorder(viewport: CGSize) {
        guard let current = reorder, current.destination != current.originalIndex,
              let pointer = current.pointer, CGRect(origin: .zero, size: viewport).contains(pointer),
              workspace.canOpen else { clearInteraction(); return }
        isCommittingReorder = true
        Task {
            let moved = await workspace.moveEntry(current.entryID, to: current.destination)
            if reorder?.token == current.token { clearInteraction() }
            if moved, reorder == nil, workspace.canOpen { focusedEntry = current.entryID }
        }
    }

    private func updateDestination(scrollOffset: CGFloat) {
        guard !isCommittingReorder, var current = reorder else { return }
        current.updateDestination(scrollOffset: scrollOffset,
                                  stride: SongTile.coverSize + Self.spacing, count: workspace.entries.count)
        reorder = current
    }

    private func autoscroll(viewport: CGSize) {
        guard canScroll, let pointer = reorder?.pointer, (0...viewport.height).contains(pointer.y) else { return }
        let edge: CGFloat = 40
        let step: CGFloat
        if pointer.x < edge { step = -min(14, (edge - pointer.x) / 3) }
        else if pointer.x > viewport.width - edge { step = min(14, (pointer.x - viewport.width + edge) / 3) }
        else { return }
        let requested = min(scrollMetrics.maximumOffset, max(0, scrollMetrics.offset + step))
        guard requested != scrollMetrics.offset else { return }
        scrollPosition.scrollTo(x: requested)
        updateDestination(scrollOffset: requested)
    }

    private func cancelPress() {
        if var current = press {
            current.mode = .cancelled
            press = current
        }
        reorder = nil
    }

    private func clearInteraction() {
        press = nil
        reorder = nil
        isCommittingReorder = false
    }
}

private struct SetScrollMetrics: Equatable {
    var offset: CGFloat = 0
    var maximumOffset: CGFloat = 0
}
