import Foundation
import CoreGraphics

struct SongReorder {
    let token = UUID()
    let entryID: UInt64
    let originalIndex: Int
    let initialScrollOffset: CGFloat
    var destination: Int
    var translation: CGSize = .zero
    var pointer: CGPoint?

    init(entryID: UInt64, index: Int, scrollOffset: CGFloat) {
        self.entryID = entryID
        originalIndex = index
        destination = index
        initialScrollOffset = scrollOffset
    }

    func offset(scrollOffset: CGFloat) -> CGSize {
        CGSize(width: translation.width + scrollOffset - initialScrollOffset, height: translation.height)
    }

    mutating func updateDestination(scrollOffset: CGFloat, stride: CGFloat, count: Int) {
        guard count > 0 else { return }
        let requested = CGFloat(originalIndex) + offset(scrollOffset: scrollOffset).width / stride
        destination = min(count - 1, max(0, Int(requested.rounded())))
    }

    var insertionSlot: Int? {
        guard destination != originalIndex else { return nil }
        return destination > originalIndex ? destination + 1 : destination
    }
}
